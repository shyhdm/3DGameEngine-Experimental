#include "NvFlowShader.hlsli"
// Match the FlowExchange constant and layer buffers.
struct Params {
    NvFlowSparseLevelParams vel;
    NvFlowSparseLevelParams density;
    uint layers;
    float blend;
    uint2 pad;
};
struct Probe { float4 positionArea, normal, velocity, arm; };
struct Wrench { float4 force, torque; };
[[vk::binding(0,0)]] ConstantBuffer<Params> p;
[[vk::binding(1,0)]] StructuredBuffer<uint> table;
[[vk::binding(2,0)]] Texture3D<float4> velocity;
[[vk::binding(3,0)]] Texture3D<float4> density;
[[vk::binding(4,0)]] StructuredBuffer<NvFlowSparseLayerParams> layers;
[[vk::binding(5,0)]] StructuredBuffer<Probe> probes;
[[vk::binding(6,0)]] SamplerState linearSampler;
[[vk::binding(7,0)]] RWStructuredBuffer<Wrench> result;
groupshared float3 forces[32], torques[32];
[numthreads(32,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint shape=group.x+65535u*group.y;
    uint count,strideBytes;result.GetDimensions(count,strideBytes);
    if(shape>=count)return;
    float3 force=0,torque=0;
    if(lane<24){
        Probe q=probes[24*shape+lane];
        float3 normal=q.normal.xyz;
        float3 vd=float3(p.vel.blockDimLessOne+1);
        float3 dd=float3(p.density.blockDimLessOne+1);
        float3 weighted=0;
        float sum=0;
        if(q.positionArea.w>0)for(uint i=0;i<p.layers;++i){
            NvFlowSparseLayerParams layer=layers[i];
            if(!layer.numLocations)continue;
            // Sample the incoming stream outside Flow's zero-velocity boundary.
            float3 b=q.positionArea.xyz*layer.blockSizeWorldInv+normal*1.5f/vd;
            if(any(b<float3(layer.locationMin.xyz))||any(b>=float3(layer.locationMax.xyz)+1))continue;
            float4 d=NvFlowGlobalReadLinear4f(density,linearSampler,table,p.density,b*dd,layer.layerAndLevel);
            float w=saturate(4*max(max(d.x,d.y),d.w));
            if(w>0){
                weighted+=w*NvFlowGlobalReadLinear4f(velocity,linearSampler,table,p.vel,b*vd,layer.layerAndLevel).xyz;
                sum+=w;
            }
        }
        if(sum>0){
            // Treat overlapping tracers as a single air stream. rho=1.225 kg/m3, Cd=1.
            float3 rel=weighted/sum-q.velocity.xyz;
            float speed=min(100.f,max(0.f,-dot(rel,normal)));
            force=-normal*(.6125f*q.positionArea.w*saturate(sum)*speed*speed);
            torque=cross(q.arm.xyz,force);
        }
    }
    forces[lane]=force;torques[lane]=torque;
    for(uint stride=16;stride>0;stride>>=1){
        GroupMemoryBarrierWithGroupSync();
        if(lane<stride){forces[lane]+=forces[lane+stride];torques[lane]+=torques[lane+stride];}
    }
    if(!lane){
        Wrench r;r.force=float4(forces[0],0);r.torque=float4(torques[0],0);
        result[shape]=r;
    }
}
