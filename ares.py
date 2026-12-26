"""Read Midtown Madness ARES directories without extracting game assets."""
from struct import unpack_from

def entries(data):
    magic,count,roots,size=unpack_from('<4sIII',data)
    if magic!=b'ARES' or 16+count*12+size>len(data):
        raise ValueError('Invalid ARES directory')
    names=data[16+count*12:16+count*12+size]
    def string(i):
        return names[i:names.index(0,i)].decode('latin1')
    def walk(start,n,parent):
        if start+n>count: raise ValueError('Invalid node range')
        for i in range(start,start+n):
            a,b,c=unpack_from('<III',data,16+i*12)
            name=string(c>>14).replace('\x01',str(c>>1&8191))
            if b>>23: name+='.'+string(b>>23)
            path=parent+name
            length=b&0x7fffff
            if c&1:
                if a<=i: raise ValueError('Recursive directory')
                yield from walk(a,length,path+'/')
            else:
                if a+length>len(data): raise ValueError('Invalid asset size')
                yield path,a,length
    yield from walk(0,roots,'')
if __name__=='__main__':
    import sys
    for name,offset,size in entries(open(sys.argv[1],'rb').read()):
        print(name,offset,size)
