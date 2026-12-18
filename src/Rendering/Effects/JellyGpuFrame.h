#pragma once
#include "Rendering/GpuCompute.h"
namespace engine {
// The authored jelly uses six 23x23 faces. Extra texels in the embedded
// position buffer store inverse cage, previous orientation, and decal.
class JellyGpuFrame {
public:
    static constexpr unsigned count=6*23*23,extra=11;
    static bool available(const Mesh& mesh){return mesh.gpuFrame()&&mesh.vertexCount()==count;}
    void update(GLuint positions){
        GpuCompute::State saved;
        if(!program_){
            program_=std::make_unique<GpuCompute>();
            program_->source(R"GLSL(#version 430
layout(local_size_x=64) in;
layout(std430,binding=0) buffer Positions {vec4 p[];};
const int N=3174;
shared vec3 limitsA[64],limitsB[64],moment[64],squareSum[64],products[64];
shared vec2 heading;
vec2 turn(vec2 v){return vec2(-v.y,v.x);}
vec3 patchCenter(int face){
    vec3 s=vec3(0);
    for(int y=8;y<=14;++y)for(int x=8;x<=14;++x)s+=p[face*529+y*23+x].xyz;
    return s/49.;
}
void main(){
    int i=int(gl_LocalInvocationIndex);
    if(i==0){
        mat4 cage=mat4(1);vec3 center=vec3(0);
        vec2 fit=vec2(0),prior=p[N+7].xy;
        bool initial=dot(prior,prior)<.5;
        if(initial)prior=vec2(1,0);
        for(int j=0;j<3;++j){
            vec3 a=patchCenter(j*2),b=patchCenter(j*2+1);
            cage[j]=vec4(b-a,0);center+=a+b;
            vec3 axis=(b-a)/max(length(b-a),1e-6);
            vec2 prev=initial?mat3(1)[j].xz:p[N+4+j].xz;
            fit+=vec2(dot(prev,axis.xz),dot(turn(prev),axis.xz));
            p[N+4+j]=vec4(axis,0);
        }
        heading=length(fit)>1e-5?normalize(prior*fit.x+turn(prior)*fit.y):prior;
        p[N+7]=vec4(heading,0,0);
        cage[3]=vec4(center/6.,1);
        if(abs(determinant(mat3(cage)))<1e-7){
            cage=mat4(1);cage[3]=vec4(center/6.,1);
        }
        mat4 frame=inverse(cage);
        for(int j=0;j<4;++j)p[N+j]=frame[j];
    }
    barrier();
    mat2 orientation=mat2(heading,turn(heading));
    vec3 lo=vec3(0),hi=lo,s=lo,q=lo,r=lo;
    for(int j=i;j<N;j+=64){
        vec3 v=p[j].xyz-p[0].xyz;v.xz=transpose(orientation)*v.xz;
        lo=min(lo,v);hi=max(hi,v);s+=v;q+=v*v;r+=v.xxz*v.zyy;
    }
    limitsA[i]=lo;limitsB[i]=hi;moment[i]=s;squareSum[i]=q;products[i]=r;
    for(int h=32;h>0;h/=2){
        barrier();
        if(i<h){
            limitsA[i]=min(limitsA[i],limitsA[i+h]);limitsB[i]=max(limitsB[i],limitsB[i+h]);
            moment[i]+=moment[i+h];squareSum[i]+=squareSum[i+h];products[i]+=products[i+h];
        }
    }
    if(i==0){
        lo=limitsA[0];hi=limitsB[0];
        vec3 m=moment[0]/float(N),var=max(squareSum[0]/float(N)-m*m,vec3(0));
        vec3 cov=products[0]/float(N)-m.xxz*m.zyy;
        vec3 e=max((hi-lo)*.5,vec3(.001));
        vec2 size=mix(e.xz,clamp(sqrt(var.xz)*(.5/.368),e.xz*.65,e.xz*1.05),.55);
        float k=clamp(cov.x/(size.x*size.y),-.65,.65)*.5;
        mat2 inv=orientation*transpose(inverse(mat2(size.x,k*size.y,k*size.x,size.y)));
        vec2 shear=clamp(cov.yz/e.y,-size*.25,size*.25)*.45;
        p[N+8]=vec4(p[0].xz+orientation*((lo.xz+hi.xz)*.5-shear),p[0].y+lo.y,1./e.y);
        p[N+9]=vec4(inv[0],inv[1]);
        p[N+10]=vec4(clamp(e.y/max(.001,(size.x+size.y)*.5),.4,1.6),2.75*max(size.x,size.y),1,0);
    }
}
)GLSL");
        }
        program_->use();GpuCompute::bind(0,positions);GpuCompute::dispatch(1);
        GpuCompute::load<void(APIENTRY*)(GLbitfield)>("glMemoryBarrier")(0x2000|0x8|0x200|1);
    }
private:
    std::unique_ptr<GpuCompute> program_;
};
}
