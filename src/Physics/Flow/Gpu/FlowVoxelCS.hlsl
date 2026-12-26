#include "NvFlowShader.hlsli"
struct FlowVoxelParams
{
    float4x4 viewInverse;
    float4x4 projectionInverse;
    float4 minimum;
    float4 maximum;
    float4 cellSize;
    uint4 viewport;
    NvFlowSparseLevelParams level;
    float4 smokeColors[3];
    float4 smokeControls;
    float4 sunTime;
    float4 ramp[6];
    float4 knots[2];
    float4 sunColor;
    uint4 blueNoise[64];
};
[[vk::binding(0,0)]] ConstantBuffer<FlowVoxelParams> params;
[[vk::binding(1,0)]] StructuredBuffer<uint> table;
[[vk::binding(2,0)]] Texture3D<float4> density;
[[vk::binding(3,0)]] Texture2D<float> sceneDepth;
[[vk::binding(4,0)]] Texture2D<float4> sceneColor;
[[vk::binding(5,0)]] RWTexture2D<float4> result;

[[vk::binding(6,0)]] SamplerState linearSampler;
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
float4 thermal(float heat){
    float4 c=params.ramp[0];
    [unroll] for(uint i=1;i<6;i++){
        float low=params.knots[(i-1)/4][(i-1)%4],high=params.knots[i/4][i%4];
        c=lerp(c,params.ramp[i],smoothstep(low,high,heat));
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
float3 smokeColor(float amount)
{
    float t=saturate(amount/params.smokeControls.x)*2;
    return t<1?lerp(params.smokeColors[0].xyz,params.smokeColors[1].xyz,t):lerp(params.smokeColors[1].xyz,params.smokeColors[2].xyz,t-1);
}
[numthreads(8,8,1)]
void main(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    uint2 pixel=dispatchThreadID.xy;
    if(any(pixel>=params.viewport.xy)) return;
    float4 background=sceneColor[pixel];
    result[pixel]=background;
    float2 uv=(float2(pixel)+.5)/float2(params.viewport.xy);
    float3 origin=mul(float4(0,0,0,1),params.viewInverse).xyz;
    float3 direction=normalize(worldPoint(uv,1)-origin);
    float3 safeDirection=float3(abs(direction.x)<1e-8?1e-8:direction.x,
        abs(direction.y)<1e-8?1e-8:direction.y,abs(direction.z)<1e-8?1e-8:direction.z);
    float3 first=(params.minimum.xyz-origin)/safeDirection;
    float3 second=(params.maximum.xyz-origin)/safeDirection;
    float3 nearPoint=min(first,second),farPoint=max(first,second);
    float entry=max(max(nearPoint.x,nearPoint.y),max(nearPoint.z,0));
    float exit=min(min(farPoint.x,farPoint.y),farPoint.z);
    float surface=max(dot(worldPoint(uv,sceneDepth[pixel])-origin,direction),0);
    exit=min(exit,surface);
    if(exit<=entry) return;
    float3 spacing=params.cellSize.xyz;
    if(params.viewport.w>=2)
    {
        bool smoke=params.viewport.w==3;
        float distance=exit-entry;
        float cellWidth=min(spacing.x,min(spacing.y,spacing.z));
        float base=max(cellWidth*.65,distance/params.smokeControls.w);
        float jitter=rayPhase(pixel)*.74;
        float refinement=0;
        float2 previous=0;
        float transmission=1;float3 accumulated=0;
        float3 sun=normalize(params.sunTime.xyz);
        // Short receiver shadow only where scene depth intersects the volume.
        if(smoke && surface<=min(min(farPoint.x,farPoint.y),farPoint.z) && sceneDepth[pixel]<1. && sun.y>0.){
            float3 receiver=origin+surface*direction;
            float optical=0;
            NvFlowGlobalAccessor shadowCache;
            NvFlowGlobalAccessorInit(shadowCache);
            shadowCache.location.w=~int(params.viewport.z);
            [unroll] for(int k=0;k<8;k++){
                float3 cell=(receiver+sun*(.15+.35*k))/spacing;
                optical+=max(0.,NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
                    params.level,cell,int(params.viewport.z),shadowCache).w);
            }
            float visibility=exp(-optical*.35*params.smokeControls.y*params.sunColor.w);
            background.rgb*=lerp(1.,visibility,.52*saturate(dot(params.sunColor.rgb,float3(.21,.72,.07))));
        }
        float phase=.80+.45*pow(saturate(dot(direction,sun)),4.);
        float detail=params.knots[1].z;
        float drift=params.sunTime.w*(smoke?1.25:2.4);
        // Keep the nominal stride through empty space. Refine at sharp temperature
        // and density changes, then relax over adjacent samples. Bound added work.
        // Cache the sparse mapping (including empty bricks), not the density.
        // Keep every original integration interval and the exact sample coordinates.
        NvFlowGlobalAccessor cache;
        NvFlowGlobalAccessorInit(cache);
        // The SDK initializes the location to zero, which is a valid first brick.
        cache.location.w=~int(params.viewport.z);
        float t=entry;
        uint limit=uint(ceil(params.smokeControls.w*1.5))+1;
        for(uint i=0;i<limit && t<exit && transmission>.008;++i)
        {
            float ds=min(base/(1.+.5*refinement),exit-t);
            float3 pos=origin+direction*(t+ds*(.5+jitter));
            t+=ds;
            float3 cellPos=pos/spacing;
            float4 v=NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
                params.level,cellPos,int(params.viewport.z),cache);
            float2 signal=float2(smoke?0.:v.x,saturate(v.w));
            float2 delta=abs(signal-previous);
            refinement=max(.45*refinement,smoothstep(.035,.32,max(delta.x,delta.y)));
            previous=signal;
            if(v.w<.0001)continue;
            if(detail>0){
                float frequency=min(smoke?2.7:3.65,.48/cellWidth);
                float3 q=(pos-float3(0,drift,0))*frequency;
                float3 offset=detailOffset(q,ds*frequency)*detail;
                NvFlowGlobalAccessor localCache=cache;
                float4 fine=NvFlowGlobalAccessorReadLinear4f(density,linearSampler,table,
                    params.level,cellPos+offset,int(params.viewport.z),localCache);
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
                    params.level,cellPos+sun*1.8,int(params.viewport.z),lightCache).w;
                float local=exp(-max(0.,blocker-amount)*params.sunColor.w*params.smokeControls.y*.42);
                radiance=smokeColor(amount)*params.smokeControls.z*(ambient+sunVisibility*local*phase*params.sunColor.rgb*float3(.87,.84,.78));
                extinction=amount*params.smokeControls.y;
            }else{
                float4 c=thermal(v.x);
                float hot=smoothstep(.12,.65,v.x);
                radiance=c.rgb*(params.smokeControls.z/14.75)*lerp(.12+.6*sunVisibility,1.,hot);
                // Increase optical depth inside hot, dense regions only. Preserve
                // the thin boundary and the material opacity control.
                float core=hot*smoothstep(.08,.85,amount);
                float soot=amount/(1.+.16*amount);
                extinction=soot*c.a*params.smokeControls.y*(1.3+1.7*core);
            }
            float alpha=1-exp(-extinction*ds);
            accumulated+=transmission*alpha*radiance;
            transmission*=1-alpha;
        }
        result[pixel]=float4(accumulated+transmission*background.xyz,background.w);
        return;
    }

    int3 cell=int3(floor((origin+direction*(entry+min(spacing.x,min(spacing.y,spacing.z))*1e-4))/spacing));
    int3 advance=int3(sign(direction));
    float3 interval=abs(spacing/safeDirection);
    float3 nextHit=((float3(cell)+step(0.0,direction))*spacing-origin)/safeDirection;
    if(abs(direction.x)<1e-8) nextHit.x=interval.x=1e30;
    if(abs(direction.y)<1e-8) nextHit.y=interval.y=1e30;
    if(abs(direction.z)<1e-8) nextHit.z=interval.z=1e30;
    float3 normal=-direction;
    uint limit=uint(dot(ceil((params.maximum.xyz-params.minimum.xyz)/spacing),float3(1,1,1)))+6;
    for(uint i=0;i<limit && entry<exit;++i)
    {
        float boundary=min(nextHit.x,min(nextHit.y,nextHit.z));
        int4 real=NvFlowGlobalVirtualToReal(table,params.level,int4(cell,int(params.viewport.z)));
        float4 value=real.w!=0?density.Load(int4(real.xyz,0)):float4(0,0,0,0);
        if(min(boundary,exit)>entry+1e-7 && (value.w>.02 || value.x>.10))
        {
            float heat=1-exp(-max(value.x,0)*.35);
            float3 color=lerp(float3(.22,.22,.22),fireColor(heat),smoothstep(0,.25,heat));
            if(params.viewport.w==1) color=smokeColor(value.w)*params.smokeControls.z;
            float lighting=.55+.45*max(dot(normal,normalize(float3(.4,.8,.6))),0);
            result[pixel]=float4(color*lighting,1);
            return;
        }
        entry=boundary;
        if(nextHit.x<=boundary) {cell.x+=advance.x;nextHit.x+=interval.x;normal=float3(-advance.x,0,0);}
        if(nextHit.y<=boundary) {cell.y+=advance.y;nextHit.y+=interval.y;normal=float3(0,-advance.y,0);}
        if(nextHit.z<=boundary) {cell.z+=advance.z;nextHit.z+=interval.z;normal=float3(0,0,-advance.z);}
    }
}
