"""Compile soft-shadow passes and execute temporal-history GPU regressions.

Run in an x64 MSVC developer shell with VULKAN_SDK set:
    python "AI Builder/Tests/TestShadowHistory.py"

Uses the engine's actual temporal GLSL, with synthetic texture access. Covers
swept caster footprints, off-screen motion, light extent and stale histories.
Generated sources, shaders and executables stay in out/shadow-tests.
"""
from pathlib import Path
import subprocess
import os
import re

repo = Path(__file__).resolve().parents[2]
out = repo/'out/shadow-tests'
out.mkdir(parents=True, exist_ok=True)
validator = Path(os.environ['VULKAN_SDK'])/'Bin/glslangValidator.exe'
spirv = validator.with_name('spirv-val.exe')
source = (repo/'Assets/Shaders/RayTracing/Denoise/RayShadowDenoise.glsl').read_text(encoding='utf-8')
def run(args):
    subprocess.run([str(x) for x in args], check=True)

for stage, defines in [('vert',['VERTEX_SHADER']),('frag',['FRAGMENT_SHADER','PASS_TEMPORAL']),('frag',['FRAGMENT_SHADER','PASS_FILTER'])]:
    p = out/('-'.join(defines)+'.'+stage)
    p.write_text('#version 330 core\n'+''.join('#define '+d+' 1\n' for d in defines)+source,encoding='utf-8')
    run([validator,'-S',stage,p])

# Execute the actual temporal pass on synthetic guides/history and dirty bounds.
# Texture access is replaced with deterministic data; all rejection, slab,
# soft-source expansion, history-age and blend logic stays from the engine.
fragment = source[source.index('#if defined(FRAGMENT_SHADER)')+len('#if defined(FRAGMENT_SHADER)'):]
fragment = fragment[:fragment.rindex('#endif')]
fragment = re.sub(r'^uniform .*;\n','',fragment,flags=re.M)
fragment = fragment.replace('layout(location=0) out vec4 first;', 'vec4 first;').replace('layout(location=1) out vec4 second;', 'vec4 second;')
fragment = fragment.replace('void main(){','void shadowMain(){',1)
fragment = fragment.replace('texelFetch(shadowMotionData,','motionFetch(')
fragment = fragment.replace('toleranceAt(position.xyz)', '.01')
fragment = re.sub(r'float toleranceAt\(vec3 position\)\{[^\n]+\}\n','',fragment)
prefix = '''#version 460
#define PASS_TEMPORAL 1
#define sampler2DArray int
#define gl_FragCoord vec4(.5,.5,0,1)
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint counters[];};
int surfaces=0,history=1,colorImage=2,guideBank=0,stepWidth=1;
vec2 viewport=vec2(1);mat4 previousVP=mat4(1);
bool historyValid,cameraMoving=false,lightingMoving;
vec3 shadowSunDirection;
int scenario(){return int(gl_WorkGroupID.z);}
uvec4 motionFetch(int index){
    int s=scenario();vec4 v=vec4(0);
    if(index==0)return uvec4(s>=5&&s<=10?1:0);
    if(index==70)v.x=s==0||s==14||s==15||s==16?0:s==17?12:s==18?99:s==19?-1:1;
    if(index==3)v.x=s==9?.2:0;
    if(index==4)v=vec4(0,10,0,s==8?5:0);
    if(index==7)v.z=s==10?1.5:0;
    if(index>=71&&index<=94){
        vec3 low=vec3(-.25,2,-.25),high=vec3(.25,3,.25);
        if(s==2||s==7){low.y=-3;high.y=-2;}
        if(s==3){low.x=4;high.x=5;}
        if(s==4){low.x=0;high.x=1;}
        if(s==6){low.y=12;high.y=13;}
        if(s==9||s==10){low=vec3(1,9,-.25);high=vec3(1.2,9.5,.25);}
        if(s==11){low=vec3(-1);high=vec3(1);}
        if(s==12){low=vec3(0,2,0);high=vec3(1,3,1);}
        if(s==13){low.y=10001;high.y=10002;}
        if(s==17&&(index-71)/2<11){low.x=4;high.x=5;}
        v=vec4((index-71)%2==0?low:high,0);
    }
    return floatBitsToUint(v);
}
vec4 texelFetch(int image,ivec3 p,int lod){
    if(image==1){if(p.z==0)return vec4(16777215,16777215,16777215,23);return vec4(16777215,16777215,16777215,1);}
    if(p.z>=13)return vec4(0);
    int layer=p.z%6;
    if(layer==0)return vec4(scenario()==16&&p.z==6?1:0,0,0,1);
    if(layer==1||layer==2)return vec4(0,1,0,1);
    return vec4(0);
}
'''
suffix = '''
void main(){
    int s=scenario();historyValid=s!=15;lightingMoving=s==14;
    shadowSunDirection=s>=5&&s<=8||s==10||s==11?vec3(0):vec3(0,1,0);
    shadowMain();results[s]=vec4(first.w,unpackShadow(first.x).r,second.w,0);
}
'''
p=out/'shadow_history.comp'
p.write_text(prefix+fragment+suffix,encoding='utf-8')
run([validator,'-V','--target-env','vulkan1.2','-S','comp','-o',out/'shadow_history.spv',p])
run([spirv,'--target-env','vulkan1.2',out/'shadow_history.spv'])

harness=(repo/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
harness=harness.replace('constexpr int cases=15;', 'constexpr int cases=20;')
start=harness.index('    const char* names[]=')
end=harness.index('    vkDestroyCommandPool',start)
harness=harness[:start]+'''
    const char* names[]={"static history", "moving sun caster", "fallen below receiver", "unrelated lateral caster", "parallel boundary ray", "point-light caster", "beyond point light", "behind receiver", "outside light range", "solar penumbra", "local-light penumbra", "inactive lights", "box corner", "beyond trace reach", "lighting change clipping", "global invalidation", "receiver disocclusion", "last dirty region", "bounded region count", "empty region count"};
    std::array<int,cases> ages{24,1,24,24,1,1,24,24,24,1,1,24,1,24,4,1,1,1,1,24};
    for(int test=0;test<cases;++test){
        const auto* value=values+test*4;
        require(value[0]==float(ages[test]),names[test]);
        require(std::isfinite(value[1])&&value[2]==1,"invalid temporal result");
        if(ages[test]==1)require(value[1]==0,"affected receiver retained stale shadow");
        if(ages[test]==24)require(value[1]>.9,"unaffected receiver lost accumulated shadow");
        if(test==14)require(value[1]<.01,"light motion was not clipped");
        std::cout<<names[test]<<": age "<<value[0]<<"; PASS\\n";
    }
''' + harness[end:]
(out/'shadow_history.cpp').write_text(harness,encoding='utf-8')
print('Shader compilation passed; GPU regression sources prepared.',flush=True)

sdk=Path(os.environ['VULKAN_SDK'])
run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',out/'shadow_history.cpp',
     '/I'+str(sdk/'Include'),'/Fo'+str(out/'shadow_history.obj'),
     '/Fe'+str(out/'shadow_history.exe'),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'])
run([out/'shadow_history.exe',out/'shadow_history.spv'])
