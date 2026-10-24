"""Build an artist-authored linear Radiance environment from an sRGB cartoon panorama.

The PNG contains no measured HDR radiance. Author a modest two-unit lighting
range from linear colour. The renderer separately inverts its display transform
for the visible background, keeping display white from becoming infinite light.
"""
from pathlib import Path
import argparse
import numpy as np
from PIL import Image

def radiance(source):
    c=np.asarray(Image.open(source).convert('RGB'),dtype=np.float32)/255
    if c.shape[1]!=2*c.shape[0]:raise ValueError('Expected 2:1 panorama')
    c=np.where(c<=.04045,c/12.92,((c+.055)/1.055)**2.4)
    c=c*2.0 # Authored environment radiance, not inverse display brightness.
    # Spherical boundary filtering: continuous longitude and constant poles.
    edge=max(2,c.shape[1]//100)
    seam=(c[:,0]+c[:,-1])*.5
    for i in range(edge):
        weight=(1-i/edge)**2
        c[:,i]=c[:,i]*(1-weight)+seam*weight
        c[:,-1-i]=c[:,-1-i]*(1-weight)+seam*weight
    pole=max(2,c.shape[0]//100)
    for end in (0,-1):
        mean=c[end].mean(axis=0)
        for i in range(pole):
            row=i if end==0 else -1-i;weight=(1-i/pole)**2
            c[row]=c[row]*(1-weight)+mean*weight
    return c

def write_hdr(path,c):
    h,w=c.shape[:2]
    if not 8<=w<=32767:raise ValueError('HDR scanline width out of range')
    peak=c.max(axis=2);mantissa,exponent=np.frexp(peak)
    scale=np.where(peak>1e-32,mantissa*256/np.maximum(peak,1e-32),0)
    rgbe=np.zeros((h,w,4),np.uint8)
    rgbe[:,:,:3]=np.minimum(c*scale[:,:,None],255).astype(np.uint8)
    rgbe[:,:,3]=np.where(peak>1e-32,exponent+128,0).astype(np.uint8)
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    with path.open('wb') as f:
        f.write(b'#?RADIANCE\n# Artist-authored SpongeBob environment, derived from approved PNG\nFORMAT=32-bit_rle_rgbe\n\n')
        f.write(f'-Y {h} +X {w}\n'.encode())
        for row in rgbe:
            f.write(bytes((2,2,w>>8,w&255)))
            for ch in range(4):
                for start in range(0,w,128):
                    values=row[start:start+128,ch].tobytes();f.write(bytes((len(values),)));f.write(values)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
    c=radiance(a.source);write_hdr(a.output,c);print(c.shape,'linear radiance range',float(c.min()),float(c.max()))
