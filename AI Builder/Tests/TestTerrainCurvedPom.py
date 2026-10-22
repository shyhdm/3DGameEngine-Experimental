"""Run production curved-terrain depth/Jacobian GLSL on headless Vulkan.

Requires an x64 MSVC developer environment and VULKAN_SDK. No engine window.
"""
from pathlib import Path
import argparse,math,os,subprocess
ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',required=True,type=Path);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    sdk=Path(os.environ['VULKAN_SDK']);source=(ROOT/'Assets/Shaders/Raster/StandardLighting.glsl').read_text(encoding='utf-8')
    geometry=source[source.index('uniform bool terrainBatch;',source.index('uniform sampler2DArray terrainSurfaceColor')):source.index('struct TerrainSurfaceResult')]
    geometry=geometry.replace('uniform bool terrainBatch;','bool terrainBatch;').replace('uniform sampler2D terrainHeights;','int terrainHeights=0;').replace('uniform sampler2DArray terrainBatchHeights;','int terrainBatchHeights=1;')
    dual=source[source.index('mat3 TerrainUvDualFrame('):source.index('TerrainSurfaceResult EvaluateTerrainSurface')]
    evaluate=source[source.index('TerrainSurfaceResult EvaluateTerrainSurface'):source.index('\n#endif',source.index('TerrainSurfaceResult EvaluateTerrainSurface'))]
    prefix='''#version 460
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint counters[];};
struct Geometry {vec4 info;mat4 localFromWorld;vec4 textureU,textureV;};Geometry terrainGeometry;
int scenario(){return int(gl_GlobalInvocationID.z);}
float heightAt(ivec2 p){
 if(scenario()>=24)return 0.;
 int field=(scenario()-8)/4;vec2 q=vec2(p)/8.-.5;
 if(field==0)return .12;
 if(field==1)return .2+.7*q.x-.3*q.y;
 if(field==2)return .5-.6*abs(q.x)-.4*abs(q.y);
 return .3+q.x*q.y;
}
vec4 texelFetch(int image,ivec2 p,int level){return vec4(heightAt(p));}
vec4 texelFetch(int image,ivec3 p,int level){return vec4(heightAt(p.xy));}
'''
    suffix='''
void main(){
 int s=scenario();
 if(s>=24){
  terrainGeometry.info=vec4(8,0,1,1);terrainBatch=false;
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
struct TerrainSurfaceResult{vec3 color,normal;float roughness,ao,coverage,rayDepth;};
struct TerrainPatternData{int dummy;};
TerrainPatternData TerrainPattern(vec2 p){return TerrainPatternData(0);}
bool terrainSurfaceEnabled=true;
int terrainSurfaceAoHeight=2,terrainSurfaceColor=3,terrainSurfaceNormalRoughness=4,terrainSurfaceWeights=5;
vec4 terrainSurfaceInfo[16],terrainSurfaceMaterial[16];
vec3 terrainPomFadeOrigin=vec3(0);vec2 terrainPomFadeRange=vec2(30,80);
float FakeDx(float p){return 0.;}float FakeDy(float p){return 0.;}
vec2 FakeDx(vec2 p){return vec2(.001,0);}vec2 FakeDy(vec2 p){return vec2(0,.001);}
vec3 FakeDx(vec3 p){return vec3(.001,0,0);}vec3 FakeDy(vec3 p){return vec3(0,0,-.001);}
#define dFdx FakeDx
#define dFdy FakeDy
ivec3 textureSize(int image,int level){return ivec3(4096,4096,1);}
vec4 texture(int image,vec3 p){return p.z<.5?vec4(1,0,0,0):vec4(0);}
vec4 TerrainSample(int image,vec2 uv,float layer,vec2 dx,vec2 dy,TerrainPatternData pattern,int kind){
 if(image==4)return vec4(.5,.5,1,.8);
 if(image==3)return vec4(uv,0,1);
 float height=.5+.2*sin(6.28318530718*uv.x)+.15*cos(6.28318530718*uv.y);
 return vec4(1,height,0,0);
}
float TerrainIntervalMaximum(vec2 a,vec2 b,float layer,vec2 dx,vec2 dy){return 1.;}
vec2 TerrainPomGradient(vec2 a,vec2 b,vec2 c,float d,vec2 e){return a;}
'''
    constants='const float expectedHeight[16]=float[16]('+','.join(format(x,'.9f') for x in values)+');\n'
    comp=out/'curved-pom.comp';spv=out/'curved-pom.spv';comp.write_text(prefix+geometry+dual+stubs+evaluate+constants+'const float expectedDistance[8]=float[8]('+','.join(format(x,'.9f') for x in distances)+');\n'+suffix,encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(spv),str(comp)],check=True)
    subprocess.run([str(sdk/'Bin/spirv-val.exe'),'--target-env','vulkan1.2',str(spv)],check=True)
    harness=(ROOT/'AI Builder/Tests/RadianceCascadeLodTest.cpp').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=40;')
    a=harness.index('    const char* names[]=');b=harness.index('    vkDestroyCommandPool',a)
    checks='''    for(int test=0;test<cases;++test){float error=values[test*4];
        std::cout<<"curved terrain case "<<test<<": error "<<error<<"\\n";
        require(std::isfinite(error)&&std::abs(error)<(test<24?.0001f:.002f),"UV metric or nonlinear terrain depth mismatch");}
    std::cout<<"PASS: 40 production GLSL terrain metric/depth/intersection cases, no window\\n";
'''
    cpp=out/'curved-pom.cpp';exe=out/'curved-pom.exe';cpp.write_text(harness[:a]+checks+harness[b:],encoding='utf-8')
    try:
        subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'curved-pom.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
        subprocess.run([str(exe),str(spv)],check=True)
    finally:exe.unlink(missing_ok=True)

if __name__=='__main__':main()
