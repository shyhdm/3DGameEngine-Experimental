"""Tileable weave and grain maps for the four surface presets. Standard library only."""
from pathlib import Path
import math, random, struct, zlib

N = 256
ROOT = Path(__file__).resolve().parents[1] / 'Assets/Textures/Cloth'
def png(path, data):
    def chunk(tag, payload):
        return struct.pack('>I', len(payload))+tag+payload+struct.pack('>I', zlib.crc32(tag+payload))
    raw = b''.join(b'\0'+data[i:i+3*N] for i in range(0,len(data),3*N))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',N,N,8,2,0,0,0))
                     +chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))

def build(name):
    rng=random.Random(1872)
    sites={(i,j):(rng.random(),rng.random()) for i in range(16) for j in range(16)}
    def height(x,y):
        noise=rng.uniform(-.15,.15)
        if name=='Leather':
            u,v=x/16,y/16
            distances=[]
            for i in range(int(u)-1,int(u)+2):
                for j in range(int(v)-1,int(v)+2):
                    a,b=sites[i%16,j%16]
                    distances.append((u-i-a)**2+(v-j-b)**2)
            a,b=sorted(distances)[:2]
            return 1-math.exp(-7*(b-a))+.75*noise
        if name=='Denim':
            return .5+.33*math.cos((2*x+y)*math.tau/16)+.14*math.sin(y*math.tau/4)+noise
        u,v=x*math.pi/4,y*math.pi/4
        if name=='Silk':
            return .5+.22*math.cos(2*u)+.08*math.cos(v)+noise*.35
        return .5+.32*math.sin(u)*math.sin(v)+.16*math.cos(2*u)+noise
    h=[[height(x,y) for x in range(N)] for y in range(N)]
    color,normal=bytearray(),bytearray()
    for y in range(N):
        for x in range(N):
            value=h[y][x]
            tone=max(0,min(255,round(249-(1-value)*dict(Silk=16,Cotton=45,Denim=96,Leather=52)[name])))
            color.extend([tone]*3)
            dx=h[y][x-1]-h[y][(x+1)%N]
            dy=h[y-1][x]-h[(y+1)%N][x]
            k=127/math.sqrt(1+dx*dx+dy*dy)
            normal.extend((round(128+k*dx),round(128+k*dy),round(128+k)))
    png(ROOT/(name+'.png'),color)
    png(ROOT/(name+'Normal.png'),normal)

if __name__=='__main__':
    ROOT.mkdir(parents=True,exist_ok=True)
    for material in ('Silk','Cotton','Denim','Leather'):
        build(material)
