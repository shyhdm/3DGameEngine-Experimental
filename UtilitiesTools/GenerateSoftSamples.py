"""Generate the three soft samples. Standard library only, deterministic, metres."""
from pathlib import Path
import json
import math as m
import struct
import random
import zlib

ROOT = Path(__file__).resolve().parents[1] / 'Assets'
MODEL = ROOT / 'Models/SoftSamples'
SIZE = 512


def norm(v):
    length = m.hypot(*v)
    return [x / length for x in v]


def surface(name, q):
    r = {'Rubber': .132, 'Jelly': .15, 'Sponge': .095}[name]
    core = [max(r-.5, min(.5-r, x)) for x in q]
    normal = norm([a-b for a,b in zip(q, core)])
    x,y,z = [a+r*b for a,b in zip(core,normal)]
    if name == 'Rubber':
        # Recessed mould parting line, with a small lip on either side.
        k = 1-.006*m.exp(-((y+.05)/.004)**2)
        x *= k
        z *= k
    if name == 'Jelly':
        t = y+.5
        bulge = 1+.06*(1-t)**3-.035*m.sin(t*m.pi)+.013*m.sin(y*14+4*x+z)
        x *= bulge + .016*m.sin(9*z+4*y)
        z *= bulge + .02*m.sin(8*x-5*y)
        y += t**5*(.017*m.sin(11*x+3*z)+.015*m.cos(12*z+4*x)-.058*m.exp(-13*(x*x+z*z)))
    if name == 'Sponge':
        y -= (y+.5)**5*.087*m.exp(-17*((x-.03)**2+z*z))
        f = .0028*m.sin(35*x+32*y+8*z)*m.cos(25*z-29*y)
        x,y,z = [v+f*n for v,n in zip((x,y,z),normal)]
    return x,y,z


# Use the same UV-space openings on each face so their baked occlusion
# lines up even after FEM deformation. Coordinates are in lattice units.
GRID = 36


def pores():
    rng = random.Random(576)
    occupied = set()
    openings = []
    for size, count in [(6,3), (5,6), (4,14), (3,36), (2,45)]:
        for _ in range(count):
            for trial in range(45):
                x,y = (rng.randint(2,GRID-2-size) for _ in range(2))
                cells = {(i,j) for i in range(x,x+size) for j in range(y,y+size)}
                if not cells & occupied:
                    occupied.update(cells)
                    openings.append((x,y,size,rng.uniform(.32,.419),rng.random()*m.tau))
                    break
    return occupied, openings


def cross(a,b):
    return [a[(i+1)%3]*b[(i+2)%3]-a[(i+2)%3]*b[(i+1)%3] for i in range(3)]


def diff(a,b):
    return [x-y for x,y in zip(a,b)]


def triangulate(points):
    """Incremental Delaunay in UV space, shared by the six faces."""
    n = len(points)
    points = points + [(-100,-100),(160,-100),(18,160)]

    def circle(a,b,c):
        x,y = points[a]
        u,v = diff(points[b],points[a])
        p,q = diff(points[c],points[a])
        det = 2*(u*q-v*p)
        if det <= 1e-10:
            raise ValueError('Invalid winding in sponge skin')
        h,k = u*u+v*v,p*p+q*q
        dx,dy = (q*h-v*k)/det,(u*k-p*h)/det
        return x+dx,y+dy,dx*dx+dy*dy

    faces = {(n,n+1,n+2):circle(n,n+1,n+2)}
    for i,(x,y) in enumerate(points[:n]):
        removed = [t for t,(cx,cy,r2) in faces.items() if (x-cx)**2+(y-cy)**2 < r2-1e-9]
        boundary = {}
        for t in removed:
            del faces[t]
            for j in range(3):
                a,b = t[j-1],t[j]
                if (b,a) in boundary:
                    del boundary[b,a]
                else:
                    boundary[a,b] = True
        for a,b in boundary:
            faces[a,b,i] = circle(a,b,i)
    return [t for t in faces if max(t)<n]


def skin():
    # Keep large mouths in their original locations. Remaining pits are
    # represented by the baked surface maps. Preserve fine outer bevels.
    holes = [h for h in pores()[1] if h[2]>=4 or h[2]*h[3]>=1.15]
    points, rings, owners = [], [], {}
    for idx,(x,y,w,r,phase) in enumerate(holes):
        count = 2*w+2
        ring = []
        for j in range(count):
            theta = m.tau*j/count
            ring.append(len(points))
            owners[len(points)] = idx
            points.append((x+w/2+w*r*m.cos(theta),y+w/2+w*r*m.sin(theta)))
        rings.append(ring)
    edge = [0,1,*range(2,GRID,2),GRID-1,GRID]
    for i in edge:
        for j in edge:
            if all(m.hypot(i-x-w/2,j-y-w/2)>w*r+.44 for x,y,w,r,_ in holes):
                points.append((i,j))
    # Empty circumdisks guarantee a closed boundary around each pore.
    faces = [t for t in triangulate(points)
             if t[0] not in owners or not all(owners.get(i)==owners[t[0]] for i in t)]
    return points,faces,holes,rings


def foam(textures):
    xyz,uv,triangles = [],[],[]
    points,skin_faces,holes,rings = skin()
    mouths = {}
    for axis in range(3):
        for sign in [-1,1]:
            a,b = (axis+1)%3,(axis+2)%3
            def vertex(i,j,depth=0,tex=None):
                q = [0.]*3
                q[a],q[b],q[axis] = i/GRID-.5,j/GRID-.5,sign*.5
                pos = list(surface('Sponge',q))
                pos[axis] -= sign*depth
                xyz.append(pos)
                u,v = tex if tex else (i,j)
                uv.append((u/GRID,1-v/GRID))
                return len(xyz)-1

            def face(i,j,k):
                triangles.extend((i,j,k)[::sign])

            def bridge(outer,inner):
                for k in range(len(outer)):
                    face(outer[k-1],outer[k],inner[k])
                    face(outer[k-1],inner[k],inner[k-1])

            base = len(xyz)
            for i,j in points:
                vertex(i,j)
            for i,j,k in skin_faces:
                face(base+i,base+j,base+k)
            for idx,(x,y,w,r,phase) in enumerate(holes):
                through = axis==2 and idx in (0,2)
                cx,cy = x+w/2,y+w/2
                outer = [base+k for k in rings[idx]]
                profile = [(.82,.18,.8),(.66,.81,.41)]
                if through:
                    profile = [(.87,.16,.84),(.83,.92,.59),(.76,2.2,.42)]
                radius = w*r
                depth = radius/GRID*(1.06+.19*m.sin(phase))
                for scale,z,t in profile:
                    loop = []
                    for k in range(len(outer)):
                        theta = m.tau*k/len(outer)
                        dx,dy = m.cos(theta),m.sin(theta)
                        irregular = 1+.096*m.sin(3*theta+phase)+.048*m.sin(5*theta-phase)
                        size = radius*scale*irregular
                        loop.append(vertex(cx+dx*size,cy+dy*size,depth*z,
                                           (cx+dx*radius*t,cy+dy*radius*t)))
                    bridge(outer,loop)
                    outer = loop
                if not through:
                    center = vertex(cx,cy,depth*1.08)
                    for k in range(len(outer)):
                        face(outer[k-1],outer[k],center)
                elif sign<0:
                    mouths[idx] = outer
                else:
                    # Unwrap long tunnels as cylinders. Duplicate seam positions
                    # for UVs, then smooth with the rest of the welded mesh.
                    back = mouths[idx]
                    steps = 6
                    for row in range(steps+1):
                        t = row/steps
                        ring = []
                        for col in range(len(outer)+1):
                            j = col%len(outer)
                            front_p,back_p = xyz[outer[j]],xyz[back[j]]
                            p = [v+(w-v)*t for v,w in zip(front_p,back_p)]
                            if row in (0,steps):
                                p = front_p if row==0 else back_p
                            else:
                                theta = m.tau*j/len(outer)
                                f = .006*m.sin(3*theta+row)*m.cos(2*theta-row*.35)
                                p[0] += f*m.cos(theta)
                                p[1] += f*m.sin(theta)
                            ring.append(len(xyz))
                            xyz.append(p)
                            uv.append((.31*col/len(outer),.65*t))
                        if row:
                            for k in range(1,len(ring)):
                                face(last[k-1],last[k],ring[k])
                                face(last[k-1],ring[k],ring[k-1])
                        last = ring
    # Angle-weighted smoothing across face UV seams.
    sums = {}
    for start in range(0,len(triangles),3):
        ids = triangles[start:start+3]
        for k,i in enumerate(ids):
            p = xyz[i]
            u,v = diff(xyz[ids[k-2]],p),diff(xyz[ids[k-1]],p)
            n = cross(u,v)
            length = m.hypot(*n)
            angle = m.atan2(length,sum(x*y for x,y in zip(u,v)))
            total = sums.setdefault(tuple(p),[0.,0.,0.])
            for j in range(3):
                total[j] += n[j]*angle/length
    normals = [norm(sums[tuple(p)]) for p in xyz]
    write_glb('Sponge',xyz,normals,uv,triangles,textures)


def write_glb(name, positions, normals, uvs, indices, textures):
    """One mesh and one embedded PBR material per portable GLB."""
    color, rough, strength = {
        'Rubber': ([1,.063,.044],1,.59),
        'Jelly': ([.81,.98,1.0],.09,.70),
        'Sponge': ([1,.787,.165],1,.92)
    }[name]
    binary = bytearray()
    views, accessors = [], []

    def view(data):
        views.append(dict(buffer=0, byteOffset=len(binary), byteLength=len(data)))
        binary.extend(data)
        binary.extend(bytes(-len(binary)%4))
        return len(views)-1

    for values, kind, spec in [(positions,'VEC3','3f'),(normals,'VEC3','3f'),(uvs,'VEC2','2f')]:
        data = b''.join(struct.pack('<'+spec,*v) for v in values)
        entry = dict(bufferView=view(data), componentType=5126, count=len(values), type=kind)
        if values is positions:
            entry.update(min=list(map(min,zip(*values))),max=list(map(max,zip(*values))))
        accessors.append(entry)
    ids = struct.pack('<%dH'%len(indices),*indices)
    accessors.append(dict(bufferView=view(ids),componentType=5123,count=len(indices),type='SCALAR'))
    images = [dict(bufferView=view(data),mimeType='image/png') for data in textures]
    linear = [v/12.92 if v<=.04045 else ((v+.055)/1.055)**2.4 for v in color]
    mat = dict(name=name,normalTexture=dict(index=1,scale=strength),
               pbrMetallicRoughness=dict(baseColorFactor=linear+[1],baseColorTexture=dict(index=0),
                                         metallicFactor=0,roughnessFactor=rough))
    if name=='Jelly':
        mat['extras'] = dict(engineShadingModel='Jelly')
        mat['extensions'] = dict(KHR_materials_transmission=dict(transmissionFactor=.96),
                                 KHR_materials_ior=dict(ior=1.36),
                                 KHR_materials_volume=dict(thicknessFactor=.7,attenuationDistance=.85,
                                                           attenuationColor=[.022,.56,.73]),
                                 KHR_materials_volume_scatter=dict(multiscatterColor=[.035,.63,.81],
                                                                   scatterAnisotropy=.35),
                                 KHR_materials_clearcoat=dict(clearcoatFactor=.72,clearcoatRoughnessFactor=.07))
    else:
        # Linear occlusion/roughness/metalness in RGB. No external assets.
        mat['pbrMetallicRoughness'].update(metallicRoughnessTexture=dict(index=2),metallicFactor=1)
        mat['occlusionTexture'] = dict(index=2,strength=.9)
        if name=='Rubber':
            mat['extensions'] = dict(KHR_materials_ior=dict(ior=1.48),
                                     KHR_materials_specular=dict(specularFactor=.82),
                                     KHR_materials_clearcoat=dict(clearcoatFactor=.055,clearcoatRoughnessFactor=.34))
        else:
            mat['extensions'] = dict(KHR_materials_sheen=dict(sheenColorFactor=[.11,.073,.02],sheenRoughnessFactor=.82),
                                     KHR_materials_diffuse_transmission=dict(diffuseTransmissionFactor=.085,
                                                                            diffuseTransmissionColorFactor=[1,.68,.18]))
    prim = dict(attributes=dict(POSITION=0,NORMAL=1,TEXCOORD_0=2),indices=3,material=0)
    doc = dict(asset=dict(version='2.0'),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0,name=name)],
               meshes=[dict(primitives=[prim])],buffers=[dict(byteLength=len(binary))],
               bufferViews=views,accessors=accessors,materials=[mat],images=images,
               textures=[dict(source=i) for i in range(len(images))])
    if 'extensions' in mat:
        doc['extensionsUsed'] = list(mat['extensions'])
    header = json.dumps(doc,separators=(',',':')).encode()
    header += b' '*(-len(header)%4)
    data = struct.pack('<4sII',b'glTF',2,28+len(header)+len(binary))
    data += struct.pack('<I4s',len(header),b'JSON')+header
    data += struct.pack('<I4s',len(binary),b'BIN\0')+binary
    (MODEL/(name+'.glb')).write_bytes(data)


def mesh(name, textures):
    positions,normals,uvs,indices = [],[],[],[]
    ident = 0
    for axis in range(3):
        for sign in (-1,1):
            a,b = (axis+1)%3, (axis+2)%3
            def grid(k):
                n = 22
                values = [i/n-.5 for i in range(n+1)]
                if k==1 and name=='Rubber':
                    values = [v for v in values if abs(v+.05)>.014]+[-.058,-.05,-.042]
                return sorted(values)
            def point(u,v):
                q = [0.]*3
                q[axis],q[a],q[b] = sign*.5,u,v
                return surface(name,q)
            us,vs = grid(a),grid(b)
            first = ident
            for v in vs:
                for u in us:
                    p = point(u,v)
                    e = .0001
                    du = [x-y for x,y in zip(point(u+e,v),point(u-e,v))]
                    dv = [x-y for x,y in zip(point(u,v+e),point(u,v-e))]
                    n = norm([sign*(du[(i+1)%3]*dv[(i+2)%3]-du[(i+2)%3]*dv[(i+1)%3]) for i in range(3)])
                    positions.append(p)
                    normals.append(n)
                    uvs.append((u+.5,.5-v))
                    ident += 1
            w = len(us)
            for j in range(len(vs)-1):
                for i in range(w-1):
                    k = first+j*w+i
                    for tri in [(k,k+1,k+w+1),(k,k+w+1,k+w)]:
                        indices.extend(tri[::sign])
    write_glb(name,positions,normals,uvs,indices,textures)


def png(data,s):
    def block(kind,payload):
        return struct.pack('>I',len(payload))+kind+payload+struct.pack('>I',zlib.crc32(kind+payload))
    size = struct.pack('>IIBBBBB',s,s,8,2,0,0,0)
    rows = b''.join(b'\0'+data[i:i+3*s] for i in range(0,len(data),3*s))
    return (b'\x89PNG\r\n\x1a\n'+block(b'IHDR',size)+block(b'IDAT',zlib.compress(rows,9))+block(b'IEND',b''))


def maps(name):
    rng = random.Random(177)
    rubber = name=='Rubber'
    sponge = name=='Sponge'
    s = 1024 if sponge else SIZE
    h = [rng.gauss(0,.14 if sponge else .079 if rubber else .002) for _ in range(s*s)]
    shade = [1.]*(s*s)
    if rubber:
        # Moulded micro-grain: correlated domes on top of fine noise.
        for _ in range(39000):
            x,y = rng.randrange(s),rng.randrange(s)
            r = rng.uniform(1.1,2.85)
            k = m.ceil(r)
            for i in range(-k,k+1):
                for j in range(-k,k+1):
                    q = max(0,1-(i*i+j*j)/(r*r))
                    h[((y+j)%s)*s+(x+i)%s] += .14*r*q*q
    if sponge:
        cells = []
        bins = {}
        layers = [(2800,6,17),(14500,2.5,7),(46000,1,3)]
        for count,small,large in layers:
            for _ in range(count):
                x,y = rng.randrange(s),rng.randrange(s)
                r = rng.uniform(small,large)
                bx,by = x//32,y//32
                if any(min(abs(x-X),s-abs(x-X))**2+min(abs(y-Y),s-abs(y-Y))**2 < (.98*(r+R))**2
                       for i in range(bx-2,bx+3) for j in range(by-2,by+3)
                       for X,Y,R in bins.get((i%(s//32),j%(s//32)),())):
                    continue
                bins.setdefault((bx,by),[]).append((x,y,r))
                cells.append((x,y,r))
        for x,y,r in cells:
            k = m.ceil(r*1.3)
            angle = rng.random()*6.28
            for i in range(-k,k+1):
                for j in range(-k,k+1):
                    d = m.hypot(i,j)/r
                    d *= 1+.14*m.sin(3*m.atan2(i,j)+angle)+.08*m.cos(5*m.atan2(i,j)-angle)
                    if d>1.15:continue
                    p = ((y+j)%s)*s+(x+i)%s
                    rim = m.exp(-((d-.94)/.13)**2)
                    h[p] += (.085*rim-.53*max(0,1-d*d))*r
                    shade[p] *= .68+.32*min(d*d,1)+.08*rim
    cavity = [1.]*(s*s)
    if sponge:
        for x,y,w,r,_ in pores()[1]:
            cx,cy = (x+w/2)*s/GRID,(GRID-y-w/2)*s/GRID
            radius = r*w*s/GRID
            for j in range(int(cy-radius),m.ceil(cy+radius)):
                for i in range(int(cx-radius),m.ceil(cx+radius)):
                    d = min(1,m.hypot(i-cx,j-cy)/radius)
                    cavity[j*s+i] = .23+.77*d*d*(3-2*d)
    color,normal,orm = bytearray(),bytearray(),bytearray()
    def byte(v):
        return max(0,min(255,round(255*v)))
    for p,height in enumerate(h):
        x,y = p%s,p//s
        dx = (h[y*s+(x-1)%s]-h[y*s+(x+1)%s])*.5
        dy = (h[(p+s)%(s*s)]-h[(p-s)%(s*s)])*.5
        normal.extend(round(127.5+127.5*v) for v in norm((dx,dy,1)))
        if sponge:
            tone = shade[p]*rng.uniform(.97,1.09)*(.70+.30*cavity[p])
            color.extend((byte(tone),byte(tone**1.16),byte(tone**1.8)))
            orm.extend((byte(cavity[p]*shade[p]**1.65),byte(.92-.12*min(1,max(0,height))),0))
        elif rubber:
            wave = m.sin(2*m.pi*(x+2*y)/s)*m.cos(6*m.pi*y/s)
            tone = .962+.054*height+.012*wave
            color.extend((byte(tone),byte(tone*.974),byte(tone*.97)))
            orm.extend((byte(.97+.08*height),byte(.419+.036*wave-.135*height),0))
        else:
            color.extend([byte(shade[p]*.97)]*3)
    return [png(channel,s) for channel in (color,normal,orm) if channel]


if __name__=='__main__':
    MODEL.mkdir(exist_ok=True,parents=True)
    for sample in ('Rubber','Jelly','Sponge'):
        textures = maps(sample)
        if sample=='Sponge':
            foam(textures)
        else:
            mesh(sample,textures)
