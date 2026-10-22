from pathlib import Path
import numpy as np,struct,math,time
# Radiance RGBE scanline decoding preserves values above 1.0.
def read_hdr(path):
 with open(path,'rb') as f:
  if not f.readline().startswith(b'#?'):raise ValueError('Not a Radiance HDR')
  while f.readline().strip():pass
  sy,h,sx,w=f.readline().split();h,w=int(h),int(w)
  if sy!=b'-Y' or sx!=b'+X':raise ValueError('Unsupported HDR orientation')
  out=np.empty((h,w,4),np.uint8)
  for y in range(h):
   head=f.read(4)
   if head[:2]!=b'\x02\x02' or int.from_bytes(head[2:],'big')!=w:raise ValueError('Unsupported HDR scanline')
   for ch in range(4):
    x=0
    while x<w:
     n=f.read(1)[0]
     if n>128:n-=128;out[y,x:x+n,ch]=f.read(1)[0]
     else:out[y,x:x+n,ch]=np.frombuffer(f.read(n),np.uint8)
     x+=n
  return out[:,:,:3].astype(np.float32)*np.exp2(out[:,:,3].astype(np.float32)-136)[:,:,None]
def normalize(v):return v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1e-10)
def sequence(n):
 v=np.arange(n,dtype=np.uint32);r=np.zeros(n,np.float32);k=.5
 for i in range(32):r+=(v&1)*k;v>>=1;k*=.5
 return np.stack((np.arange(n,dtype=np.float32)/n,r),-1)
def directions(face,size):
 a=(np.arange(size,dtype=np.float32)+.5)/size*2-1;u,v=np.meshgrid(a,a);one=np.ones_like(u)
 d=[(one,-v,-u),(-one,-v,u),(u,one,v),(u,-one,-v),(u,-v,one),(-u,-v,-one)][face]
 return normalize(np.stack(d,-1)).reshape(-1,3)
def frame(n):
 up=np.where((np.abs(n[:,2])<.999)[:,None],np.array([0,0,1]),np.array([1,0,0]));t=normalize(np.cross(up,n));return t,np.cross(n,t)
def sample(hdr,d):
 h,w=hdr.shape[:2];u=(np.arctan2(d[...,2],d[...,0])/(2*np.pi)+.5)*w-.5;v=np.arccos(np.clip(d[...,1],-1,1))/np.pi*h-.5
 x=np.floor(u).astype(int);y=np.floor(v).astype(int);a=(u-x)[...,None];b=(v-y)[...,None];x0=x%w;x1=(x+1)%w;y0=np.clip(y,0,h-1);y1=np.clip(y+1,0,h-1)
 return (hdr[y0,x0]*(1-a)+hdr[y0,x1]*a)*(1-b)+(hdr[y1,x0]*(1-a)+hdr[y1,x1]*a)*b
def diffuse_convolution(hdr,normals):
 # Aggregate every HDR pixel by solid angle before fixed world-space integration.
 # Unlike a rotating hemisphere sample set this cannot miss a bright texel's energy.
 height,width=hdr.shape[:2]
 ys=np.arange(0,height,max(1,math.ceil(height/64)));xs=np.arange(0,width,max(1,math.ceil(width/128)))
 ye=np.r_[ys[1:],height];xe=np.r_[xs[1:],width]
 theta0=ys*np.pi/height;theta1=ye*np.pi/height
 phi=((xs+xe)*.5/width-.5)*2*np.pi
 cy=(np.cos(theta0)+np.cos(theta1))*.5;sy=np.sqrt(np.maximum(1-cy*cy,0))
 vectors=np.stack(np.broadcast_arrays(sy[:,None]*np.cos(phi),cy[:,None],sy[:,None]*np.sin(phi)),-1).reshape(-1,3)
 pixel_weights=(np.cos(np.arange(height)*np.pi/height)-np.cos(np.arange(1,height+1)*np.pi/height))*(2*np.pi/width)
 energy=np.add.reduceat(np.add.reduceat(hdr*pixel_weights[:,None,None],ys,axis=0),xs,axis=1).reshape(-1,3)
 solid=((np.cos(theta0)-np.cos(theta1))[:,None]*(xe-xs)[None,:]*(2*np.pi/width)).reshape(-1)
 result=[]
 for begin in range(0,len(normals),128):
  kernel=np.maximum(normals[begin:begin+128]@vectors.T,0)
  result.append((kernel@energy)/np.maximum((kernel@solid)[:,None],1e-12))
 return np.concatenate(result).astype('<f4')

def replace_diffuse(hdr,path):
 # Keep authored specular mips and BRDF LUT byte-for-byte; publish atomically.
 import os,tempfile
 path=Path(path);data=path.read_bytes();header=struct.pack('<4s5I',b'EIBL',1,128,8,32,128)
 expected=24+6*32*32*3*4+sum(6*(128>>i)**2*3*4 for i in range(8))+128*128*2*4
 if len(data)!=expected or data[:24]!=header:raise ValueError('Invalid existing IBL payload')
 diffuse=b''.join(convolve(hdr,face,32).tobytes() for face in range(6))
 temporary=None
 try:
  with tempfile.NamedTemporaryFile(dir=path.parent,suffix='.tmp',delete=False) as f:
   temporary=Path(f.name);f.write(header);f.write(diffuse);f.write(data[24+len(diffuse):])
  os.replace(temporary,path);temporary=None
 finally:
  if temporary is not None:temporary.unlink(missing_ok=True)

def convolve(hdr,face,size,rough=None):
 if rough is None:return diffuse_convolution(hdr,directions(face,size)).reshape(size,size,3)
 ns=directions(face,size);xi=sequence(512);phi=2*np.pi*xi[:,0]
 if rough is None:
  cos=np.sqrt(1-xi[:,1]);sin=np.sqrt(xi[:,1])
 else:
  alpha=max(rough*rough,.001);cos=np.sqrt((1-xi[:,1])/(1+(alpha*alpha-1)*xi[:,1]));sin=np.sqrt(1-cos*cos)
 local=np.stack((np.cos(phi)*sin,np.sin(phi)*sin,cos),-1).astype(np.float32);result=[]
 for begin in range(0,len(ns),512):
  n=ns[begin:begin+512];t,b=frame(n);h=t[:,None]*local[None,:,0,None]+b[:,None]*local[None,:,1,None]+n[:,None]*local[None,:,2,None]
  if rough is None:color=sample(hdr,h).mean(1)
  else:
   l=normalize(2*np.sum(n[:,None]*h,-1,keepdims=True)*h-n[:,None]);weight=np.maximum(np.sum(n[:,None]*l,-1),0)
   color=np.sum(sample(hdr,l)*weight[:,:,None],1)/np.maximum(weight.sum(1)[:,None],1e-6)
  result.append(color)
 return np.concatenate(result).reshape(size,size,3).astype('<f4')
def lut(size=128):
 xi=sequence(512);phi=2*np.pi*xi[:,0];result=np.empty((size,size,2),np.float32)
 for y in range(size):
  r=(y+.5)/size;alpha2=r**4;cos=np.sqrt((1-xi[:,1])/(1+(alpha2-1)*xi[:,1]));sin=np.sqrt(1-cos*cos);h=np.stack((np.cos(phi)*sin,np.sin(phi)*sin,cos),-1)
  nv=(np.arange(size,dtype=np.float32)+.5)/size;v=np.stack((np.sqrt(1-nv*nv),np.zeros(size),nv),-1);vh=np.maximum(v@h.T,0);l=2*vh[:,:,None]*h[None]-v[:,None];nl=np.maximum(l[:,:,2],0)
  gv=2*nv/(nv+np.sqrt(alpha2+(1-alpha2)*nv*nv));gl=2*nl/np.maximum(nl+np.sqrt(alpha2+(1-alpha2)*nl*nl),1e-6)
  vis=gv[:,None]*gl*vh/np.maximum(cos[None]*nv[:,None],1e-6);fc=(1-vh)**5
  result[y,:,0]=np.mean((1-fc)*vis,1);result[y,:,1]=np.mean(fc*vis,1)
 return result.astype('<f4')
if __name__=='__main__':
 import argparse
 parser=argparse.ArgumentParser();parser.add_argument('source');parser.add_argument('output');parser.add_argument('--diffuse-only',action='store_true',help='Replace only diffuse data in an existing IBL');args=parser.parse_args()
 hdr=read_hdr(args.source);print('HDR',hdr.shape,'max',hdr.max(),'mean',hdr.mean(),flush=True)
 if args.diffuse_only:
  replace_diffuse(hdr,args.output);print('Replaced diffuse; specular and BRDF bytes preserved',flush=True);raise SystemExit(0)
 with open(args.output,'wb') as f:
  f.write(struct.pack('<4s5I',b'EIBL',1,128,8,32,128))
  for face in range(6):f.write(convolve(hdr,face,32).tobytes())
  for mip in range(8):
   size=max(1,128>>mip);rough=mip/7
   for face in range(6):
    color=sample(hdr,directions(face,size)).reshape(size,size,3).astype('<f4') if mip==0 else convolve(hdr,face,size,rough)
    f.write(color.tobytes())
   print('Prefilter mip',mip,flush=True)
  f.write(lut().tobytes())
 print('IBL bytes',Path(args.output).stat().st_size,flush=True)
