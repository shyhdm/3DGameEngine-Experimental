from pathlib import Path
import os,subprocess,tempfile
r=Path(__file__).resolve().parents[2];sdk=Path(os.environ['VULKAN_SDK'])
s=(r/'Assets/Shaders/RayTracing/Tracing/RayReflections.glsl').read_text(encoding='utf-8')
body='bool primaryPomShadow=false;\n'+s[s.index('vec3 primaryShadowPosition('):s.index('bool pomTerrainBackFace(')]
prefix='''#version 460
#define HARDWARE_RAY_QUERY 1
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Output {vec4 outputData[];};
layout(std430,binding=1) buffer Stats {uint counters[];};
const int surfaces=0;vec4 eye=vec4(0);ivec4 dimensions;
int scenario(){return int(gl_GlobalInvocationID.z);}
ivec3 imageSize(int x){return ivec3(8,8,20);}
vec4 imageLoad(int x,ivec3 p){
 float encoded=scenario()==0?0.0:scenario()==1?1.0:scenario()==2?-1.0:scenario()==3?1.75:scenario()==4?-1.75:scenario()==5?3.0:scenario()==6?-3.0:1.0001;
 return vec4(0,0,0,p.z==(scenario()==5?15:19)?encoded:100.0);
}
vec3 SafeNormalize(vec3 v){return normalize(v);}
vec3 PrimaryDirectVisibilityPoint(vec3 p){return p;}
'''
suffix='''void main(){int s=scenario();dimensions=ivec4(8,8,s==5?1:0,0);vec3 base=vec3(0,0,5);vec3 value=primaryShadowPosition(ivec2(0),base);
 float expected=s<3?0.0:s<5?.75:s<7?2.0:.0001;
 float error=length(value-(base+vec3(0,0,expected)));if(!primaryPomShadow)error=1;
 outputData[s*64+int(gl_LocalInvocationIndex)]=vec4(error,0,0,0);
}'''
with tempfile.TemporaryDirectory(prefix='pom-primary-shadow-') as d:
 out=Path(d);comp=out/'test.comp';spv=out/'test.spv';comp.write_text(prefix+body+suffix,encoding='utf-8')
 for cmd in [[sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',spv,comp],[sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',spv]]:subprocess.run([str(x) for x in cmd],check=True)
 h=(r/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=8;')
 a=h.index('    const char* names[]=');b=h.index('    vkDestroyCommandPool',a)
 h=h[:a]+'''    for(int i=0;i<cases*64;++i)require(std::isfinite(values[i*4])&&values[i*4]<.00001f,"primary POM shadow origin mismatch");
    std::cout<<"PASS: 512 primary shadow origin GPU cases: zero/positive PDO, motion invalid, transmission layer offset.\\n";
'''+h[b:]
 cpp=out/'test.cpp';exe=out/'test.exe';cpp.write_text(h,encoding='utf-8')
 subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'test.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
 subprocess.run([str(exe),str(spv)],check=True)
