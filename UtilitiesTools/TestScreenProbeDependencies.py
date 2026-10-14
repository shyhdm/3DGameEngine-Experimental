"""Validate screen-probe dependency rejection and normal refresh scheduling.
Run from an x64 MSVC developer shell with VULKAN_SDK set.
"""
from pathlib import Path
import os
import subprocess

repo=Path(__file__).resolve().parent.parent
out=repo/'out/screen-probe-tests'
out.mkdir(parents=True,exist_ok=True)
sdk=Path(os.environ['VULKAN_SDK'])
def run(args):subprocess.run([str(x) for x in args],check=True)
s=(repo/'Assets/Shaders/RayTracing/GI/RayProbeGI.glsl').read_text(encoding='utf-8')
sampling=(repo/'Assets/Shaders/RayTracing/GI/RayLightSampling.glsl').read_text(encoding='utf-8')
full='#version 460\n#define ENABLE_NEE_GI 1\n'+s+'\n'+sampling
(out/'probe.comp').write_text(full,encoding='utf-8')
passes=['ProbeIndirect','ProbeIndirectBasic','ProbeIndirectClassic','ProbeResolve','ProbeResolveBasic','ProbeResolveClassic','ProbeClassify','ProbeArgs','ProbeFallback','ProbeFallbackBasic','ProbeFallbackClassic']
for name in passes:
    define=name.upper().replace('PROBEINDIRECT','INDIRECT')
    shader=out/(name+'.spv')
    run([sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-S','comp','-DHARDWARE_RAY_QUERY=1','-DPASS_'+define+'=1','-o',shader,out/'probe.comp'])
    run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',shader])
world=(repo/'Assets/Shaders/RayTracing/GI/RayWorldCache.glsl').read_text(encoding='utf-8')
(out/'world.comp').write_text('#version 460\n'+world,encoding='utf-8')
run([sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-S','comp','-DHARDWARE_RAY_QUERY=1','-DPASS_WORLDUPDATE=1','-o',out/'world.spv',out/'world.comp'])
run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',out/'world.spv'])

record=s[s.index('bool rcRecordingDependencies='):s.index('#endif',s.index('bool rcRecordingDependencies='))]
helpers=s[s.index('bool probeEnvelopeDirty('):s.index('vec4 probeGeometric(')]
dirty=s[s.index('bool probeDirty('):s.index('uint worldHash(',s.index('bool probeDirty('))]
lookup=s[s.index('bool worldProbe('):s.index('vec3 cachedDiffuseTail(',s.index('bool worldProbe('))]
reproject=s[s.index('bool reprojectProbe('):s.index('bool resolveProbe(')]
interval=s[s.index('int probeUpdateInterval('):s.index('vec4 updateProbeStatistics(')]
early=s[s.index('    reflected=vec4(0);lighting=vec4(0);'):s.index('#elif defined(PASS_PROBERESOLVE) && !defined(QUEUE_FALLBACK)')]
prefix='''#version 460
#define HARDWARE_RAY_QUERY 1
#define ENABLE_NEE_GI 1
#define PASS_INDIRECT 1
#define RAY_LOOP
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
struct WorldEntry {vec4 position,normal,radiance;uvec4 metadata;vec4 dependencyLow,dependencyHigh;};
layout(std430,binding=1) buffer Cache {WorldEntry worldEntries[];};
const int probeSpacing=4;mat4 previousVP=mat4(1);
int fresh=0;
int scenario(){return int(gl_WorkGroupID.z);}
bool worldOnly(){int s=scenario();return s==3||s==4||s==7||s==18||s==19;}
int frameNumber(){return scenario()==12?0:worldOnly()?13:12;}
int surfaceBank(){return 0;}
bool canReuse(){return !worldOnly();}
bool probeMode(){return true;}
bool isProbe(ivec2 p,ivec2 size){return true;}
ivec2 probeAnchor(ivec2 cell,ivec2 size){return min(cell*4+2,size-1);}
uint worldHash(vec3 p,vec3 n){return uint(scenario());}
vec4 dataFloat(int index){
    int s=scenario();
    if(index==69)return vec4(1,s==10?0:1,15,1);
    if(index==95)return vec4(worldOnly()?1:0,s==7?2:1,0,0);
    if(index==70)return vec4(s==0||s==8||s==12||s==16||s==17||s==19?0:s==9?12:1,s==1||s==18?1:0,0,0);
    vec3 low=vec3(-.1,100,-.1),high=vec3(.1,101,.1);
    if(s==2||s==4){low.y=1;high.y=2;}
    if(s==5){low.y=-101;high.y=-100;}
    if(s==9){if((index-71)/2<11){low.x=1000;high.x=1001;}else{low.y=1;high.y=2;}}
    if(s==13){low=vec3(-.1);high=vec3(.1);}
    if(s==15){low=vec3(7);high=vec3(8);}
    return vec4((index-71)%2==0?low:high,0);
}
vec4 inputAt(ivec2 p,int layer){
    if(layer==0)return vec4(scenario()==15||scenario()==16?vec3(.3):vec3(0),1);
    if(layer==1)return vec4(0,1,0,.5);
    if(layer==2)return vec4(0,1,0,17);
    return vec4(0);
}
vec4 probeAt(ivec2 p,int bank,int component){
    int s=scenario();
    if(component==0)return vec4(1,2,3,s==17?0:40);
    if(component==3)return vec4(1,0,frameNumber()-1,32);
    if(component==4)return vec4(s==15||s==16?p.x>2?vec3(5):vec3(0):vec3(0),s==6?0:1);
    if(component==5)return vec4(s==15||s==16?p.x>2?vec3(10):vec3(2):vec3(2),s==14?0:1);
    return vec4(1);
}
float probeCompatibility(ivec2 p,ivec2 q,bool old,ivec2 size){return scenario()==11?0:1;}
'''
body='''
void evaluate(ivec2 pixel,ivec2 size,out vec4 reflected,out vec4 lighting,out vec4 transmitted,out vec4 reservoir,out vec4 reservoirWeight){
'''+early+'''
#endif
    ++fresh;
}
void main(){
    int s=scenario();uint slot=uint(s);
    worldEntries[slot].position=vec4(0,0,0,s==18||s==19?7:12);
    worldEntries[slot].normal=vec4(0,1,0,1);
    worldEntries[slot].radiance=vec4(1,2,3,8);
    worldEntries[slot].metadata=uvec4(0,1,0,0);
    worldEntries[slot].dependencyLow=vec4(0,0,0,1);worldEntries[slot].dependencyHigh=vec4(2,2,2,1);
    rcRecordingDependencies=true;rcTraceLow=inputAt(ivec2(2),0).xyz;rcTraceHigh=rcTraceLow;
    vec4 reflected,lighting,transmitted,reservoir,weights;
    evaluate(ivec2(2),s==15||s==16?ivec2(8):ivec2(4),reflected,lighting,transmitted,reservoir,weights);
    results[s]=vec4(fresh,lighting.a,rcTraceLow.y,rcTraceHigh.y);
}
'''
p=out/'reuse.comp';p.write_text(prefix+record+helpers+dirty+lookup+reproject+interval+body,encoding='utf-8')
run([sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',out/'reuse.spv',p])
run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',out/'reuse.spv'])
cpp=(repo/'UtilitiesTools/RadianceCascadeLodTest.cpp').read_text(encoding='utf-8').replace('constexpr int cases=15;', 'constexpr int cases=20;')
a=cpp.index('    const char* names[]=');b=cpp.index('    vkDestroyCommandPool',a)
cpp=cpp[:a]+'''
    const char* names[]={"static screen probe", "distant motion without global 4-frame override", "affected donor", "unaffected world cache", "affected world cache", "below dependency region", "missing lower envelope", "world epoch change", "copied donor bounds", "last dirty region", "global invalidation", "disoccluded donor", "normal background refresh", "receiver moved", "missing upper envelope", "affected interpolated donor", "interpolated dependency union", "empty donor", "world cache survives distant motion beyond four frames", "valid world cache"};
    std::array<int,cases> expected{0,0,1,0,1,0,1,1,0,1,1,1,1,1,1,1,0,1,0,0};
    for(int test=0;test<cases;++test){const auto* value=values+test*4;require(value[0]==float(expected[test]),names[test]);
        if(!expected[test])require(value[1]>0,"cached radiance was lost");
        if(test==8)require(value[2]==0&&value[3]==2,"skipped probe lost its dependency envelope");
        if(test==16)require(value[2]==0&&value[3]==10,"interpolated donor dependencies were not merged");
        std::cout<<names[test]<<": "<<(expected[test]?"trace":"reuse")<<"; PASS\\n";
    }
'''+cpp[b:]
(out/'reuse.cpp').write_text(cpp,encoding='utf-8')
run(['cl','/nologo','/std:c++20','/EHsc','/O2',out/'reuse.cpp','/I'+str(sdk/'Include'),'/Fo'+str(out/'reuse.obj'),'/Fe'+str(out/'reuse.exe'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'])
run([out/'reuse.exe',out/'reuse.spv'])
