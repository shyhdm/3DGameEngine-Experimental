"""Universal HDR transmission: actual model convexity and GPU furnace; no window."""
from pathlib import Path
import argparse, subprocess, os
ROOT = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--output', required=True, type=Path)
p.add_argument('--build-dir', required=True, type=Path)
a = p.parse_args()
out = a.output.resolve()
if out.is_relative_to(ROOT):
    p.error('Use an external output directory')
out.mkdir(parents=True, exist_ok=True)
sdk = Path(os.environ['VULKAN_SDK'])
exe = out/'geometry.exe'
try:
    subprocess.run(['cl', '/nologo', '/TP','/std:c++20', '/EHsc', '/O2',
        '/I'+str(ROOT/'src'), '/I'+str(a.build_dir.resolve()/'vcpkg_installed/x64-windows-static/include'),
        str(ROOT/'AI Builder/Tests/HdrTransmissionGeometryTest.h'),
        '/Fo'+str(out/'geometry.obj'), '/Fe'+str(exe)], check=True, cwd=out)
    for model in ('BrilliantDiamond', 'LowPolyDiamond'):
        subprocess.run([str(exe), str(ROOT/f'Assets/Models/{model}.obj'),
                        str(out/f'{model}-planes.txt')], check=True)
finally:
    exe.unlink(missing_ok=True)
# Test the actual production selector independently of a Vulkan context.
hardware = (ROOT/'src/Rendering/RayTracing/HardwareRayTracing.h').read_text(encoding='utf-8')
start = hardware.index('    int MainPipelineIndex(')
end = hardware.index('    std::vector<int> RequiredPipelines(', start)
router = out/'routing.cpp'
router.write_text('#include <stdexcept>\n#include <iostream>\nstruct Router {bool sampleHdr_=false;\n'+hardware[start:end]+'\n};\nint main(){for(bool museum:{false,true})for(bool basic:{false,true})for(bool classic:{false,true}){\n Router r;r.sampleHdr_=museum;\n if(r.MainPipelineIndex(0,basic,classic)!=(classic?5:basic?3:0))throw std::runtime_error("reflection changed");\n if(r.MainPipelineIndex(1,basic,classic)!=(classic?6:basic?4:1))throw std::runtime_error("GI changed");\n if(r.MainPipelineIndex(2,basic,false)!=(museum?26:basic?25:2))throw std::runtime_error("transmission scene leak");\n }std::cout<<"PASS production pipeline routing: HDR switch affects transmission only; reflection/GI selectors unchanged\\n";}\n', encoding='utf-8')
exe = out/'routing.exe'
try:
    subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc',str(router),'/Fo'+str(out/'routing.obj'),'/Fe'+str(exe)],check=True,cwd=out)
    subprocess.run([str(exe)],check=True)
finally:
    exe.unlink(missing_ok=True)
s = (ROOT/'Assets/Shaders/RayTracing/Tracing/RayReflections.glsl').read_text(encoding='utf-8')
def extract(name):
    start = s.index(name)
    brace = s.index('{', start)
    depth, i = 1, brace+1
    while depth:
        depth += (s[i] == '{') - (s[i] == '}')
        i += 1
    return s[start:i]
helpers = '\n'.join(extract(name) for name in
    ['vec3 GlassRayOrigin(', 'vec3 absorb(', 'float dielectricReflectance('])
planes = [list(map(float, line.split())) for line in
          (out/'BrilliantDiamond-planes.txt').read_text().splitlines()]
array = ','.join('vec4('+','.join(str(v) for v in plane)+')' for plane in planes)
prefix = '''#version 460
#define RAY_LOOP
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Output{vec4 outputData[];};
layout(std430,binding=1) buffer Stats{uint counters[];};
uint transmissionBaseKey=7u;int test;uint fallback=0u,environmentCalls=0u;
struct Hit{float t;int instanceIndex,triangleIndex;vec2 bary;};
struct Surface{vec3 N;float r;};
struct RaySurface{Surface s;vec3 position,geometric;};
void meshTrace(int instance,vec3 o,vec3 d,inout Hit h){++fallback;h.t=1e30;for(int axis=0;axis<3;++axis){if(abs(d[axis])<1e-8)continue;float t=((d[axis]>0?1.0:-1.0)-o[axis])/d[axis];if(t>0.00001&&t<h.t){h.t=t;h.instanceIndex=instance;h.triangleIndex=axis*2+(d[axis]>0?1:0);}}}
RaySurface loadSurface(Hit h,vec3 o,vec3 d,float f){RaySurface s;s.position=o+d*h.t;s.geometric=vec3(0);s.geometric[h.triangleIndex/2]=(h.triangleIndex%2)==1?-1.0:1.0;s.s.N=s.geometric;s.s.r=.35;return s;}
vec3 ConsistentGlassNormal(Hit h,vec3 n,vec3 g,vec3 d){return n;}
vec3 roughDirection(Surface s,vec3 v){return reflect(-v,s.N);}

vec3 SafeNormalize(vec3 v){return normalize(v);}
vec3 GlassRefract(vec3 d,inout vec3 n,vec3 g,float eta){return refract(d,n,eta);}
uint transmissionKey(uint a,uint b){return a^b;}
void recordTransmissionReceiver(vec3 p,float d,uint key,vec3 w,vec3 n,float r,vec3 i,vec3 a){}
vec3 environmentRadiance(vec3 ray,float rough){++environmentCalls;return (test<12||test==14)?vec3(1):vec3(.2+.8*max(ray.y,0),.3+.7*max(ray.z,0),.4+.6*max(ray.x,0));}
mat4 instanceInverse(int index){return mat4(1);}
vec4 instanceAt(int index){return vec4(1,test==14?0:PLANECOUNT,0,0);}
vec3 traceGlassTransmission(vec3 o,vec3 r,float f,float i,vec3 a,float d,int c,int inst,int m){++fallback;return vec3(.25);}
vec4 dataFloat(int index){const vec4 planes[PLANECOUNT]=vec4[PLANECOUNT](PLANES);return planes[index];}
'''.replace('PLANECOUNT', str(len(planes))).replace('PLANES', array)
walker = (ROOT/'Assets/Shaders/RayTracing/Tracing/RayHdrTransmission.glsl').read_text(encoding='utf-8')
suffix = '''void main(){
 test=int(gl_GlobalInvocationID.z);
 float angle=float(gl_LocalInvocationIndex)*6.2831853/64.0;
 vec3 ray=normalize(vec3(cos(angle),.3+float(test%3)*.3,sin(angle)));
 if(test==14)ray=vec3(0,0,1);
 float ior=test==13?1.0:2.417;
 vec3 absorption=test==12?vec3(.3,.6,.9):vec3(1);
 vec3 result=traceHdrTransmission(vec3(0),ray,.001,ior,absorption,test==12?.2:0,-1,0,0);
 outputData[test*64+int(gl_LocalInvocationIndex)]=vec4(result,float(environmentCalls));
 counters[test*80+int(gl_LocalInvocationIndex)]=fallback;
}'''
comp, spv = out/'test.comp', out/'test.spv'
comp.write_text(prefix+helpers+walker+suffix, encoding='utf-8')
subprocess.run([str(sdk/'Bin/glslangValidator.exe'), '-V', '--target-env', 'vulkan1.2',
                '-o', str(spv), str(comp)], check=True)
h = (ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8')
start, end = h.index('    const char* names[]='), h.index('    vkDestroyCommandPool')
h = h[:start]+'''    for(int test=0;test<15;++test)for(int lane=0;lane<64;++lane){
 const auto* v=values+(test*64+lane)*4;
 for(int c=0;c<3;++c){require(std::isfinite(v[c])&&v[c]>=0&&v[c]<=1.001f,"invalid diamond radiance");if(test<12||test==14)require(v[c]>.99f,"white furnace lost energy");}
 require(test==14?counts[test*80+lane]>0:counts[test*80+lane]==0,"wrong convex/general routing");
 require(v[3]>0,"HDR was not sampled");
 }std::cout<<"PASS Museum facet walker: white/colored HDR, attenuation, inside/outside, unsupported fallback\\\\n";
'''+h[end:]
cpp, exe = out/'gpu.cpp', out/'gpu.exe'
cpp.write_text(h, encoding='utf-8')
try:
    subprocess.run(['cl', '/nologo', '/TP','/std:c++20', '/EHsc', '/O2', str(cpp),
        '/I'+str(sdk/'Include'), '/Fo'+str(out/'gpu.obj'), '/Fe'+str(exe),
        '/link', '/LIBPATH:'+str(sdk/'Lib'), 'vulkan-1.lib'], check=True, cwd=out)
    subprocess.run([str(exe), str(spv)], check=True)
finally:
    exe.unlink(missing_ok=True)
