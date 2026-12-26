#include "NvFlowShader.hlsli"
// Match the FlowExchange constant and layer buffers.
struct Params {
    NvFlowSparseLevelParams vel;
    NvFlowSparseLevelParams density;
    uint layers;
    float blend;
    uint2 pad;
};
struct Probe { float4 positionArea, normalDrag, velocityLift, a, b, c; };
struct Wrench { float4 force; };
[[vk::binding(0,0)]] ConstantBuffer<Params> p;
[[vk::binding(1,0)]] StructuredBuffer<uint> table;
#ifdef BOUNDARY
[[vk::binding(2,0)]] [[vk::image_format("rgba16f")]] RWTexture3D<float4> field;
[[vk::binding(3,0)]] StructuredBuffer<NvFlowSparseLayerParams> layers;
[[vk::binding(4,0)]] StructuredBuffer<Probe> probes;
float edgeDistance2(float3 a,float3 b,float3 x){
    float3 d=b-a;
    float3 r=x-a-d*saturate(dot(x-a,d)/max(dot(d,d),1.e-20f));
    return dot(r,r);
}
float distance2(Probe t,float3 x){
    float3 a=t.a.xyz,b=t.b.xyz,c=t.c.xyz,n=t.normalDrag.xyz;
    float height=dot(n,x-a);
    if(dot(cross(b-a,x-a),n)>=0 && dot(cross(c-b,x-b),n)>=0 && dot(cross(a-c,x-c),n)>=0)
        return height*height;
    return min(edgeDistance2(a,b,x),min(edgeDistance2(b,c,x),edgeDistance2(c,a,x)));
}
// One owner per velocity cell, including ghost copies. No scatter races at folds.
[numthreads(128,1,1)]
void main(uint3 id:SV_DispatchThreadID){
    // Aligned particle-only domains have one writer per occupied cell.
    // No full-grid traversal, no atomics. Update ghost copies as usual.
    if(p.pad.y==0){
        if(id.x>=p.pad.x)return;
        Probe q=probes[id.x];
        float3 size=float3(p.vel.blockDimLessOne+1);
        uint copies=0;
        for(uint j=0;j<p.layers;j++){
            NvFlowSparseLayerParams l=layers[j];
            if(!l.numLocations)continue;
            int3 b=int3(floor(q.positionArea.xyz*l.blockSizeWorldInv));
            if(NvFlowLocationToBlockIdx(table,p.vel,int4(b,l.layerAndLevel))!=~0u)copies++;
        }
        if(!copies)return;
        for(uint k=0;k<p.layers;k++){
            NvFlowSparseLayerParams l=layers[k];
            if(!l.numLocations)continue;
            float3 b=q.positionArea.xyz*l.blockSizeWorldInv;
            int3 owner=int3(floor(b));
            uint block=NvFlowLocationToBlockIdx(table,p.vel,int4(owner,l.layerAndLevel));
            if(block==~0u)continue;
            int3 cell=int3(floor(frac(b)*size));
            int3 pos=NvFlowSingleVirtualToReal(table,p.vel,block,cell).xyz;
            float4 current=field[pos];
            float3 h=l.blockSizeWorld/size;
            float3 dv=float3(q.a.w,q.b.w,q.c.w)/(copies*1.204f*h.x*h.y*h.z);
            current.xyz+=dv*min(1.f,8.f/max(.001f,length(dv)));
            NvFlowLocalWrite4f(field,table,p.vel,block,cell,current);
        }
        return;
    }
    if(id.x>=p.vel.threadsPerBlock||id.y>=p.vel.numLocations)return;
    uint me=NvFlowGetLayerParamIdx(table,p.vel,id.y);
    int4 loc;
    if(me>=p.layers||!NvFlowBlockIdxToLocation(table,p.vel,id.y,loc))return;
    int3 t=NvFlowComputeThreadIdx(p.vel,id.x);
    float3 dim=float3(p.vel.blockDimLessOne+1);
    float3 h=layers[me].blockSizeWorld/dim;
    float3 x=(float3(loc.xyz)*dim+float3(t)+.5f)*h;
    float best=h.x*h.x*.81f;
    float3 reaction=0;
    uint hit=0xffffffffu;
    uint j=p.pad.x;
    while(j<p.pad.y){
        Probe node=probes[j];
        float3 gap=max(0,max(node.a.xyz-x,x-node.b.xyz));
        if(any(gap>=h)){j=asuint(node.c.w);continue;}
        for(uint k=asuint(node.a.w);k<asuint(node.b.w);++k){
            Probe tri=probes[k];
            if(tri.positionArea.w<=0)continue;
            if(tri.normalDrag.w<0){
                // Gather the transpose of trilinear deposition. Each cell has
                // one writer even when a folded sheet contributes many faces.
                float3 w=saturate(1-abs(x-tri.positionArea.xyz)/h);
                float weight=w.x*w.y*w.z;
                if(weight>0){
                    int3 owner=int3(floor(tri.positionArea.xyz*layers[me].blockSizeWorldInv));
                    if(any(owner!=loc.xyz)&&NvFlowLocationToBlockIdx(table,p.vel,int4(owner,loc.w))==~0u)continue;
                    uint copies=1;
                    for(uint z=0;z<p.layers;z++){
                        if(z==me||!layers[z].numLocations)continue;
                        int3 block=int3(floor(tri.positionArea.xyz*layers[z].blockSizeWorldInv));
                        if(NvFlowLocationToBlockIdx(table,p.vel,int4(block,layers[z].layerAndLevel))!=~0u)copies++;
                    }
                    reaction+=float3(tri.a.w,tri.b.w,tri.c.w)*(weight/copies);
                }
                continue;
            }
            float d=distance2(tri,x);
            if(d<best){best=d;hit=k;}
        }
        ++j;
    }
    if(hit==0xffffffffu&&!any(reaction))return;
    int4 r=NvFlowSingleVirtualToReal(table,p.vel,id.y,t);
    float4 v=field[r.xyz];
    float3 dv=reaction/(1.204f*h.x*h.y*h.z);
    // Limit unresolved kicks in sub-cell folds.
    v.xyz+=dv*min(1.f,8.f/max(.001f,length(dv)));
    if(hit==0xffffffffu){NvFlowLocalWrite4f(field,table,p.vel,id.y,t,v);return;}
    Probe wall=probes[hit];
    float3 slip=wall.velocityLift.xyz-v.xyz;
    float3 n=wall.normalDrag.xyz;
    float3 normal=n*dot(n,slip);
    float coverage=1-smoothstep(.45f,.9f,sqrt(best)/h.x);
    v.xyz+=coverage*(normal+.18f*(slip-normal));
    NvFlowLocalWrite4f(field,table,p.vel,id.y,t,v);
}


#else
[[vk::binding(2,0)]] Texture3D<float4> velocity;
[[vk::binding(3,0)]] Texture3D<float4> density;
[[vk::binding(4,0)]] StructuredBuffer<NvFlowSparseLayerParams> layers;
[[vk::binding(5,0)]] StructuredBuffer<Probe> probes;
[[vk::binding(6,0)]] SamplerState linearSampler;
[[vk::binding(7,0)]] RWStructuredBuffer<Wrench> result;

// Dynamic pressure on the incident side. Resolve the normal pressure into
// streamwise drag and transverse lift before applying fabric coefficients.
float3 incident(Probe q,float3 n){
    float3 vd=float3(p.vel.blockDimLessOne+1),dd=float3(p.density.blockDimLessOne+1);
    float3 weighted=0;
    float sum=0;
    for(uint i=0;i<p.layers;++i){
        NvFlowSparseLayerParams l=layers[i];
        if(!l.numLocations)continue;
        float3 b=q.positionArea.xyz*l.blockSizeWorldInv+n*1.5f/vd;
        if(any(b<float3(l.locationMin.xyz))||any(b>=float3(l.locationMax.xyz)+1))continue;
        float4 d=NvFlowGlobalReadLinear4f(density,linearSampler,table,p.density,b*dd,l.layerAndLevel);
        float w=saturate(4*max(max(d.x,d.y),d.w));
        if(w>0){
            weighted+=w*NvFlowGlobalReadLinear4f(velocity,linearSampler,table,p.vel,b*vd,l.layerAndLevel).xyz;
            sum+=w;
        }
    }
    if(sum<=0)return 0;
    float3 rel=weighted/sum-q.velocityLift.xyz;
    float speed=length(rel);
    if(speed<.001f)return 0;
    float3 u=rel/speed;
    float cosine=-dot(u,n);
    if(cosine<=0)return 0;
    float dynamicPressure=.6125f*min(speed*speed,10000.f)*saturate(sum);
    float3 pressure=-n*(dynamicPressure*q.positionArea.w*cosine*cosine);
    float3 drag=u*dot(pressure,u);
    return drag*q.normalDrag.w+(pressure-drag)*q.velocityLift.w;
}
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint index=64*(group.x+65535u*group.y)+lane;
    uint count,strideBytes;result.GetDimensions(count,strideBytes);
    if(index>=count)return;
    Probe q=probes[index];
    float3 n=q.normalDrag.xyz;
    if(q.normalDrag.w>=0){
        result[index].force=float4(incident(q,n)+incident(q,-n),0);
        return;
    }
    // Read the same trilinear stencil used for impulse deposition. A sparse
    // layer contributes only if it owns the triangle center, even in clear air.
    float3 air=0;
    uint countLayers=0;
    for(uint i=0;i<p.layers;++i){
        NvFlowSparseLayerParams l=layers[i];
        if(!l.numLocations)continue;
        float3 b=q.positionArea.xyz*l.blockSizeWorldInv;
        int4 loc=int4(int3(floor(b)),l.layerAndLevel);
        if(NvFlowLocationToBlockIdx(table,p.vel,loc)==~0u)continue;
        air+=NvFlowGlobalReadLinear4f(velocity,linearSampler,table,p.vel,b*float3(p.vel.blockDimLessOne+1),l.layerAndLevel).xyz;
        countLayers++;
    }
    // Inactive bricks have no air reservoir for particle exchange.
    float valid=q.normalDrag.w < -1.5f && countLayers==0 ? 0 : q.positionArea.w;
    result[index].force=float4(air/max(1u,countLayers),valid);
}

#endif
