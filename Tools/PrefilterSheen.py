from pathlib import Path
import argparse, math, struct
import numpy as np
from PrefilterEnvironment import read_hdr, normalize, sequence, directions, frame, sample

def half_vectors(roughness,count):
    xi=sequence(count);alpha=max(roughness*roughness,.001)
    sin=xi[:,1]**(1/(1/alpha+2));cos=np.sqrt(np.maximum(1-sin*sin,0))
    phi=2*np.pi*xi[:,0]
    return np.stack((np.cos(phi)*sin,np.sin(phi)*sin,cos),-1).astype(np.float32)

def convolve(hdr,face,size,roughness):
    ns=directions(face,size);local=half_vectors(max(roughness,.3),2048);result=[]
    for begin in range(0,len(ns),128):
        n=ns[begin:begin+128];t,b=frame(n)
        h=t[:,None]*local[None,:,0,None]+b[:,None]*local[None,:,1,None]+n[:,None]*local[None,:,2,None]
        l=normalize(2*np.sum(n[:,None]*h,-1,keepdims=True)*h-n[:,None])
        weight=np.maximum(np.sum(n[:,None]*l,-1),0)
        result.append(np.sum(sample(hdr,l)*weight[:,:,None],1)/np.maximum(weight.sum(1)[:,None],1e-6))
    return np.concatenate(result).reshape(size,size,3).astype('<f4')

def lambda_helper(x,alpha):
    k=(1-alpha)**2
    a=21.5473+(25.3245-21.5473)*k;b=3.82987+(3.32435-3.82987)*k;c=.19823+(.16801-.19823)*k
    d=-1.97760+(-1.27393+1.97760)*k;e=-4.32054+(-4.85967+4.32054)*k
    return a/(1+b*np.maximum(x,0)**c)+d*x+e

def lut(size=128):
    result=np.zeros((size,size,2),np.float32)
    nv=(np.arange(size,dtype=np.float32)+.5)/size;v=np.stack((np.sqrt(1-nv*nv),np.zeros(size),nv),-1)
    for y in range(size):
        r=max((y+.5)/size,.04);alpha=r*r;h=half_vectors(r,4096);vh=np.maximum(v@h.T,0)
        l=2*vh[:,:,None]*h[None]-v[:,None];nl=np.maximum(l[:,:,2],0)
        def lam(x):return np.exp(np.where(x<.5,lambda_helper(x,alpha),2*lambda_helper(.5,alpha)-lambda_helper(1-x,alpha)))
        visibility=np.clip(1/np.maximum((1+lam(nv[:,None])+lam(nl))*4*nv[:,None]*nl,1e-6),0,1)
        energy=np.mean(visibility*nl*4*vh/np.maximum(h[None,:,2],1e-6),1)
        result[y,:,0]=np.clip(energy,0,1);result[y,:,1]=result[y,:,0]
    return result.astype('<f4')

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('source');parser.add_argument('output');args=parser.parse_args()
    hdr=read_hdr(args.source)
    with open(args.output,'wb') as out:
        out.write(struct.pack('<4s4I',b'SIBL',1,64,7,128))
        for mip in range(7):
            size=max(1,64>>mip)
            for face in range(6):out.write(convolve(hdr,face,size,mip/6).tobytes())
            print('Charlie mip',mip,flush=True)
        out.write(lut().tobytes())
    print('Sheen environment bytes',Path(args.output).stat().st_size,flush=True)
