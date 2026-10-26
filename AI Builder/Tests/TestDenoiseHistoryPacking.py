"""Execute the real temporal denoiser with opaque and transmission history layouts.

Run from an x64 MSVC developer shell with VULKAN_SDK set.
Synthetic guides/history isolate packing: reprojection, accumulation and moments
remain the engine's actual GLSL. Generated files stay in out/denoise-packing-tests.
"""
from pathlib import Path
import os,re,subprocess
repo=Path(__file__).resolve().parents[2]
out=repo/'out/denoise-packing-tests';out.mkdir(parents=True,exist_ok=True)
sdk=Path(os.environ['VULKAN_SDK'])
source=(repo/'Assets/Shaders/RayTracing/Denoise/RayDenoise.glsl').read_text(encoding='utf-8')
fragment=source[source.index('#if defined(FRAGMENT_SHADER)')+len('#if defined(FRAGMENT_SHADER)'):]
fragment=fragment[:fragment.rindex('#endif')]
fragment=re.sub(r'^uniform .*;\n','',fragment,flags=re.M)
fragment=re.sub(r'layout\(location=\d+\) out vec4 (\w+);',r'vec4 \1;',fragment)
fragment=re.sub(r'float toleranceAt\(vec3 position\)\{[^\n]+\}', 'float toleranceAt(vec3 position){return .01;}',fragment)
fragment=fragment.replace('void main(){','void temporalMain(){')
prefix='''#version 460
#define PASS_TEMPORAL 1
#define sampler2DArray int
#define gl_FragCoord vec4(.5,.5,0,1)
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
int surfaces=0,history=1,momentsImage=2,colorImage=3,motionTransforms=0;
bool objectMotionAvailable=false;int motionTransformCount=0;
mat4 previousVP=mat4(1),currentVP=mat4(1);vec2 viewport=vec2(1);
bool historyValid=true,cameraMoving=false,geometryMoving=false,lightingMoving=false;
int stepWidth=1,guideBank=0,momentOffset=TEST_SIGNALS;
bool firstPass=false,radianceCascadesGI=false,roughReflectionReuse=false,nrdDiffuse=false,nrdSpecular=false,nrdTransmission=false;
vec4 texelFetch(int image,int offset){return vec4(0);}
vec4 texelFetch(int image,ivec3 address,int lod){
 int layer=address.z;
 if(image==0){
  if(layer==0||layer==6)return vec4(0,0,0,1);
  if(layer==1||layer==7)return vec4(0,1,0,.8);
  if(layer==2||layer==8)return vec4(0,1,0,1);
  if(layer>=3&&layer<=5)return vec4(vec3(2.0+2.0*float(layer-3)),1);
 }
 if(image==1){
  if(layer<TEST_SIGNALS)return vec4(vec3(.5+float(layer)),1);
  int signal=layer-TEST_SIGNALS;
  if(signal>=0&&signal<TEST_SIGNALS)return vec4(1+signal,4+signal,0,5+signal);
 }
 return vec4(999);
}
'''
suffix='''
void main(){temporalMain();results[0]=reflected;results[1]=reflectedMoments;results[2]=lighting;results[3]=lightingMoments;
#if !defined(NO_TRANSMISSION)
results[4]=transmitted;results[5]=transmittedMoments;
#endif
}
'''
def run(args):subprocess.run([str(a) for a in args],check=True)
for signals in [2,3]:
    path=out/f'temporal-{signals}.comp'
    path.write_text(prefix+fragment+suffix,encoding='utf-8')
    args=[sdk/'Bin/glslangValidator.exe','-V','--target-env','vulkan1.2',f'-DTEST_SIGNALS={signals}']
    if signals==2:args+=['-DNO_TRANSMISSION=1']
    run(args+['-o',path.with_suffix('.spv'),path])
    run([sdk/'Bin/spirv-val.exe','--target-env','vulkan1.2',path.with_suffix('.spv')])
cpp=(repo/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
cpp=cpp.replace('require(argc==2,"shader path required");','require(argc==3,"shader path and signal count required");\n    int signals=std::stoi(argv[2]);')
cpp=cpp.replace('constexpr int cases=15','constexpr int cases=1')
a=cpp.index('    const char* names[]=');b=cpp.index('    vkDestroyCommandPool',a)
cpp=cpp[:a]+'''
    for(int signal=0;signal<signals;++signal){
        const float* color=values+signal*8;const float* moments=color+4;
        float age=6.f+signal,alpha=1.f/age,current=2.f+signal*2,old=.5f+signal;
        float expectedColor=old+(current-old)*alpha;
        for(int channel=0;channel<3;++channel)require(std::abs(color[channel]-expectedColor)<.00001f,"wrong history color/age packing");
        require(color[3]==1,"signal alpha changed");
        require(std::abs(moments[0]-((1.f+signal)+(current-(1.f+signal))*alpha))<.00001f,"wrong first moment offset");
        require(std::abs(moments[1]-((4.f+signal)+(current*current-(4.f+signal))*alpha))<.00001f,"wrong second moment offset");
        require(moments[3]==age,"history age read from the wrong layer");
    }
    std::cout<<"PASS "<<signals<<" signals: temporal colors, alpha, first/second moments and history age\\n";
'''+cpp[b:]
path=out/'history.cpp';path.write_text(cpp,encoding='utf-8')
exe=out/'history.exe'
run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2','/I'+str(sdk/'Include'),path,'/Fo'+str(out/'history.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'])
for signals in [2,3]:run([exe,out/f'temporal-{signals}.spv',signals])
