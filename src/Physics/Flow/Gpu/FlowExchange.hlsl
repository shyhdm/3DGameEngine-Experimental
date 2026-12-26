#include "NvFlowShader.hlsli"
// All layers read one immutable velocity snapshot. Only the second pass writes
// velocities and Flow's ghost cells. The divergence channel belongs to Flow.
struct Exchange {
    NvFlowSparseLevelParams vel;
    NvFlowSparseLevelParams density;
    uint layers;
    float blend;
    uint2 pad;
};
[[vk::binding(0,0)]] ConstantBuffer<Exchange> p;
[[vk::binding(1,0)]] StructuredBuffer<uint> table;
#ifdef WRITE_BACK
[[vk::binding(2,0)]] StructuredBuffer<float4> nextVelocity;
[[vk::binding(3,0)]] [[vk::image_format("rgba16f")]] RWTexture3D<float4> outputVelocity;
#else
[[vk::binding(2,0)]] Texture3D<float4> velocity;
[[vk::binding(3,0)]] Texture3D<float4> density;
[[vk::binding(4,0)]] StructuredBuffer<NvFlowSparseLayerParams> layers;
[[vk::binding(5,0)]] RWStructuredBuffer<float4> nextVelocity;
[[vk::binding(6,0)]] SamplerState linearSampler;
float occupancy(float4 d){
    // Relative tracer concentrations, not SI densities. Ignore the shadow channel.
    // A vanishing tracer must not brake a jet like a full gas cell.
    float c=max(0.f,max(max(d.x,d.y),d.w));
    return smoothstep(.005f,.32f,c);
}
// Compressing pairs on adjacent cell faces exchange normal momentum even
// before their centers overlap. Pressure ~ reduced density * closingSpeed^2.
// A bounded implicit step prevents overshoot at high local Courant numbers.
float3 pressureStep(uint other,float3 b,float3 vd,float3 dd,float h,float dt,float mass,float3 v){
    float3 dv=0;
    int key=layers[other].layerAndLevel;
    [unroll] for(int axis=0;axis<3;++axis){
        [unroll] for(int side=-1;side<=1;side+=2){
            float3 q=b;
            q[axis]+=side*h*layers[other].blockSizeWorldInv[axis];
            float m=occupancy(NvFlowGlobalReadLinear4f(density,linearSampler,table,p.density,q*dd,key));
            if(m<.001f)continue;
            float u=NvFlowGlobalReadLinear4f(velocity,linearSampler,table,p.vel,q*vd,key)[axis];
            float approach=max(0.f,side*(v[axis]-u));
            float pressure=m/(m+mass)*approach*approach;
            dv[axis]-=side*pressure*dt/(h+approach*dt);
        }
    }
    return dv;
}
#endif

[numthreads(128,1,1)]
void main(uint3 id:SV_DispatchThreadID){
    if(id.x>=p.vel.threadsPerBlock||id.y>=p.vel.numLocations)return;
    uint index=id.y*p.vel.threadsPerBlock+id.x;
    int3 t=NvFlowComputeThreadIdx(p.vel,id.x);
#ifdef WRITE_BACK
    NvFlowLocalWrite4f(outputVelocity,table,p.vel,id.y,t,nextVelocity[index]);
#else
    int4 r=NvFlowSingleVirtualToReal(table,p.vel,id.y,t);
    float4 v=velocity.Load(int4(r.xyz,0));
    uint me=NvFlowGetLayerParamIdx(table,p.vel,id.y);
    if(me<p.layers){
        float3 velDim=float3(p.vel.blockDimLessOne+1);
        float3 denDim=float3(p.density.blockDimLessOne+1);
        float3 local=(float3(t)+.5f)/velDim;
        float weight=occupancy(NvFlowLocalReadLinear4f(density,linearSampler,table,p.density,id.y,local*denDim));
        int4 location;
        if(weight>0.f&&NvFlowBlockIdxToLocation(table,p.vel,id.y,location)){
            float3 world=(float3(location.xyz)+local)*layers[me].blockSizeWorld;
            float3 delta=0;
            float total=weight;
            float3 pressure=0;
            float neighbors=0;
            for(uint i=0;i<p.layers;i++){
                if(i==me||layers[i].numLocations==0)continue;
                float3 b=world*layers[i].blockSizeWorldInv;
                if(any(b<float3(layers[i].locationMin.xyz))||any(b>=float3(layers[i].locationMax.xyz)+1.f))continue;
                int key=layers[i].layerAndLevel;
                float h=max(layers[me].blockSizeWorld.x,layers[i].blockSizeWorld.x)/velDim.x;
                float dt=min(layers[me].deltaTime,layers[i].deltaTime);
                if(dt<=0.f)continue;
                if(weight>.001f){
                    float3 step=pressureStep(i,b,velDim,denDim,h,dt,weight,v.xyz);
                    pressure+=step;
                    if(any(step!=0.f))neighbors+=1.f;
                }
                float w=occupancy(NvFlowGlobalReadLinear4f(density,linearSampler,table,p.density,b*denDim,key));
                if(w>0.f){
                    float3 u=NvFlowGlobalReadLinear4f(velocity,linearSampler,table,p.vel,b*velDim,key).xyz;
                    // Pairwise exchange uses symmetric slip and reduced mass
                    // (our own mass cancels when converting impulse to dv).
                    float3 slip=u-v.xyz;
                    float drag=1.f-(1.f-p.blend)*exp(-.35f*length(slip)*dt/h);
                    delta+=w*drag*slip;
                    total+=w;
                }
            }
            // Symmetric weights for both sides of each face. At most one
            // neighbor can accelerate a component in a given direction.
            // Normalize only active contacts so distant layers do not dilute pressure.
            v.xyz+=.68f*delta/total+.32f*pressure/max(1.f,neighbors);
        }
    }
    nextVelocity[index]=v;
#endif
}

