"""Run production POM ray-occlusion acceptance on headless Vulkan."""
from pathlib import Path
import os,subprocess,argparse
ROOT=Path(__file__).resolve().parents[2]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve();out.mkdir(parents=True,exist_ok=False);sdk=Path(os.environ['VULKAN_SDK'])
 source=(ROOT/'Assets/Shaders/RayTracing/GI/RayProbeGI.glsl').read_text(encoding='utf-8')
 helper=source[source.index('bool pomTerrainBackFace('):source.index('bool trace(vec3 origin,vec3 ray,float limit,out Hit hit)')]
 prefix='''#version 460
#define RAY_LOOP
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Output {vec4 outputData[];};
layout(std430,binding=1) buffer Stats {uint counters[];};
struct Hit {float t;int instanceIndex,triangleIndex;vec2 bary;};
int scenario(){return int(gl_GlobalInvocationID.z);}
int materialIndex(Hit hit){return hit.triangleIndex==1?200:0;}
vec4 dataFloat(int index){
 if(index==76)return vec4(0,scenario()==3?-1:100,0,0);
 if(index==276)return vec4(0,-1,0,0);
 if(index==101)return vec4(129,scenario()==4?0:1,0,0);
 if(index==8)return vec4(1,.5,0,scenario()==5?1:0);
 return vec4(1,.5,0,0);
}
vec4 triangleAt(int p){int v=p%16;return v==0?vec4(0):v==1?vec4(1,0,0,0):vec4(0,0,-1,0);}
vec4 instanceAt(int i){return i==5?vec4(scenario()==6?-1:1,0,0,0):i==6?vec4(0,1,0,0):i==7?vec4(0,0,1,0):vec4(0,0,0,1);}
vec4 mapSample(Hit hit,int channel,float footprint,vec3 ray){return vec4(1);}
float vertexAlpha(Hit hit){return 1;}
bool rawTrace(vec3 origin,vec3 ray,float limit,out Hit hit){
 float traveled=abs(origin.y);float absoluteT=traveled<.4999?.5:1.5;
 if(absoluteT==1.5&&scenario()!=1)return false;
 hit.t=absoluteT-traveled;hit.triangleIndex=absoluteT<1?0:1;hit.instanceIndex=0;
 return hit.t<limit;
}
'''
 suffix='''
void main(){int test=scenario();vec3 direction=vec3(0,test==0?-1:1,0);Hit hit;
 bool found=traceAccepted(vec3(0),direction,2,hit);
 bool expected=test!=2&&test!=7;
 float error=found==expected?0:1;
 if(found){float distance=test==1?1.5:.5;error=max(error,abs(hit.t-distance));if(test==1&&hit.triangleIndex!=1)error=1;}
 Hit terrain;terrain.instanceIndex=0;terrain.triangleIndex=0;
 bool rejected=pomTerrainBackFace(terrain,direction);
 if(rejected!=(test==1||test==2||test==7))error=1;
 outputData[test*64+int(gl_LocalInvocationIndex)]=vec4(error,found?1:0,rejected?1:0,0);
}
'''
 comp=out/'occlusion.comp';spv=out/'occlusion.spv';comp.write_text(prefix+helper+suffix,encoding='utf-8')
 for cmd in [[sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',spv,comp],[sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',spv]]:subprocess.run([str(x) for x in cmd],check=True)
 harness=(ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=8;');start=harness.index('    const char* names[]=');end=harness.index('    vkDestroyCommandPool',start)
 checks='''    for(int i=0;i<cases*64;++i)require(std::isfinite(values[i*4])&&values[i*4]<.0001f,"POM GI back-face acceptance regression");
    std::cout<<"PASS: 512 production ray acceptance samples: front/back, real blocker retained, hit distance, non-terrain, POM off, double-sided, mirrored transform\\n";
'''
 cpp=out/'occlusion.cpp';exe=out/'occlusion.exe';cpp.write_text(harness[:start]+checks+harness[end:],encoding='utf-8')
 try:
  subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'occlusion.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True);subprocess.run([str(exe),str(spv)],check=True)
 finally:exe.unlink(missing_ok=True)
if __name__=='__main__':main()
