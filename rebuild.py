"""Generate a private replacement archive and matching ray-tracing body meshes."""
from pathlib import Path
from struct import pack_into, unpack_from
import re
import numpy as np
from geometry import Mesh, entries


def refine(m):
    # Split in geometric space so paint seams share positions but retain separate UVs.
    vertices = list(m.xyz)
    indices = list(m.indices)
    normals, uv, colors = list(m.norm), list(m.uv), list(m.color)
    faces, materials, edges, wedges = [], [], {}, {}
    samples = [[] for _ in vertices]
    triangles = []
    for face, mat in zip(m.faces, m.material):
        for tri in ([face[:3], face[[0,2,3]]] if face[3] else [face[:3]]):
            triangles.append((tri,mat))
            a,b,c = m.xyz[m.indices[tri]]
            n = np.cross(b-a,c-a)
            if np.linalg.norm(n)>1e-7:
                for i in m.indices[tri]:
                    samples[i].append(n/np.linalg.norm(n))
    # Only round contiguous curved panels. Keep deliberate creases and flat glass.
    smooth = {}
    for i, group in enumerate(samples):
        if not group: continue
        n = np.mean(group,axis=0)
        if np.min(group @ n) > .64:
            smooth[i] = n / np.linalg.norm(n)

    def split(a,b):
        key = tuple(sorted((a,b)))
        if key in wedges: return wedges[key]
        i,j = sorted((indices[a],indices[b]))
        if (i,j) not in edges:
            d = vertices[j]-vertices[i]
            p = (vertices[i]+vertices[j])*.5
            if i in smooth and j in smooth:
                u,v = smooth[i],smooth[j]
                p += np.clip((v*(v@d)-u*(u@d))*.125,-.038,.038)
            edges[i,j] = len(vertices)
            vertices.append(np.clip(p,lo,hi))
        wedges[key] = len(indices)
        indices.append(edges[i,j])
        if normals: normals.append(normals[a])
        if uv: uv.append((uv[a]+uv[b])*.5)
        if colors: colors.append((colors[a].astype(int)+colors[b])//2)
        return wedges[key]

    lo,hi = m.xyz.min(0),m.xyz.max(0)
    for (a,b,c), mat in triangles:
        x,y,z = split(a,b),split(b,c),split(c,a)
        faces.extend([(a,x,z,0),(x,b,y,0),(z,y,c,0),(x,y,z,0)])
        materials.extend([mat]*4)
    return encode(m,vertices,indices,normals,uv,colors,faces,materials)


def wheel(m, steps):
    # Revolve a tread, bead, recessed dish and hub around the stock X axle.
    half,ry,rz = (m.xyz.max(0)-m.xyz.min(0))*.5
    radius = min(ry,rz)
    center = (m.xyz.max(0)+m.xyz.min(0))*.5
    profile = [(.76,1.),(.96,.94),(1.,.8),(.95,.68),(.995,.63),(.78,.56),(.83,.26),(.95,.19)]
    vertices,uv,normals,colors,faces,materials = [],[],[],[],[],[]
    def triangle(a,b,c,mat):
        p,q,r = (vertices[i]-center for i in (a,b,c))
        if np.dot(np.cross(q-p,r-p),p)<0: b,c = c,b
        faces.append((a,b,c,0))
        materials.append(mat)
    def join(a,b,mat):
        for k in range(steps):
            triangle(a+k,b+k,b+k+1,mat)
            triangle(a+k,b+k+1,a+k+1,mat)
    tread=[]
    for sign in (-1,1):
        for ring,(x,r) in enumerate(profile):
            start = len(vertices)
            for i,theta in enumerate(np.linspace(0,2*np.pi,steps+1)):
                y,z = r*np.sin(theta),r*np.cos(theta)
                vertices.append(center+[sign*x*half,y*radius,z*radius])
                uv.append((.5-.49*sign*z,.5-.49*y))
                normals.append(1 if sign>0 else 3)
                colors.append(m.color[-1])
            if ring: join(start-steps-1,start,1)
        hub = len(vertices)
        vertices.append(center+[sign*.95*half,0,0])
        normals.append(normals[-1])
        colors.append(colors[-1])
        uv.append((.5,.5))
        for k in range(steps): triangle(start+k,start+k+1,hub,1)
        tread.append(len(vertices))
        for i in range(steps+1):
            vertices.append(vertices[start-(len(profile)-1)*(steps+1)+i])
            uv.append((i/steps,(1-sign)/2))
            colors.append(m.color[0])
            normals.append(m.norm[0,0])
    join(*tread,0)
    order = np.argsort(materials,kind='stable')
    return encode(m,vertices,list(range(len(vertices))),normals,uv,colors,
                  np.asarray(faces)[order],np.asarray(materials)[order])


def encode(m,vertices,indices,normals,uv,colors,faces,materials):
    assert max(len(vertices),len(indices),len(faces)) < 65536
    xyz = np.asarray(vertices,'<f4')
    idx = np.asarray(indices,'<u2')
    f = np.asarray(faces,'<u2')
    a,b,c = xyz[idx[f[:,:3]]].transpose(1,0,2)
    n = np.cross(b-a,c-a)
    n /= np.maximum(np.linalg.norm(n,axis=1,keepdims=True),1.e-10)
    planes = np.column_stack((n,-(n*a).sum(1))) if m.flags & 16 else []
    arrays = [xyz,m.bounds,np.asarray(normals,'u1'),np.asarray(uv,'<f4'),
              np.asarray(colors,'u1'),idx,np.asarray(planes,'<f4'),np.asarray(materials,'u1'),f]
    h = bytearray(m.header)
    pack_into('<4I',h,16,len(xyz),len(idx),len(f),f.size)
    pack_into('<I',h,48,sum((x.nbytes+7)&~7 for x in arrays))
    result = bytes(h)+b''.join(x.tobytes() for x in arrays)
    check = Mesh(result)
    assert np.isfinite(check.xyz).all() and len(check.faces)==len(faces)
    return result


def rebuild(src,dest):
    data = bytearray(src.read_bytes())
    table = {}
    for i in range(unpack_from('<I',data,4)[0]):
        off = 16+12*i
        a,b,c = unpack_from('<III',data,off)
        if not c&1: table[a,b&0x7fffff] = off
    models = {}
    before = after = count = 0
    for name,start,size in list(entries(data)):
        match = re.fullmatch(r'BMS/(V[AP][A-Z0-9]+)/((?:BODY|WHL[0-3])_[HM]|H)\.BMS',name)
        if not match: continue
        m = Mesh(data[start:start+size])
        if len(m.xyz)<16: continue
        if len(m.faces)>950: raise ValueError('Start with the unrefined archive')
        if match[1].startswith("VP") and match[2].startswith("WHL") and m.flags==31 and set(m.material.ravel())=={0,1}:
            out = wheel(m,24 if match[2].endswith("_H") else 12)
        else:
            out = refine(m)
            assert len(Mesh(out).faces)==4*len(m.triangles())
        off = table[start,size]
        flags = unpack_from('<I',data,off+4)[0]&0xff800000
        data.extend(bytes(-len(data)%16))
        pack_into('<II',data,off,len(data),flags|len(out))
        data.extend(out)
        before += len(m.triangles())
        after += len(Mesh(out).faces)
        count += 1
        if match[2]=='BODY_H' and match[1].startswith(('VP','VACOMPACT')):
            models[match[1]] = Mesh(out).triangles()
    assert len(models)>=11 and after>=before*4
    assert sum(1 for _ in entries(data))>count
    dest.mkdir(parents=True,exist_ok=True)
    with (dest/'cars.xyz').open('wb') as output:
        for name,mesh in sorted(models.items()):
            output.write(name.lower().encode().ljust(16,b'\0'))
            output.write(len(mesh).to_bytes(4,'little'))
            mesh.tofile(output)
    target = dest/'core.ar'
    if target.exists() and src.samefile(target): raise ValueError('Use a staging directory')
    target.write_bytes(data)
    print(count,'meshes',before,'->',after,'triangles',len(models),'RT bodies')


if __name__=='__main__':
    import sys
    rebuild(Path(sys.argv[1]),Path(sys.argv[2]))
