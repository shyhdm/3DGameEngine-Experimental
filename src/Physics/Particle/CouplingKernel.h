// Pair impulses on immutable post-PhysX snapshots. The coarse phase owns
// the spatial hash, so a fine sample never scans an entire fine cloud.
struct Sample {float4 p,v,start;};
struct Result {float4 dp,dv;float load,volume;};
struct Params {
    Sample* samples;
    Result* results;
    int* heads;
    int* links;
    unsigned* status;
    int count,coarse,buckets,solidCoarse;
    int base,query,queries,kind; // mixed=0, fluid pair=1, granular pair=2
    float fluid,grain,dt,gx,gy,gz,coefficient;
};
static_assert(sizeof(Params)==104 && sizeof(Sample)==48 && sizeof(Result)==48,"coupling ABI");
__device__ float3 xyz(float4 p){return make_float3(p.x,p.y,p.z);}
__device__ float3 add(float3 a,float3 b,float t=1){return make_float3(a.x+t*b.x,a.y+t*b.y,a.z+t*b.z);}
__device__ float3 mul(float3 a,float t){return make_float3(a.x*t,a.y*t,a.z*t);}
__device__ float dot3(float3 a,float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
__device__ float sat(float x){return fminf(1.f,fmaxf(0.f,x));}
__device__ void accumulate(float4* a,float3 b,float t){
    atomicAdd(&a->x,b.x*t);atomicAdd(&a->y,b.y*t);atomicAdd(&a->z,b.z*t);
}
__device__ float3 mid(const Sample& a){return mul(add(xyz(a.p),xyz(a.start)),.5f);}
__device__ int3 cell(float3 x,float h){
    return make_int3(__float2int_rd(x.x/h),__float2int_rd(x.y/h),__float2int_rd(x.z/h));
}
__device__ unsigned hashCell(int3 k,int buckets){
    return (unsigned(k.x)*73856093u ^ unsigned(k.y)*19349663u ^ unsigned(k.z)*83492791u)&(buckets-1);
}
__device__ float support(Params q){return q.fluid+q.grain+q.fluid*1.5f;}
__device__ float width(Params q){return 3.5f*fmaxf(q.fluid,q.grain)+__uint_as_float(q.status[0]);}
extern "C" __global__ void measure(Params q){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.count)return;
    Sample a=q.samples[i];
    auto d=add(xyz(a.p),xyz(a.start),-1);
    float travel=sqrtf(dot3(d,d));
    if(!isfinite(travel)||!isfinite(dot3(xyz(a.v),xyz(a.v)))||!isfinite(a.p.w)||a.p.w<=0||
       !(dot3(xyz(a.p),xyz(a.p))<1.e14f)||!(dot3(xyz(a.start),xyz(a.start))<1.e14f)){
        atomicExch(q.status+1,1u);return;
    }
    atomicMax(q.status,__float_as_uint(travel));
}
extern "C" __global__ void indexCoarse(Params q){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.coarse||q.status[1])return;
    i+=q.base;
    auto k=cell(mid(q.samples[i]),width(q));
    q.links[i]=atomicExch(q.heads+hashCell(k,q.buckets),i);
}
// Diagonal mass scaling keeps a grain touched by many fluid samples from
// receiving a full collision impulse per neighbour. Each pair uses ONE
// common factor in both directions, including for the pressure term.
__device__ void pairStep(Params q,int f,int s,bool apply){
    const Sample& a=q.samples[f];const Sample& b=q.samples[s];
    float3 x=add(xyz(a.p),xyz(b.p),-1);
    float3 x0=add(xyz(a.start),xyz(b.start),-1);
    float3 dx=add(x,x0,-1);
    float t=sat(-dot3(x0,dx)/fmaxf(1.e-18f,dot3(dx,dx)));
    float3 closest=add(x0,dx,t);
    float h=support(q),r=q.fluid+q.grain;
    float d2=dot3(closest,closest);
    if(d2>=h*h)return;
    float dist=sqrtf(d2);
    if(q.kind==2&&dist>r)return;
    float influence=sat((h-dist)/(h-r));
    float weight=influence*influence;
    float inv=a.p.w+b.p.w;
    float u=a.p.w/inv,v=b.p.w/inv;
    // Fine grains represent a permeable solid phase. Smoothly recover
    // resolved spherical contacts as the grain approaches fluid spacing.
    float resolved=q.kind?1.f:sat((q.grain/q.fluid-.25f)/.5f);
    float z=sat(1.f-dot3(x,x)/(h*h));
    float kernel=.19583518f*z*z*z; // poly6 * (diameter/h)^3 below
    float af=2*q.fluid/h,as=2*q.grain/h;
    float wf=kernel*8.f*af*af*af,ws=kernel*8.f*as*as*as;
    Result& rf=q.results[f];Result& rs=q.results[s];
    if(!apply){
        atomicAdd(&rf.load,u*weight);atomicAdd(&rs.load,v*weight);
        if(!q.kind){atomicAdd(&rf.volume,ws);atomicAdd(&rs.volume,wf);}
        return;
    }
    float scale=weight/fmaxf(1.f,fmaxf(rf.load,rs.load));
    float3 rel=add(xyz(a.v),xyz(b.v),-1);
    float porosity=fmaxf(.2f,1.f-rf.volume);
    float relax=1.f-expf(-q.dt*5.f/(porosity*porosity));
    // Same-phase contacts use viscosity or Coulomb friction, never
    // porous drag or buoyancy. Outer density solves remain native to PBD.
    if(q.kind==1)relax=1.f-expf(-q.dt*q.coefficient/(r*r));
    if(q.kind==2)relax=0.f;
    float3 impulse=mul(rel,-relax);
    if(dist<=r&&resolved>0){
        // Relative segment vs sphere, with the entry normal retained
        // even if the two centres swap sides in a single tick.
        float len2=dot3(dx,dx),b0=dot3(x0,dx),c=dot3(x0,x0)-r*r;
        float entry=c<=0?0:sat((-b0-sqrtf(fmaxf(0.f,b0*b0-len2*c)))/fmaxf(len2,1.e-18f));
        float3 n=add(x0,dx,entry);
        float l=dot3(n,n);
        n=l>1.e-16f?mul(n,rsqrtf(l)):make_float3(0,1,0);
        float depth=fmaxf(0.f,r-dot3(x,n));
        float3 dp=mul(n,resolved*depth*scale/inv);
        accumulate(&rf.dp,dp,1);accumulate(&rs.dp,dp,-1);
        float approach=fminf(0.f,dot3(rel,n));
        float bias=.12f*fminf(depth,q.kind?fminf(q.fluid,q.grain):q.fluid)/q.dt;
        impulse=add(impulse,n,resolved*(-approach*(1-relax)+bias));
        if(q.kind==2){
            auto tangent=add(rel,n,-dot3(rel,n));
            float speed=sqrtf(dot3(tangent,tangent));
            impulse=add(impulse,tangent,-sat(q.coefficient*(bias-approach)/fmaxf(speed,1.e-9f)));
        }
    }
    impulse=mul(impulse,scale/inv);
    // Hydrostatic closure for sub-grid grains only. Partition displaced
    // fluid mass over wet neighbours, limiting transfer by reduced mass.
    float ratio=q.grain/q.fluid;
    float displaced=ratio*ratio*ratio/a.p.w;
    float buoyancy=(1-resolved)*fminf(displaced*wf/fmaxf(1.f,rs.volume),scale/inv);
    impulse=add(impulse,make_float3(q.gx,q.gy,q.gz),q.dt*buoyancy);
    accumulate(&rf.dv,impulse,1);accumulate(&rs.dv,impulse,-1);
}
extern "C" __global__ void exchangePairs(Params q,int apply){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.queries||q.status[1])return;
    i+=q.query;
    float h=width(q);
    int3 key=cell(mid(q.samples[i]),h);
    for(int z=-1;z<=1;z++)for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        int3 k=make_int3(key.x+x,key.y+y,key.z+z);
        for(int j=q.heads[hashCell(k,q.buckets)];j>=q.base&&j<q.base+q.coarse;j=q.links[j]){
            int3 other=cell(mid(q.samples[j]),h);
            if(other.x!=k.x||other.y!=k.y||other.z!=k.z)continue;
            pairStep(q,q.solidCoarse?i:j,q.solidCoarse?j:i,apply!=0);
        }
    }
}
extern "C" __global__ void scatterPhase(Params q,int offset,int count,float4* p,float4* v){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count||i+offset>=q.count||q.status[1])return;
    Result& r=q.results[i+offset];
    auto a=q.samples[i+offset];
    auto x=add(xyz(a.p),xyz(r.dp),a.p.w);
    auto vel=add(xyz(a.v),xyz(r.dv),a.p.w);
    p[i]=make_float4(x.x,x.y,x.z,a.p.w);
    v[i]=make_float4(vel.x,vel.y,vel.z,a.v.w);
}
extern "C" __global__ void gatherPhase(Params q,int offset,int count,const float4* p,const float4* v,const float4* start){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i<count&&i+offset<q.count)q.samples[i+offset]={p[i],v[i],start[i]};
}
