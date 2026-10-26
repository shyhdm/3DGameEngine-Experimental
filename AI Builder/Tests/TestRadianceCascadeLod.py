"""Compile RC shaders and run focused Vulkan GPU scheduling regressions.

Run from an x64 MSVC developer shell with VULKAN_SDK set:
    python "AI Builder/Tests/TestRadianceCascadeLod.py"

Uses the actual reconstruction and compact-dispatch code extracted from the
engine shader. Ray tracing is stubbed: these tests verify scheduling, guide
boundaries, fallback sharing and indirect addressing, not scene lighting/FPS.
Generated sources and executables stay in out/lod-tests.
"""
from pathlib import Path
import os
import shutil
import subprocess

repo=Path(__file__).resolve().parents[2]
sdk=Path(os.environ['VULKAN_SDK'])
validator=str(sdk/'Bin/glslangValidator.exe')
spirv_validator=str(sdk/'Bin/spirv-val.exe')
if not shutil.which('cl'):
    raise SystemExit('Run from an x64 MSVC developer shell (cl is required).')
out=repo/'out/lod-tests'
out.mkdir(parents=True,exist_ok=True)

source='#version 460\n#define ENABLE_NEE_GI 1\n#define ENABLE_RC_NEE 1\n#define main referenceMain\n'
source+=(repo/'Assets/Shaders/RayTracing/GI/RayProbeGI.glsl').read_text(encoding='utf-8')
source+='\n#undef main\n'+(repo/'Assets/Shaders/RayTracing/GI/RayLightSampling.glsl').read_text(encoding='utf-8')
source+='\n'+(repo/'Assets/Shaders/RayTracing/GI/RayRadianceCascades.glsl').read_text(encoding='utf-8')
(out/'cascade.comp').write_text(source,encoding='utf-8')
passes=['ProbeCascadeTrace','ProbeCascadeMergeFar','ProbeCascadeMergeNear','ProbeCascadeIntegrate','ProbeCascadeResolve','ProbeCascadeBounceTrace','ProbeCascadeBounceIntegrate','ProbeCascadeBounceResolve','ProbeCascadePrepare','ProbeCascRequest','ProbeCascadeTraceBasic','ProbeCascadeMergeFarBasic','ProbeCascadeIntegrateBasic','ProbeCascadeResolveBasic','ProbeCascadeBounceTraceBasic','ProbeCascadePrepareBasic','ProbeCascadeArgs']
for name in passes:
    define=name.removesuffix('Basic').upper()
    args=[validator,'-V','--target-env','vulkan1.2','-S','comp','-DHARDWARE_RAY_QUERY=1','-DPASS_'+define+'=1']
    if name.endswith('Basic'):args+=['-DBASIC_PBR=1']
    args+=['-o',str(out/(name+'.spv')),str(out/'cascade.comp')]
    result=subprocess.run(args,capture_output=True,text=True)
    if result.returncode:
        print(name,result.stdout,result.stderr);raise SystemExit(result.returncode)
    result=subprocess.run([spirv_validator,'--target-env','vulkan1.2',str(out/(name+'.spv'))],capture_output=True,text=True)
    if result.returncode:
        print(name,result.stdout,result.stderr);raise SystemExit(result.returncode)
    print(name+': compiled and SPIR-V validated',flush=True)

s=(repo/'Assets/Shaders/RayTracing/GI/RayRadianceCascades.glsl').read_text(encoding='utf-8')
helpers=s[s.index('shared uint rcVisibleCount'):s.index('#endif',s.index('shared uint rcVisibleCount'))]
body=s[s.index('    bool validPixel='):s.rindex('#endif')]
prefix='''#version 460
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint sparseWords[];};
ivec4 dimensions;
vec4 eye=vec4(0),material=vec4(0,1,0,1);
const int surfaces=0;
int scenario(){return int(gl_WorkGroupID.z);}
int rcStatsOffset(){return scenario()*80;}
int layerIndex(int layer){return layer;}
vec4 dataFloat(int index){return index==93?vec4(0,0,0,scenario()==0?0:100):vec4(40,40,40,scenario()==10?256:scenario()==11?16:64);}
vec3 rcExtent(){return vec3(40);}
vec3 SafeNormalize(vec3 v){return normalize(v);}
vec4 inputAt(ivec2 p,int layer){
    bool valid=!(scenario()==8&&all(equal(p,ivec2(1))))&&scenario()!=12;
    float depth=scenario()==1?25:scenario()==9?5:scenario()==10?12:50;
    if(scenario()==5&&p.x==3)depth+=1.0;
    vec3 n=scenario()==6&&p.x==3?vec3(1,0,0):vec3(0,0,1);
    if(layer==0)return vec4(vec2(p)*.01,depth,valid?1:0);
    if(layer==1)return vec4((scenario()==13||scenario()==14)&&(p.x%2==0)?vec3(1,0,0):n,.5);
    if(layer==2)return vec4(n,scenario()==4&&p.x==3?17:1);
    return vec4(0,0,0,float(p.x+p.y*8));
}
vec3 rcIrradiance(vec3 position,vec3 normal,bool first,out float support){support=scenario()==3||scenario()==14?0:1;return position;}
vec3 rcFallback(ivec2 p,int bounces,out float hitDistance){hitDistance=1.0;return inputAt(p,0).xyz;}
void rcTestStore(int ignored,ivec3 address,vec4 value){int layer=address.z==4?0:address.z==6?1:2;results[(scenario()*3+layer)*64+address.y*8+address.x]=value;}
#define imageStore rcTestStore
'''
text=prefix+helpers+'\nvoid main(){dimensions=ivec4(scenario()==7?7:8,scenario()==7?5:8,0,0);ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);\n'+body+'\n}\n'
(out/'resolve_test.comp').write_text(text,encoding='utf-8')
subprocess.run([validator,'-V','--target-env','vulkan1.2','-o',str(out/'resolve_test.spv'),str(out/'resolve_test.comp')],check=True)

args=s.split('#if defined(PASS_PROBECASCADEARGS)\n',1)[1].split('#elif defined(PASS_PROBECASCREQUEST)',1)[0]
trace=s.split('#elif defined(PASS_PROBECASCADETRACE) || defined(PASS_PROBECASCADEBOUNCETRACE)\n',1)[1].split('#elif defined(PASS_PROBECASCADEMERGEFAR)',1)[0]
integrate=s.split('#elif defined(PASS_PROBECASCADEINTEGRATE) || defined(PASS_PROBECASCADEBOUNCEINTEGRATE)\n',1)[1].split('    int lane=',1)[0]
common='''#version 460
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint sparseWords[];};
layout(push_constant) uniform CascadeDispatch {int dispatchLevel;};
int rcLevels(){return 7;}
int rcStatsOffset(){return 0;}
int rcWorkCount(int level){return int(sparseWords[16+level]);}
int rcSide(int level){return 8<<level;}
int rcWorkProbe(int item,int level){return item*2+1;}
int rcPhysical(int probe,int level){return rcWorkCount(level)>0?(probe^1):probe;}
vec4 rcMeta(int probe,int level){return vec4(probe,level,0,256);}
bool rcComplete(int probe,int level){return false;}
uint rcSeed(int probe,int direction,int level){return 0u;}
int rcProbeLod(vec4 meta){return 8;}
float rcBegin(int level,int lod){return 0;}
float rcEnd(int level,int lod){return 100;}
vec3 rcDirection(int direction,int level){return vec3(direction,level,0);}
vec4 rcInterval(vec3 origin,vec3 direction,float a,float b){return vec4(direction.x+1,origin.x+1,origin.y+1,1);}
int rcOffset(int level){return level;}
int rcTraceOffset(int level){return level;}
void rcStartRecording(vec3 origin){}
void rcSaveGroupDependencies(int probe,int level){}
ivec3 rcAddress(int layer,int index){return ivec3(index,layer,0);}
void rcStore(int layer,int index,vec4 value){results[sparseWords[72+layer]+index]=value;}
uint randomState;
'''
for name,body in [('args',args),('trace',trace),('integrate',integrate+'\natomicAdd(sparseWords[256+int(sparseWords[80+level])+probe],1u);')]:
    path=out/('dispatch_'+name+'.comp')
    path.write_text(common+'\nvoid main(){int index=0;\n'+body+'\n}\n',encoding='utf-8')
    subprocess.run([validator,'-V','--target-env','vulkan1.2','-o',str(path.with_suffix('.spv')),str(path)],check=True)

cpp=(repo/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
cpp=cpp.replace('require(argc==2,"shader path required");','require(argc==4,"three shader paths required");')
cpp=cpp.replace('info.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;', 'info.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;')
cpp=cpp.replace('constexpr int cases=15;auto output=allocate(cases*3*64*4*sizeof(float));auto stats=allocate(cases*80*sizeof(uint32_t));','''std::array<uint32_t,7> countsInput{1025,17,1,0,2,3,3};
    uint32_t totalDirections=0,totalSlots=0;std::array<uint32_t,7> offsets{},slotOffsets{};
    for(int level=0;level<7;++level){offsets[level]=totalDirections;slotOffsets[level]=totalSlots;uint32_t slots=std::max(1u,countsInput[level]*2),side=8u<<level;totalDirections+=slots*side*side;totalSlots+=slots;}
    auto output=allocate(VkDeviceSize(totalDirections)*16);auto stats=allocate(VkDeviceSize(256+totalSlots)*4);
    auto* input=static_cast<uint32_t*>(stats.mapped);for(int level=0;level<7;++level){input[16+level]=countsInput[level];input[72+level]=offsets[level];input[80+level]=slotOffsets[level];}''')
cpp=cpp.replace('VkPipelineLayout pipelineLayout;check(', 'VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,4};pipelineLayoutInfo.pushConstantRangeCount=1;pipelineLayoutInfo.pPushConstantRanges=&push;VkPipelineLayout pipelineLayout;check(')
a=cpp.index('    std::ifstream file(');b=cpp.index('    VkCommandPoolCreateInfo',a)
cpp=cpp[:a]+'''    std::array<VkShaderModule,3> modules{};std::array<VkPipeline,3> pipelines{};
    for(int i=0;i<3;++i){
        std::ifstream file(argv[i+1],std::ios::binary|std::ios::ate);require(bool(file),"shader not found");auto bytes=file.tellg();std::vector<uint32_t> code(size_t(bytes)/4);file.seekg(0);file.read(reinterpret_cast<char*>(code.data()),bytes);
        VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};moduleInfo.codeSize=size_t(bytes);moduleInfo.pCode=code.data();check(vkCreateShaderModule(device,&moduleInfo,nullptr,&modules[i]));
        VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pipelineInfo.layout=pipelineLayout;pipelineInfo.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};pipelineInfo.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pipelineInfo.stage.module=modules[i];pipelineInfo.stage.pName="main";check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&pipelineInfo,nullptr,&pipelines[i]));
    }
'''+cpp[b:]
cpp=cpp.replace('VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);','VK_PIPELINE_BIND_POINT_COMPUTE,pipelines[0]);')
cpp=cpp.replace('vkCmdDispatch(command,1,1,cases);','''vkCmdDispatch(command,1,1,1);
    VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};ready.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;ready.dstAccessMask=VK_ACCESS_INDIRECT_COMMAND_READ_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&ready,0,nullptr,0,nullptr);
    for(int pass=1;pass<=2;++pass){vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines[pass]);for(int level=0;level<7;++level){vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&level);vkCmdDispatchIndirect(command,stats.buffer,(24+level*6+(pass==2?3:0))*4);}}
''')
a=cpp.index('    const char* names[]');b=cpp.index('    vkDestroyCommandPool',a)
cpp=cpp[:a]+'''    for(int level=0;level<7;++level){uint32_t count=countsInput[level],slots=std::max(1u,count*2),side=8u<<level,directions=side*side;
        for(uint32_t probe=0;probe<slots;++probe){bool scheduled=(probe%2)==1&&probe/2<count;require(counts[256+slotOffsets[level]+probe]==(scheduled?64u:0u),"integration dispatch missing, duplicate, or stale probe");
            for(uint32_t direction=0;direction<directions;++direction){auto* value=values+(offsets[level]+(count?(probe^1):probe)*directions+direction)*4;
                if(scheduled)require(value[0]==float(direction+1)&&value[1]==float(probe+1)&&value[2]==float(level+1)&&value[3]==1,"compact trace mapping missing or corrupt");
                else require(value[0]==0&&value[1]==0&&value[2]==0&&value[3]==0,"empty probe was dispatched");
            }
        }
        std::cout<<"Cascade "<<level<<": "<<count<<" sparse updates, "<<count*directions<<" directions; trace + integrate PASS\\n";
    }
'''+cpp[b:]
cpp=cpp.replace('vkDestroyPipeline(device,pipeline,nullptr);vkDestroyShaderModule(device,module,nullptr);','for(int i=0;i<3;++i){vkDestroyPipeline(device,pipelines[i],nullptr);vkDestroyShaderModule(device,modules[i],nullptr);}')
(out/'dispatch_test.cpp').write_text(cpp,encoding='utf-8')


def run_test(source, name, shaders):
    exe=out/(name+'.exe')
    subprocess.run(['cl','/nologo','/EHsc','/TP','/std:c++20','/I'+str(sdk/'Include'),str(source),'/Fe:'+str(exe),'/Fo:'+str(out/(name+'.obj')),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
    subprocess.run([str(exe)]+[str(out/shader) for shader in shaders],check=True)

run_test(repo/'AI Builder/Tests/RadianceCascadeLodTest.h','resolve_test',['resolve_test.spv'])
run_test(out/'dispatch_test.cpp','dispatch_test',['dispatch_args.spv','dispatch_trace.spv','dispatch_integrate.spv'])
