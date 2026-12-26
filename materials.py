"""Rebuild RGB565 textures locally, retaining the engine's original mip layout."""
from tune import *
from PIL import Image, ImageFilter
import zlib

def asphalt(w,h,rng,crossing):
    # Periodic aggregate, tar patches, expansion cracks and worn painted stripes.
    y,x=np.mgrid[:h,:w]
    def band(scale):
        a=rng.normal(size=(h,w))
        f=np.fft.fftfreq(w)[None,:]**2+np.fft.fftfreq(h)[:,None]**2
        field=np.fft.ifft2(np.fft.fft2(a)*np.exp(-f*scale**2)).real
        return field/field.std()
    grain=rng.normal(0,11,(h,w))
    p=band(42)
    value=65+grain+5*band(6)+4*p-9*(p>1.23)
    crack=np.abs(band(92)+.04*band(8)+.025*band(3))
    value-=np.clip(1-crack*34,0,1)*32*(p<-.1)
    rgb=value[:,:,None]+[-3.,0.,4.]
    if crossing:
        stripe=abs((y/h*4)%1-.5)<.24+grain*.0016
        paint=(202+grain+8*p)[:,:,None]+[2.,1.,-3.]
        rgb=np.where((stripe&(grain>-24))[:,:,None],paint,rgb)
    return rgb

def upgrade(name,src):
    h,w=unpack_from('<II',src,12)
    if min(h,w)<(8 if name.startswith("VP") else 32) or max(h,w)>256 or unpack_from('<I',src,92)[0]!=63488:return None
    pix=np.frombuffer(src,dtype='<u2',offset=128,count=w*h).reshape(h,w)
    rgb=np.stack((pix>>11,pix>>5&63,pix&31),axis=-1)*np.array([255/31,255/63,255/31])
    im=Image.fromarray(rgb.astype('uint8')).resize((w*2,h*2),Image.Resampling.LANCZOS)
    im=im.filter(ImageFilter.UnsharpMask(radius=1.7,percent=95,threshold=4))
    c=np.asarray(im,dtype='f')
    rng=np.random.default_rng(zlib.crc32(name.encode()))
    key=name.removesuffix('.DDS').removesuffix('_N')
    kind='architecture'
    if key in ('ROAD','RWALK','RINTER','RFWY','IND_ASPHALT','T_ASPHALT'):
        kind='asphalt'
        c=asphalt(w*2,h*2,rng,key=='RWALK')*(.65 if '_N.' in name else 1.)
    elif name.startswith(('VP','VA')):
        kind='vehicles'
        gray=c.mean(2,keepdims=True)
        chroma=c.max(2,keepdims=True)-c.min(2,keepdims=True)
        # Restrict paint highlights to saturated bodywork. Preserve emblems,
        # damage and trim in the luma channel. Cool neutral window gradients.
        y,x=np.mgrid[:h*2,:w*2]/np.array([h*2,w*2])[:,None,None]
        body=np.clip((chroma-22)/60,0,1)
        ribbon=np.exp(-((y-.54+.075*np.sin(x*3.14))/.054)**2)[:,:,None]
        edge=np.clip((gray-68)/140,0,1)
        c=gray+(c-gray)*1.095+np.clip((gray-145)*.12,0,12)
        c+=body*(ribbon*19+edge*7-3)
        glass=np.clip(1-chroma/27,0,1)*np.clip(1-abs(gray-82)/59,0,1)
        c+=glass*(np.exp(-((y+.18*x-.82)/.08)**2)[:,:,None]*[15,23,32]+[-6,0,6])
        c+=np.clip(1-chroma/40,0,1)*np.sin(gray/81)*[-5,1,8]
    elif name.startswith(('SKY_','BGSKY')):
        kind='skies'
        blue=np.clip((c[:,:,2:]-c[:,:,:1])/95,0,1)
        c+=blue*[-14,3,12]
    elif 'WIN' in name or 'GLASS' in name:
        kind='windows'
        mask=np.clip(1-c.std(2,keepdims=True)/45,0,1)*np.clip(1-abs(c.mean(2,keepdims=True)-94)/92,0,1)
        c+=mask*[-10,4,18]
    elif 'GRASS' in name or 'LEAF' in name:
        kind='foliage'
        c=c*[.91,1.035,.88]+rng.normal(0,5,(h*2,w*2,1))
    else:
        c=(c-110)*1.06+110
    im=Image.fromarray(c.clip(0,255).astype('uint8'))
    data=bytearray(src[:128])
    pack_into('<III',data,12,h*2,w*2,4*w)
    levels=unpack_from('<I',src,28)[0]+1
    pack_into('<I',data,28,levels)
    for level in range(levels):
        a=np.asarray(im,dtype='f')*np.array([31,63,31])/255
        noise=rng.uniform(-.36,.36,(*a.shape[:2],1))
        r,g,b=np.rint(a+noise).astype('<u2').transpose(2,0,1)
        data.extend(((r<<11)|(g<<5)|b).tobytes())
        if level+1<levels:
            im=im.resize(tuple(max(1,v//2) for v in im.size),Image.Resampling.LANCZOS)
    return kind,data

def apply(root):
    dest=root/'remix/core.ar'
    data=bytearray(dest.read_bytes())
    original=(root/'game/core.ar').read_bytes()
    ix={unpack_from('<I',data,16+i*12)[0]:16+i*12 for i in range(unpack_from('<I',data,4)[0]) if not data[24+i*12]&1}
    counts=Counter()
    assets=list(entries(data))
    for (name,a,n),(p,b,m) in zip(assets,entries(original),strict=True):
        assert name==p
        if not p.startswith('TEX16O/') or '_VL.' in p:continue
        changed=upgrade(p[7:],original[b:b+m])
        if not changed:continue
        kind,new=changed
        if n==len(new):
            data[a:a+n]=new
        else:
            data.extend(bytes(-len(data)%16))
            pos=ix[a]
            pack_into('<II',data,pos,len(data),(unpack_from('<I',data,pos+4)[0]&0xff800000)|len(new))
            data.extend(new)
        counts[kind]+=1
    assert len(list(entries(data)))==len(assets)
    tmp=dest.with_suffix('.new')
    tmp.write_bytes(data)
    tmp.replace(dest)
    print(counts,len(data))
if __name__=='__main__':apply(Path.home()/'Games/MidtownMadness')
