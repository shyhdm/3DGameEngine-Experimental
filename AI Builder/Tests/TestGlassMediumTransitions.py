"""Reproduce false total internal reflection at contacting/overlapping glass boxes. Analytic geometry and white lighting isolate production medium tracking; requires MSVC/VULKAN_SDK."""
from pathlib import Path
import os,subprocess
r=Path(__file__).resolve().parents[2]
import argparse
parser=argparse.ArgumentParser(description='Production smooth-glass medium transitions on Vulkan; no engine window');parser.add_argument('--output',required=True,type=Path);parser.add_argument('--colored-furnace',action='store_true');parser.add_argument('--contact-culling',action='store_true');parser.add_argument('--convex-acceleration',action='store_true');args=parser.parse_args();out=args.output.resolve()
if out.is_relative_to(r):raise ValueError('Use an output directory outside the project')
out.mkdir(parents=True,exist_ok=True)
s=(r/'Assets/Shaders/RayTracing/Tracing/RayReflections.glsl').read_text(encoding='utf-8');body=s[s.index('float averageColor(vec3 value)'):s.index('// Weighted reservoir resampling')]
# Keep the actual production smooth-glass walker; unrelated opaque tracing is a white terminal.
a=body.index('vec3 tracePathBudgetHit(');b=body.index('float dielectricReflectance(',a);body=body[:a]+body[b:]
prefix='''#version 460
#define RAY_LOOP
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) buffer Output{vec4 outputData[];};
layout(std430,binding=1) buffer Stats{uint counters[];};
struct Hit{float t;int triangleIndex,instanceIndex;vec2 bary;};
struct Surface{vec3 N,base;float trans,metal,r,coat,scatterWeight;};
struct RaySurface{Surface s;vec3 position,geometric,attenuation,emission;float alphaMode,ior,attenuationDistance,dispersion;bool unlit,front;};
int layers;uint traceCount;
vec3 SafeNormalize(vec3 v){return normalize(v);}
vec3 SafeRefract(vec3 d,vec3 n,float eta){return refract(d,n,eta);}
mat3 basis(vec3 n){return mat3(1);}
vec4 dataFloat(int index){if(index==4)return vec4(0,0,1,1.5);if(index==5)return vec4(1,1,1,0);return index==68?vec4(1,2,0,0):vec4(0);}
int materialIndex(Hit h){return 0;}
uint testRng;int slabCount(){return layers<12?2:layers-11;}float randomFloat(){testRng^=testRng<<13;testRng^=testRng>>17;testRng^=testRng<<5;return float(testRng>>8)*(1.0/16777216.0);}
vec3 environmentRadiance(vec3 ray,float r){return vec3(1);}
float gap;uint wrongTarget=0u,falseTir=0u,totalTir=0u;
vec3 boxLow(int id){if(layers>=12)return vec3(-100,-100,float(id)*2);id^=int(gl_LocalInvocationIndex&1u);return id==0?vec3(-.5,0,-.5):vec3(-.5,1+gap,-.5);}
vec3 boxHigh(int id){return boxLow(id)+(layers>=12?vec3(200,200,1):vec3(1));}
bool insideGlass(vec3 p){for(int id=0;id<slabCount();++id)if(all(greaterThan(p,boxLow(id)))&&all(lessThan(p,boxHigh(id))))return true;return false;}
bool traceLimit(vec3 o,vec3 d,float limit,int excluded,out Hit hit){++traceCount;hit=Hit(limit,-1,-1,vec2(0));
 for(int id=0;id<slabCount();++id){if(id==excluded)continue;vec3 lo=boxLow(id),hi=boxHigh(id);
  for(int face=0;face<6;++face){int axis=face/2;if(abs(d[axis])<1e-8)continue;float plane=(face%2)==0?lo[axis]:hi[axis];float t=(plane-o[axis])/d[axis];vec3 p=o+d*t;int b=(axis+1)%3,c=(axis+2)%3;
   if(t>.0001&&t<hit.t&&p[b]>=lo[b]&&p[b]<=hi[b]&&p[c]>=lo[c]&&p[c]<=hi[c])hit=Hit(t,id*6+face,id,vec2(0));}}
 return hit.instanceIndex>=0;}
bool trace(vec3 o,vec3 d,out Hit h){return traceLimit(o,d,1e20,-1,h);}
RaySurface loadSurface(Hit h,vec3 o,vec3 d,float f){RaySurface s;s.position=o+d*h.t;int face=h.triangleIndex%6;vec3 outward=vec3(0);outward[face/2]=(face%2)==0?-1:1;s.front=dot(outward,d)<0;s.geometric=s.front?outward:-outward;
 s.s=Surface(s.geometric,vec3(1),1,0,.04,0,0);s.attenuation=vec3(1);s.emission=vec3(0);s.alphaMode=0;s.ior=1.5;s.dispersion=0;s.attenuationDistance=0;s.unlit=false;return s;}
vec3 ConsistentGlassNormal(Hit h,vec3 n,vec3 g,vec3 d){return n;}
bool contactTrace(vec3 o,vec3 d,float t,int id,out Hit h){return traceLimit(o,d,t,id,h);}
vec3 shadeTransmissionTerminal(RaySurface s,vec3 d,int samples){return vec3(1);}
vec3 tracePathBudgetHit(vec3 o,vec3 d,float f,float i,vec3 a,float ad,int channel,bool m,bool env,int budget,bool supplied,Hit hit){return vec3(1);}
vec3 GlassRefract(vec3 d,inout vec3 n,vec3 g,float eta){return refract(d,n,eta);}
vec3 GlassRayOrigin(vec3 p,vec3 n,vec3 d){return p+n*(dot(d,n)<0?-.0002:.0002)+d*.0001;}
float SpectralIor(float i,float d,int c){return i;}
'''
body=body.replace('float target=surface.front?surface.ior:(contactMedium>=0?contactIor:glassMediumIor(targetMaterial,spectralChannel));', 'float target=surface.front?surface.ior:(contactMedium>=0?contactIor:glassMediumIor(targetMaterial,spectralChannel));float expected=insideGlass(surface.position+ray*.00001)?1.5:1.0;if(abs(target-expected)>.001)++wrongTarget;if(abs(currentIor-expected)<.001&&dot(refract(ray,s.N,currentIor/target),refract(ray,s.N,currentIor/target))<1e-12)++falseTir;')
body=body.replace('bool totalInternalReflection=dot(refracted,refracted)<1e-12;', 'bool totalInternalReflection=dot(refracted,refracted)<1e-12;if(totalInternalReflection)++totalTir;')
suffix='''void main(){layers=int(gl_GlobalInvocationID.z);testRng=1u+uint(layers)*194521u+gl_LocalInvocationIndex*7341u;float gaps[12]=float[12](.02,.001,.0001,0,-.000001,-.00001,-.00005,-.0001,-.0002,-.0005,-.002,-.02);gap=layers<12?gaps[layers]:0;traceCount=0u;vec3 ray=layers<12?normalize(vec3(0,-.4,-1)):vec3(0,0,1);vec3 origin=layers<12?vec3(0,gap<0&&(gl_LocalInvocationIndex&2u)!=0u?1+gap*.5:1.15,.4997):vec3(0,0,.0003);vec3 value=traceGlassTransmission(origin,ray,.001,1.5,vec3(1),0,-1,layers<12?1^int(gl_LocalInvocationIndex&1u):0,0);outputData[layers*64+int(gl_LocalInvocationIndex)]=vec4(value.x,float(wrongTarget),float(falseTir),float(totalTir));}'''
prefix+='\nmat4 instanceInverse(int index){return mat4(1); }\nvec4 triangleAt(int index){return vec4(0); }\n'
if not args.contact_culling:prefix+='vec4 instanceAt(int index){return vec4(0); }\n'
if args.colored_furnace:
 prefix=prefix.replace('vec3 environmentRadiance(vec3 ray,float r){return vec3(1);}', 'vec3 environmentRadiance(vec3 ray,float r){return ray.z>0?vec3(1,.4,.1):vec3(.2,.6,1);}')
 suffix="""void main(){int test=int(gl_GlobalInvocationID.z);layers=15;testRng=1u+uint(test)*194521u+gl_LocalInvocationIndex*7341u;traceCount=0u;vec3 value=traceGlassTransmission(vec3(0,0,.0003),vec3(0,0,1),.001,1.5,vec3(1),0,-1,0,0);outputData[test*64+int(gl_LocalInvocationIndex)]=vec4(value,0);}"""
if args.contact_culling:
 if args.colored_furnace:parser.error('Run contact and colored furnace comparisons separately')
 # Read the production guard; only the actual ray intersection is analytic.
 gate=s[s.index('bool contactTrace('):s.index('#if defined(HARDWARE_RAY_QUERY)',s.index('bool contactTrace('))]
 prefix=prefix.replace('bool contactTrace(vec3 o,vec3 d,float t,int id,out Hit h){return traceLimit(o,d,t,id,h);}',gate+'return traceLimit(o,d,limit,excluded,h);}')
 prefix=prefix.replace('int layers;uint traceCount;', 'int layers;uint traceCount;bool isolate=false;vec4 instanceAt(int index){return vec4(isolate?-1.0:1.0);}')
 needle='outputData[layers*64+int(gl_LocalInvocationIndex)]=vec4(value.x,float(wrongTarget),float(falseTir),float(totalTir));'
 suffix=suffix.replace(needle, 'uint originalQueries=traceCount;testRng=1u+uint(layers)*194521u+gl_LocalInvocationIndex*7341u;traceCount=0u;isolate=layers>=12;vec3 optimized=traceGlassTransmission(origin,ray,.001,1.5,vec3(1),0,-1,layers<12?1^int(gl_LocalInvocationIndex&1u):0,0);counters[layers*80+int(gl_LocalInvocationIndex)]=originalQueries-traceCount;'+needle.replace('value.x','max(max(abs(value.r-optimized.r),abs(value.g-optimized.g)),abs(value.b-optimized.b))'))
if args.convex_acceleration:
 if args.contact_culling or args.colored_furnace:parser.error('Run convex acceleration separately')
 prefix=prefix.replace('int layers;uint traceCount;', 'int layers;uint traceCount;bool accelerate=false;')
 prefix=prefix.replace('vec4 dataFloat(int index){', 'vec4 dataFloat(int index){if(index>=100&&index<124){if(index>=112)return vec4(index-112,0,0,0);if(index>=106)return vec4(6+(index-106)*2,2,0,0);int face=index-100;vec3 n=vec3(0);n[face/2]=(face%2)==0?-1.0:1.0;return vec4(n,1);}')
 prefix=prefix.replace('vec4 instanceAt(int index){return vec4(0); }', 'vec4 instanceAt(int index){if(index%10==4)return vec4(-1,accelerate&&layers>=12?6:0,100,0);if(index%10==9)return vec4(0,0,(index/10)*12,0);return vec4(0); }')
 prefix=prefix.replace('mat4 instanceInverse(int index){return mat4(1); }', 'mat4 instanceInverse(int index){vec3 extent=(boxHigh(index)-boxLow(index))*.5,center=(boxHigh(index)+boxLow(index))*.5;mat4 m=mat4(1);m[0].x=1.0/extent.x;m[1].y=1.0/extent.y;m[2].z=1.0/extent.z;m[3]=vec4(-center/extent,1);return m; }')
 prefix=prefix.replace('vec4 triangleAt(int index){return vec4(0); }', 'vec4 triangleAt(int index){int t=(index/16)%12,v=index%16,face=t/2,axis=face/2,b=(axis+1)%3,c=(axis+2)%3;if(v>2)return vec4(0);vec2 uv[4]=vec2[4](vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,1));int corner=v==0?0:((t%2)==0?v:v+1);if(face%2==0&&v>0)corner=(t%2)==0?(3-v):(v==1?3:2);vec3 p=vec3(0);p[axis]=face%2==0?-1:1;p[b]=uv[corner].x;p[c]=uv[corner].y;return vec4(p,0); }')
 prefix=prefix.replace('id*6+face', 'id*12+face*2').replace('h.triangleIndex%6', '(h.triangleIndex/2)%6')
 # A colored opaque receiver is behind the last glass: an accidental HDR exit
 # would return white and fail the independent scene-continuation assertion.
 prefix=prefix.replace('return hit.instanceIndex>=0;}', 'if(layers>=12&&d.z>0.0){float t=(float(slabCount())*2.0+2.0-o.z)/d.z;if(t>.0001&&t<hit.t)hit=Hit(t,slabCount()*12+8,slabCount(),vec2(0));}return hit.instanceIndex>=0;}')
 prefix=prefix.replace('s.s=Surface(s.geometric,vec3(1),1,0,.04,0,0);', 's.s=Surface(s.geometric,vec3(1),h.instanceIndex==slabCount()?0:1,0,.04,0,0);')
 prefix=prefix.replace('vec3 shadeTransmissionTerminal(RaySurface s,vec3 d,int samples){return vec3(1);}', 'vec3 shadeTransmissionTerminal(RaySurface s,vec3 d,int samples){return vec3(.15,.35,.8);}')
 needle='outputData[layers*64+int(gl_LocalInvocationIndex)]=vec4(value.x,float(wrongTarget),float(falseTir),float(totalTir));'
 suffix=suffix.replace(needle, 'uint originalQueries=traceCount;testRng=1u+uint(layers)*194521u+gl_LocalInvocationIndex*7341u;traceCount=0u;accelerate=true;vec3 optimized=traceGlassTransmission(origin,ray,.001,1.5,vec3(1),0,-1,layers<12?1^int(gl_LocalInvocationIndex&1u):0,0);counters[layers*80+int(gl_LocalInvocationIndex)]=originalQueries-traceCount;outputData[layers*64+int(gl_LocalInvocationIndex)]=vec4(abs(value-optimized),optimized.r);')
comp=out/'test.comp';spv=out/'test.spv';comp.write_text(prefix+body+suffix,encoding='utf-8');sdk=Path(os.environ['VULKAN_SDK']);subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(spv),str(comp)],check=True)
h=(r/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;','constexpr int cases=28;');a=h.index('    const char* names[]=');b=h.index('    vkDestroyCommandPool',a);h=h[:a]+'''    for(int test=0;test<cases;++test){auto* v=values+test*64*4;for(int lane=0;lane<64;++lane){const auto* sample=v+lane*4;require(std::isfinite(sample[0])&&sample[0]>.98f&&sample[0]<1.001f,"lost glass energy");if(sample[1]!=0.f||sample[2]!=0.f)std::cerr<<"case "<<test<<" lane "<<lane<<" target "<<sample[1]<<" falseTIR "<<sample[2]<<"\\n";require(sample[1]==0.f&&sample[2]==0.f,"incorrect medium or false TIR");require(test>=3||sample[3]>0.f,"real TIR was removed or overlap still reflects");}std::cout<<"CASE "<<test+1<<" radiance="<<v[0]<<" wrongTarget="<<v[1]<<" falseTIR="<<v[2]<<" totalTIR="<<v[3]<<"\\n";}
'''+h[b:]
if args.colored_furnace:
 h=h.replace('constexpr int cases=28;', 'constexpr int cases=64;')
 start=h.index('    for(int test=0;test<cases;++test)');end=h.index('    vkDestroyCommandPool',start)
 h=h[:start]+"""    double average[3]{};for(int i=0;i<cases*64;++i)for(int c=0;c<3;++c){require(std::isfinite(values[i*4+c]),"nonfinite colored furnace");average[c]+=values[i*4+c]/double(cases*64);}
    // Independent 1D transport reference: eight interfaces (four slabs).
    double probability[8][2]{};for(int iteration=0;iteration<1000;++iteration){double next[8][2]{};for(int j=0;j<8;++j)for(int d=0;d<2;++d){int step=d?1:-1;int transmitted=j+step,reflected=j-step;double t=transmitted<0?0:transmitted>=8?1:probability[transmitted][d];double r=reflected<0?0:reflected>=8?1:probability[reflected][1-d];next[j][d]=.96*t+.04*r;}for(int j=0;j<8;++j)for(int d=0;d<2;++d)probability[j][d]=next[j][d];}
    double forward=probability[1][1];const double expected[3]{forward+(1-forward)*.2,forward*.4+(1-forward)*.6,forward*.1+(1-forward)};for(int c=0;c<3;++c){std::cout<<"COLOR "<<c<<" actual="<<average[c]<<" expected="<<expected[c]<<std::endl;require(std::abs(average[c]-expected[c])<.015,"biased glass branch sampling");}
"""+h[end:]
if args.contact_culling:
 h=h.replace('sample[0]>.98f&&sample[0]<1.001f','sample[0]<.000001f')
 h=h.replace('const auto* sample=v+lane*4;', 'const auto* sample=v+lane*4;if(test>=12)require(counts[test*80+lane]>0,"isolated interface queries were not removed");else require(counts[test*80+lane]==0,"overlap queries were changed");')
if args.convex_acceleration:
 start=h.index('    for(int test=0;test<cases;++test)');end=h.index('    vkDestroyCommandPool',start)
 h=h[:start]+"""    for(int test=0;test<cases;++test)for(int lane=0;lane<64;++lane){const auto* v=values+(test*64+lane)*4;for(int c=0;c<3;++c)require(std::isfinite(v[c])&&v[c]<.0001f,"convex acceleration changed scene transport");require(v[3]>0,"lost scene radiance");if(test>=12){require(v[3]<.99f,"exiting glass skipped the colored scene receiver");require(counts[test*80+lane]>0&&counts[test*80+lane]<1000,"internal scene queries were not reduced");}else require(counts[test*80+lane]==0,"contact geometry was incorrectly accelerated");}std::cout<<"PASS convex internal traversal: scene receiver preserved, contact fallback unchanged, fewer world queries\\n";
"""+h[end:]
cpp=out/'test.cpp';exe=out/'test.exe';cpp.write_text(h,encoding='utf-8')
try:
 subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'test.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True);subprocess.run([str(exe),str(spv)],check=True)
finally:exe.unlink(missing_ok=True)


