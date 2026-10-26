"""Execute actual RC dependency helpers with synthetic traced paths on Vulkan.

Run from an x64 MSVC developer shell with VULKAN_SDK set.
Generated files stay in out/probe-dependency-tests.
"""
from pathlib import Path
import os
import subprocess

repo=Path(__file__).resolve().parents[2]
out=repo/'out/probe-dependency-tests'
out.mkdir(parents=True,exist_ok=True)
sdk=Path(os.environ['VULKAN_SDK'])
def run(args):subprocess.run([str(x) for x in args],check=True)
base=(repo/'Assets/Shaders/RayTracing/GI/RayProbeGI.glsl').read_text(encoding='utf-8')
source=(repo/'Assets/Shaders/RayTracing/GI/RayRadianceCascades.glsl').read_text(encoding='utf-8')
record=base[base.index('bool rcRecordingDependencies='):base.index('#endif',base.index('bool rcRecordingDependencies='))]
trace=base[base.index('bool trace(vec3 origin,vec3 ray,float limit,out Hit hit){'):base.index('bool trace(vec3 origin,vec3 ray,out Hit hit){')]
helpers=source[source.index('uint rcOrdered('):source.index('int rcBounceOffset()')]
group=source[source.index('shared vec3 rcGroupLow'):source.index('#endif',source.index('shared vec3 rcGroupLow'))]
prefix='''#version 460
#define ENABLE_RC_NEE 1
#define RAY_LOOP
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint sparseWords[];};
struct Hit {float t;};
int scenario(){return int(gl_WorkGroupID.z);}
int rcMetaIndex(int probe,int level){return probe;}
int rcStateOffset(){return 128;}
int rcStatsOffset(){return 256;}
vec4 dataFloat(int index){
    int s=scenario();
    if(index==70)return vec4(s==10?0:s==11?12:s==12?99:s==18?-1:1,0,0,0);
    vec3 low=vec3(-.1,3,-.1),high=vec3(.1,4,.1);
    if(s==1||s==13||s==14){low.y=1.99;high.y=2.01;}
    if(s==2){low=vec3(4,4,4);high=vec3(5,5,5);}
    if(s==3){low.y=8;high.y=9;}
    if(s==4){low=vec3(4,-.1,-.1);high=vec3(5,.1,.1);}
    if(s==5){low.y=100;high.y=101;}
    if(s==6){low=vec3(-6.5,-5.1,-5.1);high=vec3(-5.5,-4.9,-4.9);}
    if(s==8){low=vec3(-4,-1,-1);high=vec3(-3,1,1);}
    if(s==9){low=vec3(30,2.5,0);high=vec3(30.5,3,1);}
    if(s==11||s==12){if((index-71)/2<11){low.x=1000;high.x=1001;}else{low.y=1;high.y=2;}}
    if(s==15||s==16){low.y=-101;high.y=-100;}
    if(s==17){low=vec3(40,40,40);high=vec3(41,41,41);}
    if(s==19){low=vec3(-.1,1,-.1);high=vec3(.1,2,.1);}
    return vec4((index-71)%2==0?low:high,0);
}
bool traceAccepted(vec3 origin,vec3 ray,float limit,out Hit hit){
    int s=scenario();hit.t=s==3||s==4?8:s==7?1:2;return s!=5&&s!=16;
}
'''
body='''
void main(){
    int s=scenario(),lane=int(gl_LocalInvocationIndex);Hit hit;
    if(s==9){
        if(lane==0)rcResetDependencies(s,0,vec3(0,2,0));barrier();
        rcStartRecording(vec3(lane-32,2,0));rcRecordSegment(rcTraceLow,vec3(lane-32,3,1));
        rcSaveGroupDependencies(s,0);barrier();if(lane!=0)return;
    }else{
        if(lane!=0)return;
        vec3 origin=s==6?vec3(-5):s==15?vec3(0,2,0):vec3(0);
        rcResetDependencies(s,0,origin);rcStartRecording(origin);
        if(s==2){rcResetDependencies(s+32,0,vec3(0));rcSaveDependencies(s+32,0,vec3(0),vec3(5));rcIncludeDependencies(s+32,0);}
        else if(s==8){rcRecordSegment(vec3(-8,0,0),vec3(2,0,0));}
        else if(s==17){
            rcResetDependencies(s+32,0,vec3(0));rcSaveDependencies(s+32,0,vec3(0),vec3(2));rcFreezeDependencies(s+32,0);
            rcSaveDependencies(s+32,0,vec3(0),vec3(100));rcIncludeIrradianceDependencies(s+32,0);
        }
        else if(s==3){trace(vec3(0,2,0),vec3(0,1,0),100,hit);}
        else if(s==4){trace(origin,vec3(1,0,0),100,hit);}
        else trace(origin,s==6?vec3(-1,0,0):s==15?vec3(0,-1,0):vec3(0,1,0),s==5||s==16?10000:100,hit);
        rcSaveDependencies(s,0,rcTraceLow,rcTraceHigh);
    }
    vec3 low=rcDependencyLow(s,0),high=rcDependencyHigh(s,0);
    bool ordered=rcUnordered(rcOrdered(-100.0))==-100.0&&rcUnordered(rcOrdered(100.0))==100.0&&rcOrdered(-100.0)<rcOrdered(-1.0)&&rcOrdered(-1.0)<rcOrdered(0.0);
    results[s*3]=vec4(low,float(rcDependenciesDirty(s,0)));
    results[s*3+1]=vec4(high,ordered?1:0);
}
'''
p=out/'dependencies.comp';p.write_text(prefix+record+trace+helpers+group+body,encoding='utf-8')
run([sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',out/'dependencies.spv',p])
run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',out/'dependencies.spv'])
cpp=(repo/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;', 'constexpr int cases=20;')
start=cpp.index('    const char* names[]=');end=cpp.index('    vkDestroyCommandPool',start)
cpp=cpp[:start]+'''
    const char* names[]={"clipped opaque hit", "old/new caster overlap", "transitive donor", "sun visibility path", "emitter visibility path", "open environment ray", "negative coordinates", "blocked interval prefix", "ordered atomic bounds", "64-lane envelope reduction", "no dirty regions", "last region", "bounded region count", "touching hit boundary", "hit removal", "fallen behind floor", "below sun ray", "immutable first-bounce donor", "negative region count", "new occluder"};
    std::array<int,cases> dirty{0,1,1,1,1,1,1,0,1,1,0,1,1,1,1,0,0,0,0,1};
    for(int test=0;test<cases;++test){auto* low=values+test*12;auto* high=low+4;
        require(low[3]==float(dirty[test]),names[test]);require(high[3]==1,"ordered-float encoding failed");
        for(int axis=0;axis<3;++axis)require(std::isfinite(low[axis])&&std::isfinite(high[axis])&&low[axis]<=high[axis],"invalid dependency envelope");
        if(test==0)require(high[1]==2,"trace dependency was not clipped at opaque hit");
        if(test==9)require(low[0]==-32&&high[0]==31&&low[1]==2&&high[1]==3,"parallel ray envelope lost a lane");
        std::cout<<names[test]<<": "<<(dirty[test]?"refresh":"reuse")<<"; PASS\\n";
    }
'''+cpp[end:]
(out/'dependencies.cpp').write_text(cpp,encoding='utf-8')
run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',out/'dependencies.cpp','/I'+str(sdk/'Include'),'/Fo'+str(out/'dependencies.obj'),'/Fe'+str(out/'dependencies.exe'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'])
run([out/'dependencies.exe',out/'dependencies.spv'])

# Exercise the actual prepare/work-list code on retained cache entries. Two
# cached probes overlap the edit, one is new, and the other 17 must stay valid.
prepare=source.split('#elif defined(PASS_PROBECASCADEPREPARE)\n',1)[1].split('#elif defined(PASS_PROBECASCADETRACE)',1)[0]
prepare_prefix=prefix.replace('return int(gl_WorkGroupID.z);','return 0;')
prepare_prefix=prepare_prefix.replace('    vec3 low=vec3(-.1,3,-.1),high=vec3(.1,4,.1);','    vec3 low=vec3(-.1,sparseWords[100]!=0u?1000:3,-.1),high=vec3(.1,sparseWords[100]!=0u?1001:4,.1);')
prepare_prefix=prepare_prefix.replace('return s!=5&&s!=16;', 'return false;')
prepare_helpers='''
ivec4 dimensions=ivec4(8,8,0,0);const int surfaces=0;
int rcLevels(){return 1;}
int rcCount(int level){return 20;}
// Physical allocation is covered by TestRadianceCascadeStorage.py.
bool rcAllocate(int probe,int level){return true;}
bool rcComplete(int probe,int level){return sparseWords[128+probe]!=0u;}
int rcKeyLayer(){return 0;}
int rcMetaLayer(){return 1;}
ivec3 rcAddress(int layer,int index){return ivec3(index,layer,0);}
ivec3 rcKeyCell(uint key){return ivec3(0);}
float rcFineStep(int lod){return 1;}
vec3 rcLow(){return vec3(0);}
int rcFind(ivec3 cell,int lod,int level){return -1;}
bool rcVisible(vec3 origin,vec3 target){return true;}
int rcWorkOffset(int level){return 336;}
struct RaySurface {bool front,doubleSided;};
RaySurface loadSurface(Hit hit,vec3 origin,vec3 direction,float scale){return RaySurface(true,false);}
void prepareStore(int image,ivec3 address,vec4 value){results[address.x*2+address.y]=value;}
#define imageStore prepareStore
'''
p=out/'prepare.comp'
p.write_text(prepare_prefix+record+trace+helpers+prepare_helpers+'\nvoid main(){ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);int index=pixel.y*8+pixel.x;\n'+prepare+'\n}\n',encoding='utf-8')
run([sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2','-o',out/'prepare.spv',p])
run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',out/'prepare.spv'])
cpp=(repo/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
cpp=cpp.replace('#include <cmath>','#include <cmath>\n#include <bit>')
old='constexpr int cases=15;auto output=allocate(cases*3*64*4*sizeof(float));auto stats=allocate(cases*80*sizeof(uint32_t));'
new='''constexpr int cases=20;auto output=allocate(cases*3*64*4*sizeof(float));auto stats=allocate(cases*80*sizeof(uint32_t));
    auto* input=static_cast<uint32_t*>(stats.mapped);
    auto ordered=[](float value){auto bits=std::bit_cast<uint32_t>(value);return bits&0x80000000u?~bits:bits^0x80000000u;};
    for(int i=0;i<20;++i){input[i]=0;input[128+i]=i==19?0:1;
        for(int axis=0;axis<3;++axis){input[464+i*6+axis]=ordered(axis==0&&i!=4&&i!=11?30.f:0.f);input[464+i*6+axis+3]=ordered(axis==0&&i!=4&&i!=11?35.f:5.f);}}
'''
assert old in cpp;cpp=cpp.replace(old,new).replace('vkCmdDispatch(command,1,1,cases);','vkCmdDispatch(command,1,1,1);')
a=cpp.index('    const char* names[]=');b=cpp.index('    vkDestroyCommandPool',a)
cpp=cpp[:a]+'''
    require(counts[272]==3,"prepare dispatched unaffected cached probes");
    std::array<bool,20> queued{};for(int i=0;i<3;++i){require(counts[336+i]<20,"invalid queued probe");queued[counts[336+i]]=true;}
    for(int i=0;i<20;++i){bool dirty=i==4||i==11||i==19;require(queued[i]==dirty,"missing, duplicated, or unrelated probe update");require(counts[128+i]==uint32_t(!dirty),"unaffected cache state was cleared");}
    std::cout<<"Sparse prepare: 2 affected + 1 new probe; 17 cached probes retained; PASS\\n";
    input[100]=1;input[272]=0;for(int i=0;i<20;++i)input[128+i]=1;
    check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));check(vkQueueWaitIdle(queue));
    require(counts[272]==0,"distant falling object still queued GI tracing");
    for(int i=0;i<20;++i)require(counts[128+i]==1,"distant motion invalidated a retained probe");
    std::cout<<"Distant motion: 0 probe updates; all cached probes retained; PASS\\n";
'''+cpp[b:]
(out/'prepare.cpp').write_text(cpp,encoding='utf-8')
run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',out/'prepare.cpp','/I'+str(sdk/'Include'),'/Fo'+str(out/'prepare.obj'),'/Fe'+str(out/'prepare.exe'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'])
run([out/'prepare.exe',out/'prepare.spv'])
