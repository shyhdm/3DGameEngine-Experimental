"""Check production GGX visibility against a high precision Smith reference on headless Vulkan."""
from pathlib import Path
from decimal import Decimal, localcontext
import argparse, os, subprocess, math

ROOT=Path(__file__).resolve().parents[2]

def reference(nv,nl,roughness):
    with localcontext() as ctx:
        ctx.prec=70
        nv,nl,r=map(lambda x:Decimal(str(x)),(nv,nl,roughness))
        a=max(r*r,Decimal('.001'));a2=a*a
        nh=(nv+nl)/(Decimal(2)+2*nv*nl).sqrt()
        distribution=a2/(Decimal(str(math.pi))*(nh*nh*(a2-1)+1)**2)
        # Independently evaluate Smith G1/(2 cosine), including its analytic
        # boundary limit; never introduce a clamp on the joint cosine product.
        def projected_g1(c):
            if not c:return 1/a
            tangent2=(1-c*c)/(c*c)
            g1=2/(1+(1+a2*tangent2).sqrt())
            return g1/(2*c)
        return float(distribution*projected_g1(nv)*projected_g1(nl))

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',required=True,type=Path);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    if out.is_relative_to(ROOT):raise ValueError('Use an output directory outside the project')
    sdk=Path(os.environ['VULKAN_SDK'])
    source=(ROOT/'Assets/Shaders/Raster/StandardLighting.glsl').read_text(encoding='utf-8')
    structure=source[source.index('struct Surface {'):source.index('float CharlieDistribution(')]
    production=source[source.index('float GgxSpecular('):source.index('vec3 ScatterBackLight(')]
    cases=[(v,l,r) for r in [.04,.1,.3,.8,1.] for l in [.1,.6,.95] for v in [0.,1e-8,1e-6,1e-4,.05,.25,.75,1.]]
    rows=','.join('vec4('+','.join(format(x,'.12g') if '.' in format(x,'.12g') or 'e' in format(x,'.12g') else format(x,'.12g')+'.0' for x in (*c,reference(*c)))+')' for c in cases)
    comp=out/'ggx.comp';spv=out/'ggx.spv'
    comp.write_text('''#version 460
layout(local_size_x=1) in;
layout(std430,binding=0) buffer Results {vec4 results[];};
layout(std430,binding=1) buffer Counters {uint counters[];};
const float M_PI=3.141592653589793;
'''+structure+production+f'const vec4 inputs[{len(cases)}]=vec4[{len(cases)}]('+rows+''');
void main(){
 int i=int(gl_GlobalInvocationID.z);vec4 p=inputs[i];
 Surface s;s.N=vec3(0,0,1);s.r=p.z;s.aniso=0.;
 vec3 V=vec3(sqrt(max(1.-p.x*p.x,0.)),0,p.x);
 vec3 L=vec3(0,sqrt(max(1.-p.y*p.y,0.)),p.y);
 float actual=GgxSpecular(s,V,L,normalize(V+L));
 results[i]=vec4(actual,p.w,abs(actual-p.w)/max(abs(p.w),1e-6),0);
}
''',encoding='utf-8')
    subprocess.run([str(sdk/'Bin/glslangValidator.exe'),'-V','--target-env','vulkan1.2','-o',str(spv),str(comp)],check=True)
    subprocess.run([str(sdk/'Bin/spirv-val.exe'),'--target-env','vulkan1.2',str(spv)],check=True)
    harness=(ROOT/'AI Builder/Tests/RadianceCascadeLodTest.h').read_text(encoding='utf-8').replace('constexpr int cases=15;',f'constexpr int cases={len(cases)};')
    a=harness.index('    const char* names[]=');b=harness.index('    vkDestroyCommandPool',a)
    checks='''    float maximum=0;
    for(int test=0;test<cases;++test){float actual=values[test*4],error=values[test*4+2];
        require(std::isfinite(actual)&&actual>0&&std::isfinite(error)&&error<.0005f,"GGX visibility reference mismatch");maximum=std::max(maximum,error);}
    std::cout<<"PASS: "<<cases<<" production GGX GPU cases, maximum relative error "<<maximum<<", no window\\n";
'''
    cpp=out/'ggx.cpp';exe=out/'ggx.exe';cpp.write_text(harness[:a]+checks+harness[b:],encoding='utf-8')
    try:
        subprocess.run(['cl','/nologo','/TP','/std:c++20','/EHsc','/O2',str(cpp),'/I'+str(sdk/'Include'),'/Fo'+str(out/'ggx.obj'),'/Fe'+str(exe),'/link','/LIBPATH:'+str(sdk/'Lib'),'vulkan-1.lib'],check=True)
        subprocess.run([str(exe),str(spv)],check=True)
    finally:exe.unlink(missing_ok=True)

if __name__=='__main__':main()
