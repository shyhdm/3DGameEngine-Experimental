"""Execute production secondary terrain sampling on Vulkan, without an engine window.

Texture reads are deterministic fixtures; geometry, stochastic blending, layer
weights, color conversion and material response execute the production GLSL.
"""
import argparse, os, subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=False)
    sdk=Path(os.environ['VULKAN_SDK'])
    source=(ROOT/'Assets/Shaders/RayTracing/Tracing/RayReflections.glsl').read_text(encoding='utf-8')
    production=source[source.index('float TerrainPatternHash('):source.index('struct RaySurface {')]
    prefix='''#version 460
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Output {vec4 outputData[];};
layout(std430,binding=1) buffer Stats {uint counters[];};
struct Hit {float t;int instanceIndex,triangleIndex;vec2 bary;};
int scenario(){return int(gl_GlobalInvocationID.z);}
vec3 SafeNormalize(vec3 v){return v*inversesqrt(max(dot(v,v),1e-30));}
vec3 linearColor(vec3 c){return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));}
int materialIndex(Hit hit){return 0;}
vec4 dataFloat(int p){
 if(p==76)return vec4(1,scenario()==0?-1:100,0,0);
 if(p==100)return vec4(1,2,3,4);
 if(p==101)return vec4(129,0,0,0);
 if(p>=102&&p<134){int id=(p-102)/2;
  if(p%2==0)return id<2?vec4(10+id*3,11+id*3,12+id*3,2):vec4(-1,-1,-1,1);
  return vec4(scenario()==4?2:1,scenario()==4?.1:0,scenario()==5?0:1,0);
 }
 return vec4(0);
}
vec4 triangleAt(int p){if(p==0)return vec4(-.5,.5,-.5,0);if(p==1)return vec4(.5,.5,-.5,0);return vec4(-.5,.5,.5,0);}
vec4 instanceAt(int p){if(p==5)return vec4(8,0,0,0);if(p==6)return vec4(0,8,0,0);if(p==7)return vec4(0,0,8,0);return vec4(0,0,0,1);}
vec2 rawUv(Hit h,int set,int v){return v==0?vec2(.48,.52):v==1?vec2(.52,.52):vec2(.48,.48);}
float mapLod(Hit hit,int offset,vec2 a,vec2 b,float footprint,vec3 ray){return 0;}
vec4 baseSample(int offset,vec2 uv,bool linearFilter,float lod,ivec2 wrap){
 if(offset<=4){if(offset!=1)return vec4(0);if(scenario()==1)return vec4(0);if(scenario()==2)return vec4(.5,0,0,0);if(scenario()==3)return vec4(.5,.5,0,0);return vec4(1,0,0,0);}
 if(offset==10)return vec4(.4,.2,.1,1);if(offset==13)return vec4(.2,.6,.3,1);
 if(offset==11||offset==14){float n=scenario()>=5&&lod<10?sin(uv.x*6.28)*.2:0;return vec4(.5+n,.5,1,.6);}
 return vec4(.7,.4,0,1);
}
'''
    suffix='''
void main(){
 Hit h;h.t=1;h.instanceIndex=0;h.triangleIndex=0;h.bary=vec2(gl_LocalInvocationID.xy)/16.0;
 vec3 normal=scenario()==6?normalize(vec3(.3,1,.2)):vec3(0,1,0);
 RayTerrainResult r=rayTerrainSurface(h,normal,.001,vec3(0,-1,0));
 float error=0;vec3 expected=scenario()==3?(linearColor(vec3(.4,.2,.1))+linearColor(vec3(.2,.6,.3)))*.5:linearColor(vec3(.4,.2,.1));
 if(scenario()<2)error=abs(r.coverage);
 else {error=max(error,length(r.color-expected));error=max(error,abs(r.coverage-(scenario()==2?.1075/.2325:1.0)));error=max(error,abs(r.roughness-(scenario()==4?1.0:.6)));error=max(error,abs(r.ao-.7));error=max(error,abs(length(r.normal)-1.0));}
 if(scenario()==5)error=max(error,length(r.normal-normal));
 if(scenario()==7&&length(r.normal-normal)<.001)error=1;
 outputData[(scenario()*64+int(gl_LocalInvocationID.y)*8+int(gl_LocalInvocationID.x))]=vec4(error,r.coverage,r.roughness,r.ao);
}
'''
    comp=out/'terrain.comp';spv=out/'terrain.spv';comp.write_text(prefix+production+suffix,encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(spv),str(comp)],check=True)
    subprocess.run([str(sdk/'Bin/spirv-val.exe'),'--target-env','vulkan1.2',str(spv)],check=True)
    harness=(ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=8;')
    start=harness.index('    const char* names[]=');end=harness.index('    vkDestroyCommandPool',start)
    checks='''    for(int i=0;i<cases*64;++i){if(!std::isfinite(values[i*4])||values[i*4]>.0001f){std::cerr<<"terrain case "<<i/64<<" pixel "<<i%64<<" error "<<values[i*4]<<"\\n";return 1;}}
    std::cout<<"PASS: 512 secondary terrain samples: missing material, blank paint, partial/multiple layers, sRGB, roughness clamp, normal strength and slope; zero POM marching\\n";
'''
    cpp=out/'terrain.cpp';exe=out/'terrain.exe';cpp.write_text(harness[:start]+checks+harness[end:],encoding='utf-8')
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'terrain.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
        subprocess.run([str(exe),str(spv)],check=True)
    finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
