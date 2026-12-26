"""Build local, reversible gameplay and audio changes from the supplied archives."""
import math
import re
from pathlib import Path
from struct import unpack_from, pack_into
from collections import Counter
import numpy as np
from ares import entries

def sound(wav, engine):
    # Work only on PCM sound effects. Preserve loop points, rate and sample count.
    if wav[:4]!=b'RIFF' or wav[8:16]!=b'WAVEfmt ' or unpack_from('<HH',wav,20)!=(1,1) or unpack_from('<H',wav,34)[0]!=16:
        return wav
    rate=unpack_from('<I',wav,24)[0]
    p=12
    while p+8<=len(wav):
        n=unpack_from('<I',wav,p+4)[0]
        if wav[p:p+4]==b'data': break
        p+=8+n+(n&1)
    if p+8+n>len(wav) or n<256 or n%2:return wav
    x=np.frombuffer(wav,dtype='<i2',offset=p+8,count=n//2).astype(float)
    freq=np.fft.rfftfreq(len(x),1/rate)
    # Engine loops are periodic. Tame subsonic energy and add body and presence.
    bass=1.8 if engine else 0.6
    db=bass*np.exp(-((freq-145)/105)**2)+1.3*np.exp(-((freq-2600)/1300)**2)
    db-=2.0*np.exp(-((freq-520)/260)**2)
    spectrum=np.fft.rfft(x)*10**(db/20)*np.minimum(1,freq/32)
    y=np.fft.irfft(spectrum,n=len(x))
    y*=min(1.,31000/max(1.,np.max(np.abs(y))))
    result=bytearray(wav)
    result[p+8:p+8+n]=np.rint(y).astype('<i2').tobytes()
    return result

def line(data):
    # Smooth small lateral zigzags on straight sections. Preserve corners and endpoints.
    rows=data.splitlines(keepends=True)
    points=[]
    for i,row in enumerate(rows):
        parts=row.split(b',')
        if len(parts)!=9 or row.startswith(b'#'):continue
        try:points.append((i,float(parts[0]),float(parts[2])))
        except ValueError:return data
    for (_,ax,az),(i,x,z),(_,bx,bz) in zip(points,points[1:],points[2:]):
        dx,dz=bx-ax,bz-az
        length=math.hypot(dx,dz)
        if length<45:continue
        t=((x-ax)*dx+(z-az)*dz)/length**2
        delta=(ax+t*dx-x,az+t*dz-z)
        if not (.2<t<.8 and .3<math.hypot(*delta)<3.5):continue
        parts=rows[i].split(b',')
        for j,v,d in [(0,x,delta[0]),(2,z,delta[1])]:
            parts[j]=f'{v+.25*d:.3f}'.encode()
        rows[i]=b','.join(parts)
    return b''.join(rows)

def suspension(data):
    # Quarter-car model, with the original axle split retained. Blend toward
    # a damping ratio of 0.65 and cap each correction for arcade stability.
    mass=float(re.search(rb'\sMass ([\d.]+)',data)[1])
    def axle(match):
        k,old=float(match[2]),float(match[3])
        critical=2*math.sqrt(k*mass/4)
        target=.65*critical
        val=max(.94*old,min(1.14*old,old+.45*(target-old)))
        return match[1]+f'{val:.2f}'.encode()
    return re.sub(rb'( Spring ([\d.]+)\s+Damping )([\d.]+)',axle,data)

def build(root):
    counts=Counter()
    for archive in ('core.ar','audio.ar'):
        data=bytearray((root/'game'/archive).read_bytes())
        before=list(entries(data))
        index={unpack_from('<I',data,16+i*12)[0]:16+i*12 for i in range(unpack_from('<I',data,4)[0]) if not data[24+i*12]&1}
        for path,a,n in before:
            src=data[a:a+n]
            if re.fullmatch(r'TUNE/VP[A-Z0-9]+\.MMCARSIM',path):
                kind='player suspension'
                new=suspension(src)
            elif re.fullmatch(r'RACE/CHICAGO/OPP\d+[CR]\d+\.C\d+',path):
                kind='opponent lines'
                new=line(src)
            elif re.fullmatch(r'AUD/AUD(11|22)/([A-Z0-9]+(IDLE|DRIVE)|ENGINE\w+|CARIMPACT\w+|TIRESKID\d+)\.\d+K\.WAV',path):
                kind='sound effects'
                new=sound(src,'IMPACT' not in path and 'SKID' not in path)
            else:continue
            if new==src:continue
            if len(new)==n:data[a:a+n]=new
            else:
                data.extend(bytes(-len(data)%16))
                pos=index[a]
                flags=unpack_from('<I',data,pos+4)[0]&0xff800000
                pack_into('<II',data,pos,len(data),flags|len(new))
                data.extend(new)
            counts[kind]+=1
        assert [p for p,*_ in entries(data)]==[p for p,*_ in before]
        dest=root/'remix'/archive
        tmp=dest.with_suffix('.tmp')
        tmp.write_bytes(data)
        tmp.replace(dest)
    print(dict(counts))

def controller(path):
    data=bytearray(path.read_bytes())
    base=32+unpack_from('<I',data,28)[0]+104
    assert len(data)==base+165*12+10 and unpack_from('<II',data)==(1234,18)
    # Use the existing analog joystick profile, combined trigger axis and SDL button order.
    j=base+2*33*12
    assert unpack_from('<iii',data,j+48)==(2,4,10)
    pack_into('<i',data,base-52,2)
    pack_into('<iff',data,base-32,1,.85,.48)
    for action,mode,key in [(7,2,33),(8,2,34),(9,1,21),(10,3,24),(12,1,23),(15,1,22),(18,3,32),(20,3,26),(21,3,25)]:
        pack_into('<iii',data,j+12*action,mode,4,key)
    path.write_bytes(data)

if __name__=='__main__':
    root=Path.home()/'Games/MidtownMadness'
    build(root)
