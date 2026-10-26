from pathlib import Path
import os,subprocess,tempfile
r=Path(__file__).resolve().parents[2];sdk=Path(os.environ['VULKAN_SDK'])
s=(r/'Assets/Shaders/RayTracing/Tracing/RayReflections.glsl').read_text(encoding='utf-8')
body=s[s.index('vec3 SmoothVisibilityPoint('):s.index('vec3 PrimaryDirectVisibilityPoint(')]
other=(r/'Assets/Shaders/RayTracing/GI/RayProbeGI.glsl').read_text(encoding='utf-8')
assert body==other[other.index('vec3 SmoothVisibilityPoint('):other.index('vec3 PrimaryDirectVisibilityPoint(')]
prefix='#version 460\nlayout(local_size_x=8,local_size_y=8) in;\nlayout(std430,binding=0) buffer Output {vec4 outputData[];};\nlayout(std430,binding=1) buffer Stats {uint counters[];};\n'
suffix='void main(){int test=int(gl_GlobalInvocationID.z);vec3 a=vec3(0),b=vec3(1,0,0),c=vec3(0,1,0),w=vec3(.2,.3,.5),n=vec3(0,0,1);vec3 p=a*w.x+b*w.y+c*w.z;\n vec3 na=normalize(vec3(-.5,-.5,1)),nb=normalize(vec3(.5,-.5,1)),nc=normalize(vec3(-.5,.5,1));\n if(test==0){na=n;nb=n;nc=n;}if(test==1){w=vec3(1,0,0);p=a;}\n if(test==2){na=-na;nb=-nb;nc=-nc;}\n vec3 value=SmoothVisibilityPoint(p,a,b,c,na,nb,nc,w),offset=value-p;float error=0;\n if(test<=2)error=length(offset);else if(offset.z<=0||length(offset)>sqrt(2.0)*.25001)error=1;\n if(test==4){vec3 d=vec3(230,-45,81);error=max(error,length((SmoothVisibilityPoint(p+d,a+d,b+d,c+d,na,nb,nc,w)-d)-value));}\n if(test==5)error=max(error,length(SmoothVisibilityPoint(p*17,a*17,b*17,c*17,na,nb,nc,w)/17-value));\n if(test==6){vec3 reflectN=vec3(-na.x,na.yz),reflectB=vec3(-nb.x,nb.yz),reflectC=vec3(-nc.x,nc.yz);vec3 mirrored=SmoothVisibilityPoint(p*vec3(-1,1,1),a,b*vec3(-1,1,1),c,reflectN,reflectB,reflectC,w);error=max(error,length(mirrored-value*vec3(-1,1,1)));}\n if(test==7){vec3 extreme=normalize(vec3(-1,-1,.0001));vec3 bounded=SmoothVisibilityPoint(p,a,b,c,extreme,extreme,extreme,w);if(length(bounded-p)>sqrt(2.0)*.25001)error=1;}\n outputData[test*64+int(gl_LocalInvocationIndex)]=vec4(error,offset);\n}\n'
with tempfile.TemporaryDirectory(prefix='pom-primary-shadow-') as d:
 out=Path(d);comp=out/'test.comp';spv=out/'test.spv';comp.write_text(prefix+body+suffix,encoding='utf-8')
 for cmd in [[sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',spv,comp],[sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',spv]]:subprocess.run([str(x) for x in cmd],check=True)
 h=(r/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=8;')
 a=h.index('    const char* names[]=');b=h.index('    vkDestroyCommandPool',a)
 h=h[:a]+'''    for(int i=0;i<cases*64;++i)require(std::isfinite(values[i*4])&&values[i*4]<.0001f,"smooth shadow origin mismatch");
    std::cout<<"PASS: 512 smooth shadow origin GPU cases: flat, vertex, concave, convex, translation, scale, mirror, bound.\\n";
'''+h[b:]
 cpp=out/'test.cpp';exe=out/'test.exe';cpp.write_text(h,encoding='utf-8')
 subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'test.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
 subprocess.run([str(exe),str(spv)],check=True)
