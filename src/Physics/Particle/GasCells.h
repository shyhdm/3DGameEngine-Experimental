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
};
__device__ Bin* locate(Grid g,float4 p,float4* center){
    float x=floorf(p.x/g.h),y=floorf(p.y/g.h),z=floorf(p.z/g.h);
    if(!(fabsf(x)<1048576&&fabsf(y)<1048576&&fabsf(z)<1048576))return nullptr;
    Key key=Key(int(x)+1048576)|(Key(int(y)+1048576)<<21)|(Key(int(z)+1048576)<<42);
    Key hash=(key^(key>>30))*0xbf58476d1ce4e5b9ULL;
    hash=(hash^(hash>>27))*0x94d049bb133111ebULL;
    unsigned slot=unsigned(hash^(hash>>31))&g.mask;
    for(unsigned i=0;i<=g.mask;++i,slot=(slot+1)&g.mask){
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
extern "C" __global__ void binGas(Grid g,unsigned count,const float4* points,float radius){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count)return;
    float4 p=points[i];
    if(!(p.w>0&&isfinite(p.w)))return;
    for(unsigned j=0;j<g.nzones;++j){
        Zone z=g.zones[j];
        if(p.x<z.lo.x||p.y<z.lo.y||p.z<z.lo.z||p.x>z.hi.x||p.y>z.hi.y||p.z>z.hi.z)continue;
        float4 center;
        Bin* b=locate(g,p,&center);
        if(b&&atomicAdd(&b->area,3.14159265f*radius*radius)==0){
            unsigned id=atomicAdd(g.size,1u);
            b->index=id;
            g.samples[id]={center,make_float4(0,0,0,0)};
        }
        return;
    }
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
    auto* b=locate(g,p,nullptr);
    if(!b||!(b->air.w>0))return;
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
