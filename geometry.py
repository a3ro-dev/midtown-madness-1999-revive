"""Read Open1560 MSH3 assets and generate the static Chicago ray scene."""
from tune import *

class Mesh:
    def __init__(self, data):
        assert data[:4]==b'3HSM'
        v,j,t,i=unpack_from('<4I',data,16)
        count,flags=data[44:46]
        self.flags=flags
        off=52+48*count
        self.header=data[:off]
        def array(dtype,n,dim=1):
            nonlocal off
            out=np.frombuffer(data,dtype,count=n*dim,offset=off).reshape(n,dim)
            off+=out.nbytes
            return out
        self.xyz=array('<f4',v,3)
        self.bounds=array('<f4',8 if v>=16 else 0,3)
        self.norm=array('u1',j if flags&2 else 0)
        self.uv=array('<f4',j if flags&1 else 0,2)
        self.color=array('u1',j if flags&4 else 0,4)
        self.indices=array('<u2',j).ravel()
        self.planes=array('<f4',t if flags&16 else 0,4)
        self.material=array('u1',t)
        self.faces=array('<u2',t,4)
        assert off==len(data) and i==t*4 and self.faces.max()<j and self.indices.max()<v
    def triangles(self):
        quads=self.faces[:,3]!=0
        face=np.vstack((self.faces[:,:3],self.faces[quads][:,[0,2,3]]))
        return self.xyz[self.indices[face]]

def city(root):
    data=(root/'game/core.ar').read_bytes()
    chunks=[]
    for name,start,size in entries(data):
        if not re.fullmatch('BMS/CHICAGOCITY/CULL[0-9]+_[HA]2?[.]BMS',name):continue
        mesh=Mesh(data[start:start+size])
        if mesh.flags&8:continue
        chunks.append(mesh.triangles())
    xyz=np.concatenate(chunks)
    assert np.isfinite(xyz).all()
    print(len(chunks),'city meshes',len(xyz),'triangles',xyz.min(axis=(0,1)),xyz.max(axis=(0,1)))
    xyz.tofile(root/'chicago.xyz')

if __name__=='__main__':city(Path.home()/'Games/MidtownMadness')
