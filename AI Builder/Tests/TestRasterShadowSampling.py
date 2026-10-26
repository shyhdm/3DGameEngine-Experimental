"""Execute actual directional-shadow GLSL with synthetic depths on headless Vulkan.

Requires an x64 MSVC developer shell and VULKAN_SDK. Creates no windows.
"""
from pathlib import Path
import argparse
import os
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve(); out.mkdir(parents=True, exist_ok=True)
    sdk = Path(os.environ['VULKAN_SDK'])
    source = (ROOT/'Assets/Shaders/Raster/StandardLighting.glsl').read_text(encoding='utf-8')
    begin = source.index('int DirectionalCascade(')
    end = source.index('float CalculateShadow(', begin)
    prefix = '''#version 460
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint counters[];};
int shadowMap=0,shadowCascadeCount=4;
bool hasShadowMap=true;
mat4 shadowCascadeMatrices[4],lightSpaceMatrix,shadowCameraView;
vec4 shadowCascadeSplits=vec4(20,100,500,4000),shadowCascadeBiasScales=vec4(1);
float shadowBias=.0002,shadowStrength=1;
int scenario(){return int(gl_GlobalInvocationID.z);}
ivec2 textureSize(int image,int level){return ivec2(64,32);}
vec4 texture(int image,vec2 uv){
 ivec2 q=ivec2(clamp(floor(uv*vec2(64,32)),vec2(0),vec2(63,31)));
 int s=scenario();float depth;
 if(s==10)depth=.501;
 else if(s==11)depth=.4;
 else if(s==12)depth=.5+4.*((float(q.x)+.5)/32.-.5);
 else if(s>=6&&s<=9&&q.x<32)depth=q.x<16?.1:.9;
 else {int cascade=q.x<32?0:(q.y<16?(q.x<48?1:2):3);depth=(cascade==0||cascade==3)?.1:.9;}
 return vec4(depth);
}
'''
    suffix = '''
void main(){
 int s=scenario();shadowCameraView=mat4(1);
 mat4 m=mat4(0);m[0][0]=1;m[3]=vec4(0,0,.5,1);
 for(int c=0;c<4;++c)shadowCascadeMatrices[c]=m;
 mat4 uncovered=m;uncovered[3].x=4;
 shadowCascadeMatrices[0]=uncovered;
 float value=0;
 if(s==0)value=DirectionalShadowAt(vec3(0,0,-10),vec3(0),vec3(0),1.,2);
 if(s==1)value=DirectionalShadowAt(vec3(0,0,-1000),vec3(0),vec3(0),1.,2);
 if(s==2)value=DirectionalShadowAt(vec3(0,0,-480),vec3(0),vec3(0),1.,2);
 shadowCascadeMatrices[0]=m;
 if(s==3)value=DirectionalShadowAt(vec3(0,0,-25),vec3(0),vec3(0),1.,2);
 if(s==4)value=DirectionalCascadeSample(0,vec3(-.999,0,-10),vec3(0),vec3(0),1.,2);
 if(s==5)value=DirectionalCascadeSample(1,vec3(.999,0,-60),vec3(0),vec3(0),1.,2);
 if(s>=6&&s<=9){float x=s==6?-.08:s==7?.08:s==8?0.:-.2;value=DirectionalCascadeSample(0,vec3(x,0,-10),vec3(0),vec3(0),1.,2);}
 if(s>=10&&s<=12){shadowCascadeMatrices[0]=mat4(1);value=DirectionalCascadeSample(0,vec3(0),vec3(1,0,4),vec3(0,1,0),1.,2,s!=12);}
 if(s==13)value=DirectionalCascadeSample(0,vec3(3,0,0),vec3(0),vec3(0),1.,2);
 if(s==14||s==15){shadowCascadeCount=1;lightSpaceMatrix=m;lightSpaceMatrix[3].y=-.5;value=DirectionalShadowAt(vec3(s==14?-.5:.5,0,-10),vec3(0),vec3(0),1.,2);}
 if(s>=16){shadowCascadeMatrices[0]=uncovered;hasShadowMap=s!=16;value=DirectionalShadowAt(vec3(0,0,s==17?-3825.:s==18?-4500.:-10.),vec3(0),vec3(0),1.,2);}
 results[s]=vec4(value,0,0,1);
}
'''
    comp = out/'raster-shadow.comp'; spv = out/'raster-shadow.spv'
    comp.write_text(prefix+source[begin:end]+suffix, encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'), '-V', '--target-env', 'vulkan1.2', '-o', str(spv), str(comp)], check=True)
    subprocess.run([str(sdk/'Bin/spirv-val.exe'), '--target-env', 'vulkan1.2', str(spv)], check=True)
    harness = (ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
    harness = harness.replace('constexpr int cases=15;', 'constexpr int cases=19;')
    start = harness.index('    const char* names[]='); end = harness.index('    vkDestroyCommandPool', start)
    checks = '''
    const char* names[]={"cascade near","cascade far","cascade overlap","near coverage","near atlas clamp","far atlas clamp","near shadow edge","near lit edge","half coverage","full contrast","curved grazing receiver","real occluder on curved receiver","steep planar receiver","outside footprint","legacy shadow","legacy light","disabled shadows","far fade","beyond distance"};
    std::array<float,cases> expected{0,1,.5,1,1,0,.945,.055,.5,1,0,1,0,0,1,0,0,.5,0};
    for(int test=0;test<cases;++test){float value=values[test*4];
        std::cout<<names[test]<<": "<<value<<"\\n";
        require(std::isfinite(value)&&std::abs(value-expected[test])<.02f,names[test]);}
    std::cout<<"PASS 19 actual directional-shadow GLSL cases; no window created\\n";
'''
    harness = harness[:start]+checks+harness[end:]
    cpp = out/'raster-shadow.cpp'; exe = out/'raster-shadow.exe'
    cpp.write_text(harness, encoding='utf-8')
    try:
        subprocess.run(['cl', '/nologo', '/TP','/std:c++20', '/EHsc', '/O2', str(cpp), '/I'+str(sdk/'Include'),
                        '/Fo'+str(out/'raster-shadow.obj'), '/Fe'+str(exe), '/link',
                        '/LIBPATH:'+str(sdk/'Lib'), 'vulkan-1.lib'], check=True)
        subprocess.run([str(exe), str(spv)], check=True)
    finally:
        exe.unlink(missing_ok=True)


if __name__ == '__main__':
    main()
