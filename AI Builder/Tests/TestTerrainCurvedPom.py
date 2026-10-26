"""Run production curved-terrain depth/Jacobian GLSL on headless Vulkan.

Requires an x64 MSVC developer environment and VULKAN_SDK. No engine window.
"""
from pathlib import Path
import argparse,math,os,subprocess,re
ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',required=True,type=Path);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    sdk=Path(os.environ['VULKAN_SDK']);source=(ROOT/'Assets/Shaders/Raster/StandardLighting.glsl').read_text(encoding='utf-8')
    geometry=source[source.index('uniform bool terrainBatch;',source.index('uniform sampler2DArray terrainSurfaceColor')):source.index('struct TerrainSurfaceResult')]
    geometry=geometry.replace('uniform bool terrainBatch;','bool terrainBatch;').replace('uniform sampler2D terrainHeights;','int terrainHeights=0;').replace('uniform sampler2DArray terrainBatchHeights;','int terrainBatchHeights=1;').replace('uniform samplerBuffer terrainPomField;','int terrainPomField=2;').replace('uniform int terrainPomHeightOffset;','int terrainPomHeightOffset=18;')
    vertexSeed=source[source.index('vec4 TerrainFieldSeed('):source.index('void TerrainGeometrySetup(')]
    dual=source[source.index('mat3 TerrainUvDualFrame('):source.index('TerrainSurfaceResult EvaluateTerrainSurface')]
    production=source[source.index('float TerrainPatternHash('):source.index('// Bounds refer to')]
    production=re.sub(r'\bTerrain[A-Za-z0-9_]*',lambda m:'Prod'+m.group(0),production).replace('sampler2DArray image','int image').replace('SrgbToLinear','ProdSrgbToLinear')
    production=re.sub(r'\bpatch\b','sampleBranch',production)
    production='vec3 ProdSrgbToLinear(vec3 v){return v;}\n'+production
    evaluate=source[source.index('TerrainSurfaceResult EvaluateTerrainSurface'):source.index('\n#endif',source.index('TerrainSurfaceResult EvaluateTerrainSurface'))]
    evaluate=evaluate.replace('--remainingSteps;', '--remainingSteps;++counters[scenario()*80+1];')
    prefix='''#version 460
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint counters[];};
struct Geometry {vec4 info;mat4 localFromWorld;vec4 textureU,textureV,bounds,fieldSeed;};Geometry terrainGeometry;
int terrainPomField=2;bool terrainPomFieldEnabled=false;vec4 terrainPomFieldBounds=vec4(-1,-1,1,1);
int scenario(){return int(gl_GlobalInvocationID.z);}
vec4 fieldRegion(int node){
 bool multi=scenario()>=84;
 if(node==0)return vec4(-1,-1,2,-1);
 if(node>=5){int q=node-5;return vec4(-1.+float(q%2)*.5,-1.+float(q/2)*.5,.5,float(q*1089));}
 int q=node-1;float offset=float((multi?q+3:q)*1089);
 return vec4(-1.+float(q%2),-1.+float(q/2),1.,multi&&node==1?-1.:offset);
}
vec4 texelFetch(int image,int index){
 bool multi=scenario()>=84;
 if(index<18){counters[scenario()*80+2]++;int node=index/2;if(index%2==0)return fieldRegion(node);
  if(node==0)return vec4(1,2,3,(scenario()==88||scenario()==89||scenario()>=100)?-1:4);
  return multi&&node==1?vec4(5,6,7,8):vec4(-1);
 }
 counters[scenario()*80]++;vec4 values=vec4(0);
 for(int c=0;c<4;++c){int sampleIndex=(index-18)*4+c,slot=sampleIndex/1089,p=sampleIndex%1089;
  vec4 region=multi?(slot<4?fieldRegion(slot+5):fieldRegion(slot-2)):fieldRegion(slot+1);
  vec2 point=region.xy+vec2(p%33,p/33)*(region.z/32.);values[c]=.1*point.x+.15*point.y;}
 return values;
}
float heightAt(ivec2 p){
 if(scenario()>=102&&scenario()<104)return .001*float(p.x*p.x+3*p.y);
 if(scenario()>=74)return 0.;
 if(scenario()>=50)return .001*float(p.x*p.x+3*p.y);
 if(scenario()>=24)return 0.;
 int field=(scenario()-8)/4;vec2 q=vec2(p)/8.-.5;
 if(field==0)return .12;
 if(field==1)return .2+.7*q.x-.3*q.y;
 if(field==2)return .5-.6*abs(q.x)-.4*abs(q.y);
 return .3+q.x*q.y;
}
vec4 texelFetch(int image,ivec2 p,int level){counters[scenario()*80]++;return vec4(heightAt(p));}
vec4 texelFetch(int image,ivec3 p,int level){counters[scenario()*80]++;return vec4(heightAt(p.xy));}
'''
    suffix='''
void main(){
 int s=scenario();
 if(s>=148){
  int k=s-148;bool enabled=(k%2)==1;float coverage=k<4?(k<2?1.:.001):0.;
  vec3 L=normalize(vec3(.6,.8,.3));vec3 base=vec3(1,2,3),displaced=base-normalize(vec3(.5,.8,.3))*(k<6?.586:0.);
  vec3 receiver=TerrainShadowReceiver(base,displaced,coverage,enabled);
  // Project a coarse/displaced terrain plane into light depth. Its own plane
  // must not shadow the receiver, while an independent blocker just above it must.
  vec3 terrainPlane=coverage>0.&&!enabled?base:displaced;
  float receiverDepth=-dot(L,receiver),terrainDepth=-dot(L,terrainPlane);
  float error=receiverDepth-.0001>terrainDepth?1.:0.;
  float blockerDepth=-dot(L,terrainPlane+L*.02);
  if(receiverDepth-.0001<=blockerDepth)error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=140){
  int k=s-140;float distances[4]=float[4](0.,30.,50.,80.);bool shadow=k<4;
  terrainPomShadows=false;terrainPomFieldEnabled=false;terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1000,-1000,1000,1000);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int i=0;i<16;++i){terrainSurfaceInfo[i]=vec4(-1,1,0,0);terrainSurfaceMaterial[i]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);vec3 origin=vec3(0,.5,0);terrainPomFadeOrigin=origin+vec3(0,0,distances[k%4]);
  counters[s*80+1]=0;counters[s*80+3]=0;
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),origin,vec3(0),normalize(vec3(.6,.5,.4)),shadow);
  float error=abs(hit.visibility-1.);
  if(shadow)error=max(error,max(abs(hit.rayDepth),float(counters[s*80+1]+counters[s*80+3])));
  else if(counters[s*80+3]==0)error+=1.;
  if(!shadow&&k%4<2&&(counters[s*80+1]==0||hit.rayDepth<=0.))error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=132){
  int k=s-132;float distances[8]=float[8](50.,80.,100.,1000.,49.,50.,80.,30.);
  bool shadow=k<5||k==7;
  terrainPomFieldEnabled=false;terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1000,-1000,1000,1000);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int i=0;i<16;++i){terrainSurfaceInfo[i]=vec4(-1,1,0,0);terrainSurfaceMaterial[i]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);vec3 origin=vec3(0,.5,0);terrainPomFadeOrigin=origin+vec3(0,0,distances[k]);
  counters[s*80+1]=0;counters[s*80+3]=0;
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),origin,vec3(0),normalize(vec3(.6,.5,.4)),shadow);
  float error=abs(hit.visibility-1.);
  if(k<4)error=max(error,max(abs(hit.rayDepth),float(counters[s*80+1]+counters[s*80+3])));
  else if(counters[s*80+3]==0)error+=1.;
  if(k==7&&(counters[s*80+1]==0||hit.rayDepth<=0.))error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=128){
  terrainPomFieldEnabled=false;terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1000,-1000,1000,1000);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int i=0;i<16;++i){terrainSurfaceInfo[i]=vec4(-1,1,0,0);terrainSurfaceMaterial[i]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);vec3 origin=vec3(0,.5,0);terrainPomFadeOrigin=origin+vec3(0,0,s<130?40.:30.);counters[s*80+1]=0;
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),origin,vec3(0),normalize(vec3(1,.00001,0)),s%2==1);
  float error=max(abs(hit.rayDepth),abs(hit.visibility-(s<130?1.:0.)));if(counters[s*80+1]==0)error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=122){
  terrainPomFieldEnabled=false;terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1000,-1000,1000,1000);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int i=0;i<16;++i){terrainSurfaceInfo[i]=vec4(-1,1,0,0);terrainSurfaceMaterial[i]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);vec3 origin=vec3(0,.5,0);
  terrainPomFadeOrigin=origin+vec3(0,0,s>=126?30.:s>=124?80.:50.);counters[s*80+1]=0;
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),origin,vec3(0),normalize(vec3(.6,.5,.4)),s%2==1);
  float error=abs(hit.visibility-1.);
  if(s<126)error=max(error,max(abs(hit.rayDepth),float(counters[s*80+1])));
  else if(counters[s*80+1]==0||hit.rayDepth<=0.)error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=112){
  float distances[10]=float[10](0.,29.,30.,35.,40.,45.,49.,50.,65.,80.);
  float expected[10]=float[10](1.,1.,1.,.84375,.5,.15625,.00725,0.,0.,0.);
  results[s]=vec4(TerrainPomDistanceFade(vec2(30,80),distances[s-112])-expected[s-112],0,0,1);return;
 }
 if(s>=106){
  terrainPomFieldEnabled=true;terrainGeometry.info=vec4(32,0,1,1);terrainGeometry.bounds=vec4(-1,-1,1,1);
  terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  vec2 start=s==110?vec2(.75):s==111?vec2(2):vec2(-.75);
  terrainGeometry.fieldSeed=TerrainFieldSeed(s==107?vec2(.75,-.75):start);
  if(s==108)terrainGeometry.fieldSeed=vec4(0,0,0,-1);
  if(s==109){terrainGeometry.textureU=vec4(2,0,.3,.2);terrainGeometry.textureV=vec4(-.4,0,-1.5,.1);}
  TerrainBaseCell cache=TerrainBaseCache();float error=0.;
  for(int i=0;i<40;++i){vec2 point=s>=110?start:i==0?start:vec2(-.9+float(i)*1.8/39.,-.4);
   vec2 lookup=s==109?inverse(mat2(2,.4,.3,1.5))*(point-vec2(.2,-.1)):point;
   counters[s*80+2]=0;float h=TerrainBaseHeightCached(lookup,cache);
   if(i==0&&(s==106||s==109)&&counters[s*80+2]!=0)error+=1.;
   if(s>=110){if(cache.valid||terrainGeometry.fieldSeed.w>=0.)error+=1.;}
   else error=max(error,abs(h-(.1*point.x+.15*point.y)));
  }
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=102){
  terrainPomFieldEnabled=s>=104;terrainBatch=s%2==1;terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1,-1,1,1);
  terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  vec2 point=s==105?vec2(-.001,-.4):s==104?vec2(-.046875):vec2(.06,.04);
  float e=.1/terrainGeometry.info.x;vec2 lo=max(point-vec2(e),terrainGeometry.bounds.xy),hi=min(point+vec2(e),terrainGeometry.bounds.zw);
  counters[s*80]=0;
  vec2 reference=vec2((TerrainBaseHeight(vec2(hi.x,point.y))-TerrainBaseHeight(vec2(lo.x,point.y)))/(hi.x-lo.x),
                      (TerrainBaseHeight(vec2(point.x,hi.y))-TerrainBaseHeight(vec2(point.x,lo.y)))/(hi.y-lo.y));
  uint coldReads=counters[s*80];TerrainBaseCell cache;cache.valid=false;TerrainBaseHeightCached(point,cache);counters[s*80]=0;
  vec2 actual=TerrainBaseGradientCached(point,cache);float error=length(actual-reference);
  if(s<105&&counters[s*80]>=coldReads)error+=1.;
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=76){
  terrainPomFieldEnabled=true;terrainGeometry.info=vec4(32,0,1,1);terrainGeometry.bounds=vec4(-1,-1,1,1);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  if(s<88){
   TerrainBaseCell cache;cache.valid=false;float error=0.;
   for(int i=0;i<40;++i){vec2 point=vec2(-.9+float(i)*1.8/39.,((s%2)==0?-.4:.4));
    vec2 lookup=point;
    if(s%4>=2){point=point.yx;terrainGeometry.textureU=vec4(2,0,.3,.2);terrainGeometry.textureV=vec4(-.4,0,-1.5,.1);lookup=inverse(mat2(2,.4,.3,1.5))*(point-vec2(.2,-.1));}
    float height=TerrainBaseHeightCached(lookup,cache);error=max(error,abs(height-(.1*point.x+.15*point.y)));}
   results[s]=vec4(error,0,0,1);return;
  }
  if(s<90){TerrainBaseCell cache;cache.valid=false;TerrainBaseHeightCached(vec2(.4,.4),cache);results[s]=vec4(cache.valid?1.:0.,0,0,1);return;}
  for(int id=0;id<16;++id){terrainSurfaceInfo[id]=vec4(-1,1,0,0);terrainSurfaceMaterial[id]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);int k=(s-90)/2;vec2 start;vec3 V;float expectedVisibility=1.,expectedDepth=0.;
  if(s>=100){start=vec2(-.2,.8);V=normalize(vec3(-1,.5,0));expectedVisibility=0.;}
  else if(s>=98){start=vec2(-.95,0);V=normalize(vec3(1,.05,0));expectedVisibility=0.;}
  else{
   start=k==0?vec2(.1,0):k==1?vec2(-.1,0):k==2?vec2(0,.1):vec2(.8,.8);
   V=normalize(k==0?vec3(.8,.3,0):k==1?vec3(-.8,.3,0):k==2?vec3(0,.4,.8):vec3(1,.5,1));
   expectedDepth=.25/(V.y-.1*V.x-.15*V.z);
  }
  vec3 origin=vec3(start.x,.5+.1*start.x+.15*start.y,start.y);
  TerrainSurfaceResult hit=EvaluateTerrainSurface(normalize(vec3(-.1,1,-.15)),vec2(start.x,-start.y),origin,vec3(0),V,s%2==1);
  results[s]=vec4(max(abs(hit.visibility-expectedVisibility),abs(hit.rayDepth-expectedDepth)),0,0,1);return;
 }
 if(s>=74){
  terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-1000,-1000,1000,1000);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int id=0;id<16;++id){terrainSurfaceInfo[id]=vec4(-1,1,0,0);terrainSurfaceMaterial[id]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);counters[s*80+1]=0;
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),vec3(0,.5,0),vec3(0),normalize(vec3(1,.00001,0)),s%2==1);
  float expected=64.;
  results[s]=vec4(max(abs(float(counters[s*80+1])-expected),max(abs(hit.visibility),abs(hit.rayDepth))),0,0,1);return;
 }
 if(s>=58){
  int k=s-58;float error=0.;vec2 dx=vec2(.0001*exp2(float(k%6)),.00007),dy=vec2(-.00004,.0002*exp2(float(k%5)));
  ProdTerrainPatternData cached=ProdTerrainPattern(vec2(0));vec3 key=vec3(1e20),lods=vec3(0);
  float layer=float(k%3),mean=textureLod(terrainSurfaceAoHeight,vec3(.5,.5,layer),16.).g;
  for(int i=0;i<32;++i){
   vec2 uv=vec2(-2.1+float(k)*.73,.91-float(k)*.43)+float(i)*vec2(k%2==0?.003:.67,k%3==0?-.41:.002);
   if(ProdTerrainPatternUpdate(uv,key,cached))lods=ProdTerrainHeightLods(dx,dy,cached);
   ProdTerrainPatternData fresh=ProdTerrainPattern(uv);
   error=max(error,length(fresh.weights-cached.weights));error=max(error,length(fresh.a-cached.a));error=max(error,length(fresh.b-cached.b));error=max(error,length(fresh.c-cached.c));
   float reference=ProdTerrainSample(terrainSurfaceAoHeight,uv,layer,dx,dy,fresh,0).g;
   error=max(error,abs(reference-ProdTerrainHeightValue(uv,layer,cached,lods,mean)));
  }
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=50){
  terrainGeometry.info=vec4(8,0,1,1);terrainBatch=s%2==1;
  TerrainBaseCell cache;cache.valid=false;float saved[64];int mode=(s-50)/2;
  counters[s*80]=0;
  for(int i=0;i<64;++i){float x=mode==0?.02+float(i)*.00001:mode==1?.124+float(i)*.0001:mode==2?-.49+float(i)*.015:.7+float(i)*.0001;saved[i]=TerrainBaseHeightCached(vec2(x,.03),cache);}
  uint cachedReads=counters[s*80];counters[s*80]=0;float error=0.;
  for(int i=0;i<64;++i){float x=mode==0?.02+float(i)*.00001:mode==1?.124+float(i)*.0001:mode==2?-.49+float(i)*.015:.7+float(i)*.0001;error=max(error,abs(saved[i]-TerrainBaseHeight(vec2(x,.03))));}
  if(cachedReads>=counters[s*80])error+=1.;results[s]=vec4(error,0,0,1);return;
 }
 if(s>=48){
  terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-.1,-.1,.1,.1);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int id=0;id<16;++id){terrainSurfaceInfo[id]=vec4(-1,1,0,0);terrainSurfaceMaterial[id]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);terrainSurfaceInfo[1]=vec4(1,1,.5,1);
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),vec2(0),vec3(0,.5,0),vec3(0),normalize(vec3(1,.01,0)),s%2==1);
  float error=max(abs(hit.visibility-.76923077),abs(hit.rayDepth));
  if(s==48)error=max(error,length(hit.color-vec3(1,0,0)));
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=40){
  terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-100,-100,100,100);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int id=0;id<16;++id){terrainSurfaceInfo[id]=vec4(-1,1,0,0);terrainSurfaceMaterial[id]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);vec3 origin=vec3(0,.5,0),V=vec3(.6,.8,0),N=vec3(0,1,0);float expected=0.;
  if(s<=41){terrainGeometry.bounds=vec4(-.1,-.1,.1,.1);V=normalize(vec3(1,.01,0));}
  else if(s<=43){N=vec3(.6,.8,0);expected=.5625;}
  else if(s<=45){N=vec3(-.8,.6,0);V=vec3(.8,.6,0);expected=.25/.6;}
  else terrainGeometry.bounds=vec4(0,0,.5,.5);
  TerrainSurfaceResult hit=EvaluateTerrainSurface(N,vec2(0),origin,vec3(0),V,s%2==1);
  float error=s<=41?hit.visibility:max(abs(hit.visibility-1.),abs(hit.rayDepth-expected));
  results[s]=vec4(error,0,0,1);return;
 }
 if(s>=24){
  terrainGeometry.info=vec4(8,0,1,1);terrainGeometry.bounds=vec4(-100,-100,100,100);terrainBatch=false;
  terrainGeometry.localFromWorld=mat4(1);terrainGeometry.textureU=vec4(1,0,0,0);terrainGeometry.textureV=vec4(0,0,-1,0);
  for(int id=0;id<16;++id){terrainSurfaceInfo[id]=vec4(-1,1,0,0);terrainSurfaceMaterial[id]=vec4(1,0,1,0);}
  terrainSurfaceInfo[0]=vec4(0,1,.5,1);int k=(s-24)%8;
  vec3 origin=vec3(-.3+.1*float(k),.5,.1),V=normalize(vec3(.6-.15*float(k%4),.2+.1*float(k%3),.4));
  TerrainSurfaceResult hit=EvaluateTerrainSurface(vec3(0,1,0),origin.xz*vec2(1,-1),origin,vec3(0),V,s>=32);
  vec2 expectedUv=origin.xz*vec2(1,-1)-V.xz*vec2(1,-1)*hit.rayDepth;
  float error=abs(hit.rayDepth-expectedDistance[k]);
  if(s<32)error=max(error,length(hit.color.xy-expectedUv));
  results[s]=vec4(error,0,0,1);return;
 }
 if(s<8){
  vec3 u=vec3(1,0,0),v=vec3(0,0,-1),n=vec3(0,1,0);
  if(s==1){u*=3;v*=.2;}
  if(s==2)v+=u*.8;
  if(s==3){u.y=.7;v.y=-.3;n=normalize(cross(u,v));}
  if(s==4){u=vec3(0,1,0);v=vec3(-1,0,0);n=vec3(0,0,1);}
  if(s==5)u=-u;
  if(s==6){u=vec3(0);v=vec3(0);}
  if(s==7){u.y=5;v.y=-4;n=normalize(cross(u,v));}
  mat3 frame=TerrainUvDualFrame(u,v,n);
  mat3 actual=transpose(frame)*(s==6?frame:mat3(u,v,n));
  float error=0.;for(int a=0;a<3;++a)for(int b=0;b<3;++b)error=max(error,abs(actual[a][b]-float(a==b)));
  results[s]=vec4(error,0,0,1);return;
 }
 int k=(s-8)%4;
 vec2 locations[4]=vec2[4](vec2(-.31,-.28),vec2(-.32,.29),vec2(.27,-.33),vec2(.32,.28));
 vec2 xz=locations[k];terrainGeometry.info=vec4(8,k%2,1.+float(k)*.7,1);terrainBatch=k%2==1;
 vec3 hit=vec3(xz.x,expectedHeight[s-8]+.5-.63*.586/terrainGeometry.info.z,xz.y);
 vec3 ray=normalize(vec3(k%2==0?.7:-.4,.12+.2*float(k),.6));float distance=1.1+.3*float(k);
 float depth=TerrainTraceDepth(hit+ray*distance,ray,distance,.586);
 results[s]=vec4(depth-.63,0,0,1);
}
'''
    # Independently interpolate the actual triangle vertices with barycentric coordinates.
    def h(field,x,z):
        x=x/8-.5;z=z/8-.5
        return [.12,.2+.7*x-.3*z,.5-.6*abs(x)-.4*abs(z),.3+x*z][field]
    def reference(field,x,z):
        import math
        q=((x+.5)*8,(z+.5)*8);i,j=map(math.floor,q)
        points=[(i,j),(i+1,j),(i,j+1)] if q[0]-i+q[1]-j<=1 else [(i+1,j+1),(i,j+1),(i+1,j)]
        (ax,ay),(bx,by),(cx,cy)=points;det=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
        a=((by-cy)*(q[0]-cx)+(cx-bx)*(q[1]-cy))/det;b=((cy-ay)*(q[0]-cx)+(ax-cx)*(q[1]-cy))/det
        return a*h(field,ax,ay)+b*h(field,bx,by)+(1-a-b)*h(field,cx,cy)
    values=[reference(f,*p) for f in range(4) for p in [(-.31,-.28),(-.32,.29),(.27,-.33),(.32,.28)]]
    def detail(u,v):return .5+.2*math.sin(2*math.pi*u)+.15*math.cos(2*math.pi*v)
    distances=[]
    for k in range(8):
        v=[.6-.15*(k%4),.2+.1*(k%3),.4];length=math.sqrt(sum(x*x for x in v));v=[x/length for x in v];limit=.5/v[1]
        def residual(t):return t*v[1]/.5-(1-detail(-.3+.1*k-v[0]*t,-.1+v[2]*t))
        low=0
        for step in range(1,100001):
            high=limit*step/100000
            if residual(high)>=0:break
            low=high
        for step in range(32):
            mid=(low+high)*.5
            if residual(mid)<0:low=mid
            else:high=mid
        distances.append((low+high)*.5)
    stubs='''
struct TerrainSurfaceResult{vec3 color,normal;float roughness,ao,coverage,rayDepth,visibility;};
struct TerrainPatternData{int dummy;};
TerrainPatternData TerrainPattern(vec2 p){return TerrainPatternData(0);}
bool terrainSurfaceEnabled=true,terrainPomShadows=true;
int terrainSurfaceAoHeight=2,terrainSurfaceColor=3,terrainSurfaceNormalRoughness=4,terrainSurfaceWeights=5;
vec4 terrainSurfaceInfo[16],terrainSurfaceMaterial[16];
vec3 terrainPomFadeOrigin=vec3(0);vec2 terrainPomFadeRange=vec2(30,80);
float FakeDx(float p){return 0.;}float FakeDy(float p){return 0.;}
vec2 FakeDx(vec2 p){return vec2(.001,0);}vec2 FakeDy(vec2 p){return vec2(0,.001);}
vec3 FakeDx(vec3 p){return vec3(.001,0,0);}vec3 FakeDy(vec3 p){return vec3(0,0,-.001);}
#define dFdx FakeDx
#define dFdy FakeDy
ivec3 textureSize(int image,int level){return ivec3(4096,4096,1);}
vec4 texture(int image,vec3 p){return p.z<.5?(scenario()>=48&&scenario()<74?vec4(.5,.5,0,0):vec4(1,0,0,0)):vec4(0);}
vec4 TerrainSample(int image,vec2 uv,float layer,vec2 dx,vec2 dy,TerrainPatternData pattern,int kind){
 if(image==terrainSurfaceAoHeight)++counters[scenario()*80+3];
 if(image==4)return vec4(.5,.5,1,.8);
 if(image==3)return scenario()>=48?vec4(float(layer>.5),0,0,1):vec4(uv,0,1);
 if(scenario()>=48)return vec4(1,layer>.5?1.:.5,0,0);
 if(scenario()>=40){float value=scenario()>=46?1.:scenario()>=42&&scenario()<=43?.1:.5;return vec4(1,value,0,0);}
 float height=.5+.2*sin(6.28318530718*uv.x)+.15*cos(6.28318530718*uv.y);
 return vec4(1,height,0,0);
}
float TerrainIntervalMaximum(vec2 a,vec2 b,float layer,vec2 dx,vec2 dy){return 1.;}
vec2 TerrainPomGradient(vec2 a,vec2 b,vec2 c,float d,vec2 e){return a;}
'''
    constants='const float expectedHeight[16]=float[16]('+','.join(format(x,'.9f') for x in values)+');\n'
    stubs+='''
vec4 textureLod(int image,vec3 p,float level){return vec4(.6,.5+.25*sin(p.x*3.+p.y*2.+p.z*.37)+.001*level,.7,1.);}
vec4 textureGrad(int image,vec3 p,vec2 dx,vec2 dy){return image==terrainSurfaceWeights?texture(image,p):textureLod(image,p,0.);}
bool TerrainPatternUpdate(vec2 uv,inout vec3 key,inout TerrainPatternData pattern){pattern=TerrainPattern(uv);return true;}
vec3 TerrainHeightLods(vec2 dx,vec2 dy,TerrainPatternData pattern){return vec3(0);}
float TerrainHeightValue(vec2 uv,float layer,TerrainPatternData pattern,vec3 lods,float mean){return TerrainSample(terrainSurfaceAoHeight,uv,layer,vec2(0),vec2(0),pattern,0).g;}
'''
    comp=out/'curved-pom.comp';spv=out/'curved-pom.spv';comp.write_text(prefix+vertexSeed+geometry+dual+stubs+production+evaluate+constants+'const float expectedDistance[8]=float[8]('+','.join(format(x,'.9f') for x in distances)+');\n'+suffix,encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(spv),str(comp)],check=True)
    subprocess.run([str(sdk/'Bin/spirv-val.exe'),'--target-env','vulkan1.2',str(spv)],check=True)
    harness=(ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=156;')
    a=harness.index('    const char* names[]=');b=harness.index('    vkDestroyCommandPool',a)
    checks='''    for(int test=0;test<cases;++test){float error=values[test*4];
        std::cout<<"curved terrain case "<<test<<": error "<<error<<"\\n";
        require(std::isfinite(error)&&std::abs(error)<(test<24?.0001f:.002f),"UV metric or nonlinear terrain depth mismatch");}
    std::cout<<"PASS: 156 production GLSL terrain metric/depth/intersection/boundary/cache/parity/fixed-64-step/cross-block/LOD/source-coverage cases, no window\\n";
'''
    cpp=out/'curved-pom.cpp';exe=out/'curved-pom.exe';cpp.write_text(harness[:a]+checks+harness[b:],encoding='utf-8')
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'curved-pom.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
        subprocess.run([str(exe),str(spv)],check=True)
    finally:exe.unlink(missing_ok=True)

if __name__=='__main__':main()
