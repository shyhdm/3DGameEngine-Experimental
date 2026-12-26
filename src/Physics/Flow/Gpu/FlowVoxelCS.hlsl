#include "NvFlowShader.hlsli"
struct Medium {
    float4 minimum,maximum,cellSize;
    uint4 viewport;
    float4 smokeColors[3];
    float4 smokeControls;
    float4 sunTime;
    float4 ramp[6];
    float4 knots[2];
    float4 sunColor,source;
};
struct FlowVoxelParams
{
    float4x4 viewInverse;
    float4x4 projectionInverse;
    uint4 viewport;
    NvFlowSparseLevelParams level;
    uint4 blueNoise[64];
    Medium hot[2];
};
[[vk::binding(0,0)]] ConstantBuffer<FlowVoxelParams> params;
[[vk::binding(1,0)]] StructuredBuffer<uint> table;
[[vk::binding(2,0)]] Texture3D<float4> density;
[[vk::binding(3,0)]] Texture2D<float> sceneDepth;
[[vk::binding(4,0)]] Texture2D<float4> sceneColor;
[[vk::binding(5,0)]] RWTexture2D<float4> result;

[[vk::binding(6,0)]] SamplerState linearSampler;
[[vk::binding(7,0)]] StructuredBuffer<Medium> media;
Medium layerAt(uint i){
    if(params.viewport.z<=2)return params.hot[i];
    return media[i];
}
float3 worldPoint(float2 uv, float depth)
{
    float4 p = mul(float4(2.0 * uv.x - 1.0, 1.0 - 2.0 * uv.y, depth, 1.0), params.projectionInverse);
    p = mul(p, params.viewInverse);
    return p.xyz / p.w;
}
float3 fireColor(float heat)
{
    float3 low = lerp(float3(1,.035,.005),float3(1,.32,.015),smoothstep(.05,.4,heat));
    float3 high = lerp(float3(1,.92,.32),float3(1,1,.92),smoothstep(.7,1,heat));
    return lerp(low,high,smoothstep(.35,.78,heat));
}
float4 thermal(Medium m,float heat){
    float4 c=m.ramp[0];
    [unroll] for(uint i=1;i<6;i++){
        float low=m.knots[(i-1)/4][(i-1)%4],high=m.knots[i/4][i%4];
        c=lerp(c,m.ramp[i],smoothstep(low,high,heat));
    }
    return c;
}
// Screen-locked ranks avoid temporal crawling without requiring history buffers.
float rayPhase(uint2 pixel)
{
    uint index=(pixel.x&31u)+32u*(pixel.y&31u);
    uint packed=params.blueNoise[index>>4][(index>>2)&3u];
    return (float((packed>>((index&3u)*8u))&255u)+.5)/256.-.5;
}
// A full integer lattice hash, no wrapped noise texture or sinusoidal bands.
float3 corner(uint h)
{
    h^=h>>16; h*=0x7feb352du; h^=h>>15; h*=0x846ca68bu; h^=h>>16;
    return float3(uint3(h,h>>10,h>>20)&1023u)*(2./1023.)-1.;
}
float3 noise3D(float3 p)
{
    uint3 c=asuint(int3(floor(p)));
    float3 f=frac(p);
    f=f*f*(3.-2.*f);
    const uint x=0x8da6b343u,y=0xd8163841u,z=0xcb1ab31fu;
    uint h=c.x*x+c.y*y+c.z*z;
    float3 a=lerp(lerp(corner(h),corner(h+x),f.x),lerp(corner(h+y),corner(h+y+x),f.x),f.y);
    float3 b=lerp(lerp(corner(h+z),corner(h+z+x),f.x),lerp(corner(h+z+y),corner(h+z+y+x),f.x),f.y);
    return lerp(a,b,f.z);
}
float3 detailOffset(float3 q,float footprint)
{
    float3 a=noise3D(q);
    float3 r=mul(float3x3(.36,.48,-.8,-.8,.6,0,.48,.64,.6),q);
    float3 b=noise3D(r*2.17+.55*a);
    return 1.4*a+.64*b*(1.-smoothstep(.32,.85,footprint*2.17));
}
float3 smokeColor(Medium m,float amount)
{
    float t=saturate(amount/m.smokeControls.x)*2;
    return t<1?lerp(m.smokeColors[0].xyz,m.smokeColors[1].xyz,t):lerp(m.smokeColors[1].xyz,m.smokeColors[2].xyz,t-1);
}

float2 intersectMedium(Medium m,float3 origin,float3 safeDirection){
    float3 first=(m.minimum.xyz-origin)/safeDirection;
    float3 second=(m.maximum.xyz-origin)/safeDirection;
    float3 nearPoint=min(first,second),farPoint=max(first,second);
    float entry=max(max(nearPoint.x,nearPoint.y),max(nearPoint.z,0));
    float exit=min(min(farPoint.x,farPoint.y),farPoint.z);
    return float2(entry,exit);
}
// Voxel debugging uses the closest occupied cell as the opaque ray endpoint.
float voxelHit(Medium m,float3 origin,float3 direction,float3 safeDirection,float entry,float exit,inout float3 shade){
    float3 spacing=m.cellSize.xyz;
    int3 cell=int3(floor((origin+direction*(entry+min(spacing.x,min(spacing.y,spacing.z))*1e-4))/spacing));
    int3 advance=int3(sign(direction));
    float3 interval=abs(spacing/safeDirection);
    float3 nextHit=((float3(cell)+step(0.0,direction))*spacing-origin)/safeDirection;
    if(abs(direction.x)<1e-8) nextHit.x=interval.x=1e30;
    if(abs(direction.y)<1e-8) nextHit.y=interval.y=1e30;
    if(abs(direction.z)<1e-8) nextHit.z=interval.z=1e30;
    float3 normal=-direction;
    uint limit=uint(dot(ceil((m.maximum.xyz-m.minimum.xyz)/spacing),float3(1,1,1)))+6;
    for(uint i=0;i<limit && entry<exit;++i)
    {
        float boundary=min(nextHit.x,min(nextHit.y,nextHit.z));
        int4 real=NvFlowGlobalVirtualToReal(table,params.level,int4(cell,int(m.viewport.z)));
        float4 value=real.w!=0?density.Load(int4(real.xyz,0)):float4(0,0,0,0);
        if(min(boundary,exit)>entry+1e-7 && (value.w>.02 || value.x>.10))
        {
            float heat=1-exp(-max(value.x,0)*.35);
            float3 color=lerp(float3(.22,.22,.22),fireColor(heat),smoothstep(0,.25,heat));
            if(m.viewport.w==1) color=smokeColor(m,value.w)*m.smokeControls.z;
            float lighting=.55+.45*max(dot(normal,normalize(float3(.4,.8,.6))),0);
            shade=color*lighting;
            return entry;
        }
        entry=boundary;
        if(nextHit.x<=boundary) {cell.x+=advance.x;nextHit.x+=interval.x;normal=float3(-advance.x,0,0);}
        if(nextHit.y<=boundary) {cell.y+=advance.y;nextHit.y+=interval.y;normal=float3(0,-advance.y,0);}
        if(nextHit.z<=boundary) {cell.z+=advance.z;nextHit.z+=interval.z;normal=float3(0,0,-advance.z);}
    }
    return 1e30;
}

// Return emission per unit length and extinction, before applying Beer-Lambert.
float4 sampleMedium(Medium m,float3 pos,float3 direction,float ds,inout float2 signal,inout NvFlowGlobalAccessor cache){
    float3 spacing=m.cellSize.xyz;
    float cellWidth=min(spacing.x,min(spacing.y,spacing.z));
    bool smoke=m.viewport.w==3;
    float3 sun=normalize(m.sunTime.xyz);
    float phase=.80+.45*pow(saturate(dot(direction,sun)),4.);
    float detail=m.knots[1].z;
    float drift=m.sunTime.w*(smoke?1.25:2.4);
    float3 cellPos=pos/spacing;
    float4 v=NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
        params.level,cellPos,int(m.viewport.z),cache);
    signal+=float2(smoke?0.:v.x,saturate(v.w));
    [branch] if(v.w<.0001)return 0;
    if(detail>0){
        float frequency=min(smoke?2.7:3.65,.48/cellWidth);
        float3 q=(pos-float3(0,drift,0))*frequency;
        float3 offset=detailOffset(q,ds*frequency)*detail;
        NvFlowGlobalAccessor detailCache=cache;
        float4 fine=NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
            params.level,cellPos+offset,int(m.viewport.z),detailCache);
        v=lerp(v,fine,.85);
        v.w*=max(.1,1.+.38*offset.x);
        if(!smoke)v.x*=max(.5,1.+.16*offset.y);
    }
    float amount=max(v.w,0.);
    float sunVisibility=saturate(v.z);
    float3 radiance;
    float extinction;
    if(smoke){
        float3 ambient=float3(.055,.069,.095);
        // Resolve near-field occlusion across one short step in the perturbed density.
        NvFlowGlobalAccessor lightCache=cache;
        float blocker=NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
            params.level,cellPos+sun*1.8,int(m.viewport.z),lightCache).w;
        float local=exp(-max(0.,blocker-amount)*m.sunColor.w*m.smokeControls.y*.42);
        radiance=smokeColor(m,amount)*m.smokeControls.z*(ambient+sunVisibility*local*phase*m.sunColor.rgb*float3(.87,.84,.78));
        extinction=amount*m.smokeControls.y;
    }else{
        float4 c=thermal(m,v.x);
        float hot=smoothstep(.12,.65,v.x);
        radiance=c.rgb*(m.smokeControls.z/14.75)*lerp(.12+.6*sunVisibility,1.,hot);
        // Increase optical depth inside hot, dense regions only. Preserve
        // the thin boundary and the material opacity control.
        float core=hot*smoothstep(.08,.85,amount);
        float soot=amount/(1.+.16*amount);
        extinction=soot*c.a*m.smokeControls.y*(1.3+1.7*core);
    }
    return float4(extinction*radiance,extinction);
}
[numthreads(8,8,1)]
void main(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    uint2 pixel=dispatchThreadID.xy;
    if(any(pixel>=params.viewport.xy)) return;
    float4 background=sceneColor[pixel];
    // The rear pass integrates [water, opaque]. The ordinary pass
    // later integrates [camera, water] against the composited water color.
    float nearWater=max(0.,-background.w);
    if(nearWater>0.)background.w=1.;
    result[pixel]=background;
    float2 uv=(float2(pixel)+.5)/float2(params.viewport.xy);
    float3 origin=mul(float4(0,0,0,1),params.viewInverse).xyz;
    float3 direction=normalize(worldPoint(uv,1)-origin);
    float3 safeDirection=float3(abs(direction.x)<1e-8?1e-8:direction.x,
        abs(direction.y)<1e-8?1e-8:direction.y,abs(direction.z)<1e-8?1e-8:direction.z);
    float surface=max(dot(worldPoint(uv,sceneDepth[pixel])-origin,direction),0);
    float stop=surface,start=1e30,end=0;
    uint count=params.viewport.z;
    uint budget=0,intersections=0,solo=0;
    float3 opaque=background.rgb;
    float spill=0;
    for(uint j=0;j<count;++j){
        Medium m=layerAt(j);
        float2 span=intersectMedium(m,origin,safeDirection);
        if(m.knots[1].w>0&&sceneDepth[pixel]<1.){
            float3 delta=(origin+surface*direction-m.source.xyz)/m.source.w;
            float r2=dot(delta,delta);
            spill+=m.knots[1].w*(1.-smoothstep(1.,16.,r2))/(1.+r2);
        }
        span.x=max(span.x,nearWater);
        if(span.x>=min(surface,span.y))continue;
        if(m.viewport.w<2){
            stop=min(stop,voxelHit(m,origin,direction,safeDirection,span.x,min(stop,span.y),opaque));
            continue;
        }
        ++intersections;solo=j;
        start=min(start,span.x);
        end=max(end,min(surface,span.y));
        budget+=uint(ceil(1.5*m.smokeControls.w))+3;
        float3 spacing=m.cellSize.xyz;
        bool smoke=m.viewport.w==3;
        float3 sun=normalize(m.sunTime.xyz);
        // Short receiver shadow only where scene depth intersects the volume.
        if(smoke && surface<=span.y && sceneDepth[pixel]<1. && sun.y>0.){
            float3 receiver=origin+surface*direction;
            float optical=0;
            NvFlowGlobalAccessor shadowCache;
            NvFlowGlobalAccessorInit(shadowCache);
            shadowCache.location.w=~int(m.viewport.z);
            [unroll] for(int k=0;k<8;k++){
                float3 cell=(receiver+sun*(.15+.35*k))/spacing;
                optical+=max(0.,NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
                    params.level,cell,int(m.viewport.z),shadowCache).w);
            }
            float visibility=exp(-optical*.35*m.smokeControls.y*m.sunColor.w);
            background.rgb*=lerp(1.,visibility,.52*saturate(dot(m.sunColor.rgb,float3(.21,.72,.07))));
        }
    }
    if(stop<surface)background.rgb=opaque;
    else background.rgb*=1.+float3(3.2,.65,.08)*spill;
    end=min(stop,end);
    float transmission=1,t=start;
    float3 accumulated=0;
    float jitter=rayPhase(pixel)*.74;
    float refinement=0;
    float2 previous=0;
    // Keep two hot brick mappings per ray. Additional media can evict
    // either mapping safely because the key includes the packed layer id.
    NvFlowGlobalAccessor even,odd;
    NvFlowGlobalAccessorInit(even);NvFlowGlobalAccessorInit(odd);
    even.location.w=odd.location.w=-1;
    // A ray crossing a single volume need not walk the layer list at
    // every sample. Keep exactly the same intervals and optical model.
    if(intersections==1&&start<end){
        Medium m=layerAt(solo);
        float width=min(m.cellSize.x,min(m.cellSize.y,m.cellSize.z));
        float base=max(.65*width,(end-start)/m.smokeControls.w);
        while(t<end&&transmission>.008&&budget>0){
            --budget;
            float ds=min(base/(1.+.5*refinement),end-t);
            float3 pos=origin+direction*(t+ds*(.5+jitter));
            float2 signal=0;
            float4 sum=sampleMedium(m,pos,direction,ds,signal,even);
            float2 delta=abs(signal-previous);
            refinement=max(.45*refinement,smoothstep(.035,.32,max(delta.x,delta.y)));
            previous=signal;
            float alpha=1.-exp(-sum.w*ds);
            accumulated+=transmission*alpha*sum.rgb/max(1e-10,sum.w);
            transmission*=1.-alpha;
            t+=ds;
        }
        result[pixel]=float4(accumulated+transmission*background.rgb,background.w);
        return;
    }
    // Split only at layer boundaries. Skip gaps, use the finest requested
    // stride among the media actually present in this segment.
    for(uint segment=0;segment<2*count+1&&t<end&&transmission>.008;++segment){
        float boundary=end,base=1e30;
        uint first=count,last=0;
        for(uint j=0;j<count;++j){
            Medium m=layerAt(j);
            if(m.viewport.w<2)continue;
            float2 span=intersectMedium(m,origin,safeDirection);
            span.y=min(span.y,stop);
            if(span.y<=t||span.y<=span.x)continue;
            if(span.x>t){boundary=min(boundary,span.x);continue;}
            first=min(first,j);last=j+1;
            boundary=min(boundary,span.y);
            float cell=min(m.cellSize.x,min(m.cellSize.y,m.cellSize.z));
            base=min(base,max(.65*cell,(span.y-span.x)/m.smokeControls.w));
        }
        if(base>=1e29){t=boundary;continue;}
        while(t<boundary&&transmission>.008&&budget>0){
            --budget;
            float ds=min(base/(1.+.5*refinement),boundary-t);
            float3 pos=origin+direction*(t+ds*(.5+jitter));
            float4 sum=0;
            float2 signal=0;
            // No dynamic material indexing or cache ping-pong on the hot path.
            [branch] if(count==2){
                if(all(pos>=params.hot[0].minimum.xyz)&&all(pos<=params.hot[0].maximum.xyz))
                    sum=sampleMedium(params.hot[0],pos,direction,ds,signal,even);
                if(all(pos>=params.hot[1].minimum.xyz)&&all(pos<=params.hot[1].maximum.xyz))
                    sum+=sampleMedium(params.hot[1],pos,direction,ds,signal,odd);
            }else{
                for(uint j=first;j<last;++j){
                    Medium m=layerAt(j);
                    if(m.viewport.w<2||any(pos<m.minimum.xyz)||any(pos>m.maximum.xyz))continue;
                    NvFlowGlobalAccessor cache;
                    if(j&1)cache=odd;else cache=even;
                    sum+=sampleMedium(m,pos,direction,ds,signal,cache);
                    if(j&1)odd=cache;else even=cache;
                }
            }
            float2 delta=abs(signal-previous);
            refinement=max(.45*refinement,smoothstep(.035,.32,max(delta.x,delta.y)));
            previous=signal;
            float alpha=1.-exp(-sum.w*ds);
            accumulated+=transmission*alpha*sum.rgb/max(1e-10,sum.w);
            transmission*=1.-alpha;
            t+=ds;
        }
        t=boundary;
    }
    result[pixel]=float4(accumulated+transmission*background.rgb,background.w);
}
