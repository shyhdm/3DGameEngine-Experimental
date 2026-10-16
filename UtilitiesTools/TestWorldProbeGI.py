"""GPU regression for the production DDGI interpolation and visibility helpers.

Run from an x64 MSVC developer shell with VULKAN_SDK set. All generated
shaders, objects and executables are isolated in a temporary directory.
"""
from pathlib import Path
import os
import subprocess
import tempfile

repo=Path(__file__).resolve().parent.parent
sdk=Path(os.environ['VULKAN_SDK'])
source=(repo/'Assets/Shaders/RayTracing/GI/RayDDGI.glsl').read_text(encoding='utf-8')
helpers=source[:source.index('#if defined(PASS_DDGIUPDATE)')]
helpers=helpers.replace('set=0,binding=5','binding=1')
helpers=helpers.replace('layout(push_constant) uniform DDGIDispatch {int ddgiBounceLayer;};','')
# Independent workgroups exercise cases concurrently without sharing storage.
helpers=helpers.replace('return ((bank*ddgiLayers()', 'return int(gl_WorkGroupID.z)*8*74*2*2+((bank*ddgiLayers()')
prefix='''#version 460
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
const float M_PI=3.141592653589793;
const ivec4 ddgiCounts=ivec4(2,2,2,8),timing=ivec4(0);
const vec4 ddgiOptions=vec4(2,.9,1,0),ddgiOrigin=vec4(0),material=vec4(0,2,0,0);
'''
main='''
void main(){
    int test=int(gl_WorkGroupID.z),lane=int(gl_LocalInvocationIndex);
    for(int bank=0;bank<2;++bank)for(int layer=0;layer<2;++layer)for(int probe=0;probe<8;++probe){
        int address=ddgiAddress(probe,layer,bank);
        if(lane<9)ddgiData[address+lane]=vec4(lane==0?(bank==1?vec3(3,2,1):layer==1?vec3(4,5,6):vec3(1,2,3))/.282094792:vec3(0),0);
        ddgiData[address+9+lane]=test==1?vec4(.1,.01,0,0):vec4(100,10000,0,0);
        if(lane==0)ddgiData[address+73]=vec4(test==2?0:1,1,0,0);
    }
    memoryBarrierBuffer();barrier();
    if(lane!=0)return;
    float support;vec3 position=test==3?vec3(10):vec3(1);
    vec3 normal=test==6?vec3(1,0,0):vec3(0,1,0);
    vec3 value=ddgiIrradiance(position,normal,test==5?1:0,test==4?1:0,support);
    results[test]=vec4(value,support);
}
'''
cpp=(repo/'UtilitiesTools/RadianceCascadeLodTest.cpp').read_text(encoding='utf-8')
cpp=cpp.replace('constexpr int cases=15;', 'constexpr int cases=7;')
cpp=cpp.replace('auto stats=allocate(cases*80*sizeof(uint32_t));','auto stats=allocate(cases*8*74*2*2*4*sizeof(float));')
start=cpp.index('    const char* names[]');end=cpp.index('    vkDestroyCommandPool',start)
cpp=cpp[:start]+'''    for(int test=0;test<cases;++test){
        const float* value=values+test*4;
        if(test>=1&&test<=3){require(value[3]<=.0001f,"occluded/invalid/outside probes must request fallback");}
        else{const float expected[3]={test==4?3.f:test==5?4.f:1.f,test==5?5.f:2.f,test==4?1.f:test==5?6.f:3.f};
            require(value[3]>.0001f,"valid volume lost coverage");
            for(int c=0;c<3;++c)require(std::isfinite(value[c])&&std::abs(value[c]-expected[c])<.001f,"irradiance interpolation crossed banks/layers or changed constant lighting");}
        std::cout<<"DDGI case "<<test<<": PASS\\n";
    }
'''+cpp[end:]
with tempfile.TemporaryDirectory(prefix='engine-ddgi-') as directory:
    out=Path(directory);shader=out/'ddgi.comp';binary=out/'ddgi.spv';harness=out/'ddgi.cpp';exe=out/'ddgi.exe'
    shader.write_text(prefix+helpers+main,encoding='utf-8');harness.write_text(cpp,encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-S','comp','-o',str(binary),str(shader)],check=True)
    subprocess.run(['cl','/nologo','/EHsc','/std:c++20','/I'+str(sdk/'Include'),str(harness),'/Fe:'+str(exe),'/Fo:'+str(out/'ddgi.obj'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True,cwd=out)
    subprocess.run([str(exe),str(binary)],check=True,cwd=out)
