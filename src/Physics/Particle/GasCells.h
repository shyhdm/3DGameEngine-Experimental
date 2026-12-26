#pragma once
#include <cuda_runtime.h>
// Sparse spatial keys survive compaction, deletion and replacement of a population.
// No particle index or PhysX pointer crosses the Vulkan readback boundary.
using Key=unsigned long long;
struct Bin { Key key; unsigned index; float area; float4 air; };
struct Sample { float4 point,kick; };
struct Zone { float4 lo,hi; };
struct Grid {
    Bin* bins;
    Sample* samples;
    Zone* zones;
    unsigned* size;
    unsigned mask,nzones;
    float h,dt;
    unsigned capacity;
};
__device__ Bin* locate(Grid g,float4 p,float4* center){
    float x=floorf(p.x/g.h),y=floorf(p.y/g.h),z=floorf(p.z/g.h);
    if(!(fabsf(x)<1048576&&fabsf(y)<1048576&&fabsf(z)<1048576))return nullptr;
    Key key=Key(int(x)+1048576)|(Key(int(y)+1048576)<<21)|(Key(int(z)+1048576)<<42);
    Key hash=(key^(key>>30))*0xbf58476d1ce4e5b9ULL;
    hash=(hash^(hash>>27))*0x94d049bb133111ebULL;
    unsigned slot=unsigned(hash^(hash>>31))&g.mask;
    for(unsigned i=0;i<=g.mask;++i,slot=(slot+1)&g.mask){
        if(i>32&&center&&*g.size>g.capacity)return nullptr;
        Bin* b=g.bins+slot;
        Key prev=center?atomicCAS(&b->key,0ULL,key):b->key;
        if(!prev||prev==key){
            if(!center&&!prev)return nullptr;
            if(center)*center=make_float4((x+.5f)*g.h,(y+.5f)*g.h,(z+.5f)*g.h,1);
            return b;
        }
    }
    return nullptr;
}
__device__ float dotV(float3 a,float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
__device__ float3 addV(float3 a,float3 b,float k){return make_float3(a.x+k*b.x,a.y+k*b.y,a.z+k*b.z);}
__device__ float3 vecV(float4 a){return make_float3(a.x,a.y,a.z);}
__device__ bool resolved(float radius,float h){return 2*radius>=.7f*h;}
__device__ bool fast(float4 v,Grid g){
    return dotV(vecV(v),vecV(v))*g.dt*g.dt>.5625f*g.h*g.h;
}
__device__ void insertCell(Grid g,float4 p,float area){
    float4 center;
    Bin* b=locate(g,p,&center);
    if(b&&atomicAdd(&b->area,area)==0){
        unsigned id=atomicAdd(g.size,1u);
        if(id>=g.capacity)return; // Rebuild before applying any impulses.
        b->index=id;
        g.samples[id]={center,make_float4(0,0,0,0)};
    }
}
__device__ bool inside(Grid g,float3 p,float pad){
    for(unsigned i=0;i<g.nzones;++i){
        Zone z=g.zones[i];
        if(p.x>=z.lo.x-pad&&p.x<=z.hi.x+pad&&p.y>=z.lo.y-pad&&p.y<=z.hi.y+pad&&
           p.z>=z.lo.z-pad&&p.z<=z.hi.z+pad)return true;
    }
    return false;
}
// Sample the solid angle and occupied volume with equal-volume subcells.
// Integrate each moving point exactly over its voxel crossing intervals.
// The two extra intervals in the gather pass query future wind only.
template<bool apply>
__device__ __noinline__ void sweepGas(Grid g,float4 p,float4* velocity,float radius){
    float4 v=*velocity;
    float3 d=make_float3(v.x*g.dt,v.y*g.dt,v.z*g.dt);
    float travel=sqrtf(dotV(d,d));
    if(!isfinite(travel)||!inside(g,vecV(p),radius+3*travel+g.h))return;
    int n=resolved(radius,g.h)?max(2,int(ceilf(2*radius/g.h))+1):1;
    int count=0;
    for(int i=0;i<n*n*n;++i){
        int x=2*(i%n)+1-n,y=2*(i/n%n)+1-n,z=2*(i/(n*n))+1-n;
        count+=x*x+y*y+z*z<=n*n;
    }
    float share=1.f/count,area=3.14159265f*radius*radius*share;
    float3 total=make_float3(0,0,0);
    float extent=apply||travel<.25f*g.h?1.f:3.f;
    for(int i=0;i<n*n*n;++i){
        float3 normal=make_float3(2*(i%n)+1-n,2*(i/n%n)+1-n,2*(i/(n*n))+1-n);
        float l2=dotV(normal,normal);
        if(l2>n*n)continue;
        float3 a=addV(vecV(p),normal,radius/n);
        if(l2>0)normal=addV(make_float3(0,0,0),normal,rsqrtf(l2));
        // Clip the segment to the union's enclosing time interval.
        float start=extent,end=0;
        for(unsigned k=0;k<g.nzones;++k){
            Zone z=g.zones[k];float t0=0,t1=extent;
            auto clip=[&](float x,float u,float lo,float hi){
                if(fabsf(u)<1.e-10f){if(x<lo||x>hi)t1=-1;return;}
                float t=(lo-x)/u,b=(hi-x)/u;
                t0=fmaxf(t0,fminf(t,b));t1=fminf(t1,fmaxf(t,b));
            };
            clip(a.x,d.x,z.lo.x,z.hi.x);clip(a.y,d.y,z.lo.y,z.hi.y);clip(a.z,d.z,z.lo.z,z.hi.z);
            if(t1>t0){start=fminf(start,t0);end=fmaxf(end,t1);}
        }
        if(start>=end)continue;
        float3 first=addV(a,d,start);
        float3 c=make_float3(floorf(first.x/g.h),floorf(first.y/g.h),floorf(first.z/g.h));
        auto edge=[&](float x,float u,float cell){
            return fabsf(u)<1.e-10f?1.e30f:((cell+float(u>0))*g.h-x)/u;
        };
        float t=start;
        while(t<end){
            float tx=edge(a.x,d.x,c.x),ty=edge(a.y,d.y,c.y),tz=edge(a.z,d.z,c.z);
            float next=fminf(end,fminf(tx,fminf(ty,tz)));
            float4 q=make_float4((c.x+.5f)*g.h,(c.y+.5f)*g.h,(c.z+.5f)*g.h,1);
            if(fabsf(c.x)>=1048576||fabsf(c.y)>=1048576||fabsf(c.z)>=1048576)break;
            if(next>t&&inside(g,vecV(q),.5f*g.h)){
                float time=fmaxf(0.f,fminf(1.f,next)-t);
                if(!apply){
                    if(*g.size>g.capacity)return;
                    insertCell(g,q,fmaxf(1.e-20f,time*area));
                }else{
                    Bin* b=locate(g,q,nullptr);
                    if(b&&b->air.w>0){
                        float3 rel=addV(vecV(b->air),vecV(v),-1);
                        float speed=sqrtf(dotV(rel,rel));
                        float incoming=fmaxf(0.f,-dotV(rel,normal));
                        float h2=g.h*g.h,cellMass=1.204f*h2*g.h;
                        float frac=area*time/fmaxf(b->area,area*time);
                        float mask=fminf(1.f,h2/b->area);
                        // Tangential drag plus incident dynamic pressure. The
                        // displaced air follows the moving normal, not a no-slip wall.
                        float k=.5f*1.204f*area*time*mask*g.dt;
                        float drag=k*speed*(n==1?.47f:.20f);
                        float fill=fminf(1.f,(4.f/3.f)*radius*b->area/(h2*g.h));
                        float pressure=4.f*k*incoming+cellMass*frac*fill*fminf(1.f,incoming*g.dt/g.h);
                        float denom=1.f+(drag+pressure)*(p.w/(share*time)+1.f/(cellMass*frac));
                        float3 j=addV(make_float3(0,0,0),rel,drag/denom);
                        j=addV(j,normal,-pressure*incoming/denom);
                        total=addV(total,j,1);
                        float4* kick=&g.samples[b->index].kick;
                        atomicAdd(&kick->x,-j.x);atomicAdd(&kick->y,-j.y);atomicAdd(&kick->z,-j.z);
                        atomicAdd(&kick->w,sqrtf(dotV(j,j)));
                    }
                }
            }
            if(next>=end)break;
            if(tx<=next)c.x+=d.x>0?1:-1;
            if(ty<=next)c.y+=d.y>0?1:-1;
            if(tz<=next)c.z+=d.z>0?1:-1;
            t=fmaxf(t,next);
        }
    }
    if(apply)*velocity=make_float4(v.x+p.w*total.x,v.y+p.w*total.y,v.z+p.w*total.z,v.w);
}

extern "C" __global__ void binGas(Grid g,unsigned count,const float4* points,float radius,float4* velocities){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count)return;
    float4 p=points[i];
    if(!(p.w>0&&isfinite(p.w)))return;
    if(resolved(radius,g.h)||fast(velocities[i],g)){
        sweepGas<false>(g,p,velocities+i,radius);
        return;
    }
    if(inside(g,vecV(p),0))insertCell(g,p,3.14159265f*radius*radius);
}
extern "C" __global__ void linkGas(Grid g,unsigned count,const Sample* wind){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i<count)if(auto* b=locate(g,wind[i].point,nullptr))b->air=wind[i].kick;
}
extern "C" __global__ void dragGas(Grid g,unsigned count,const float4* points,float4* velocities,float radius){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count)return;
    float4 p=points[i];
    if(!(p.w>0&&isfinite(p.w)))return;
    if(*g.size>g.capacity)return;
    if(resolved(radius,g.h)||fast(velocities[i],g)){
        sweepGas<true>(g,p,velocities+i,radius);
        return;
    }
    auto* b=locate(g,p,nullptr);
    if(!b||!(b->air.w>0)||b->area<1.e-15f)return;
    float4 v=velocities[i];
    float x=b->air.x-v.x,y=b->air.y-v.y,z=b->air.z-v.z;
    float speed=sqrtf(x*x+y*y+z*z);
    if(!(speed>1.e-5f&&isfinite(speed)))return;
    // Projected sphere drag with shared area shielding and an implicit
    // two-mass relaxation. Each particle gets its share of cell air mass.
    float area=3.14159265f*radius*radius;
    float cover=fminf(1.f,g.h*g.h/b->area);
    float airMass=1.204f*g.h*g.h*g.h*(area/b->area);
    float k=.5f*1.204f*.47f*speed*area*cover*g.dt;
    float j=k/(1.f+k*(p.w+1.f/airMass));
    float scale=j*p.w;
    velocities[i]=make_float4(v.x+x*scale,v.y+y*scale,v.z+z*scale,v.w);
    float4* kick=&g.samples[b->index].kick;
    atomicAdd(&kick->x,-x*j);atomicAdd(&kick->y,-y*j);atomicAdd(&kick->z,-z*j);
    atomicAdd(&kick->w,j*speed);
}
