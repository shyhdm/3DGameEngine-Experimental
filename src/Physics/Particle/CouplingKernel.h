// Pair impulses on immutable post-PhysX snapshots. The coarse phase owns
// the spatial hash, so a fine sample never scans an entire fine cloud.
struct Sample {float4 p,v,start;};
struct Result {float4 dp,dv;float load,volume;};
struct Params {
    Sample* samples;
    Result* results;
    int* heads;
    int4* links;
    unsigned* status;
    unsigned* bounds;
    int* cache;
    int slots,count,coarse,buckets,solidCoarse;
    int base,query,queries,kind; // mixed=0, fluid pair=1, granular pair=2
    float fluid,grain,dt,gx,gy,gz,coefficient;
};
static_assert(sizeof(Params)==120 && sizeof(Sample)==48 && sizeof(Result)==48,"coupling ABI");
__device__ float3 xyz(float4 p){return make_float3(p.x,p.y,p.z);}
__device__ float3 add(float3 a,float3 b,float t=1){return make_float3(a.x+t*b.x,a.y+t*b.y,a.z+t*b.z);}
__device__ float3 mul(float3 a,float t){return make_float3(a.x*t,a.y*t,a.z*t);}
__device__ float dot3(float3 a,float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
__device__ float sat(float x){return fminf(1.f,fmaxf(0.f,x));}
__device__ void accumulate(float4* a,float3 b,float t){
    atomicAdd(&a->x,b.x*t);atomicAdd(&a->y,b.y*t);atomicAdd(&a->z,b.z*t);
}
__device__ int3 cell(float3 x,float h){
    return make_int3(__float2int_rd(x.x/h),__float2int_rd(x.y/h),__float2int_rd(x.z/h));
}
__device__ unsigned hashCell(int3 k,int buckets){
    return (unsigned(k.x)*73856093u ^ unsigned(k.y)*19349663u ^ unsigned(k.z)*83492791u)&(buckets-1);
}
__device__ float support(Params q){return q.fluid+q.grain+q.fluid*1.5f;}
// Positive and negative coordinates in unsigned sortable order.
__device__ unsigned ordered(float x){
    unsigned u=__float_as_uint(x);
    return (u>>31)?~u:(u^0x80000000u);
}
__device__ float upper(unsigned u){
    return __uint_as_float((u>>31)?(u^0x80000000u):~u);
}
// Store midpoints of equal time intervals. Extremely long sweeps
// enlarge the conservative bound instead of discarding any interval.
__device__ float width(Params q){return 2.75f*fmaxf(q.fluid,q.grain);}
__device__ float span(float3 d){return fmaxf(fabsf(d.x),fmaxf(fabsf(d.y),fabsf(d.z)));}
__device__ int parts(float travel,float radius){return min(16,max(1,__float2int_ru(travel/(1.5f*radius))));}
extern "C" __global__ void indexCoarse(Params q){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.coarse||q.status[1])return;
    i+=q.base;
    const Sample& a=q.samples[i];
    auto d=add(xyz(a.p),xyz(a.start),-1);
    float travel=span(d);
    int count=parts(travel,q.fluid);
    atomicMax(q.bounds,__float_as_uint(travel/count));
    for(int part=0;part<count;++part){
        auto m=add(xyz(a.start),d,(part+.5f)/count);
        auto k=cell(m,width(q));
        // Up to 16,000,000 slots. The low 24 bits hold next+1,
        // the high nibble above them stores interval count minus one.
        int slot=16*i+part;
        int prev=atomicExch(q.heads+hashCell(k,q.buckets),slot);
        q.links[slot]=make_int4(k.x,k.y,k.z,(prev+1)|((count-1)<<24));
    }
}
// Diagonal mass scaling keeps a grain touched by many fluid samples from
// receiving a full collision impulse per neighbour. Each pair uses ONE
// common factor in both directions, including for the pressure term.
__device__ bool pairStep(Params q,int f,int s,bool apply,int part=-1,int count=1){
    const Sample& a=q.samples[f];const Sample& b=q.samples[s];
    float3 x=add(xyz(a.p),xyz(b.p),-1);
    float3 x0=add(xyz(a.start),xyz(b.start),-1);
    float3 dx=add(x,x0,-1);
    float t=sat(-dot3(x0,dx)/fmaxf(1.e-18f,dot3(dx,dx)));
    // Only the interval containing the exact closest time owns this
    // interaction. Always evaluate the original full relative sweep.
    if(part>=0){
        if(min(int(t*count),count-1)!=part)return false;
    }
    float3 closest=add(x0,dx,t);
    float h=support(q),r=q.fluid+q.grain;
    float d2=dot3(closest,closest);
    if(d2>=h*h)return false;
    float dist=sqrtf(d2);
    if(q.kind==2&&dist>r)return false;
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
        return true;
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
    return true;
}
extern "C" __global__ void exchangePairs(Params q,int apply){
    int thread=blockIdx.x*blockDim.x+threadIdx.x;
    int lane=thread&7,i=thread>>3;
    if(i>=q.queries||q.status[1])return;
    int row=i;
    i+=q.query;
    // Overflow repeats the exact search without truncating contacts.
    if(apply&&q.slots){
        int count=q.cache[row];
        if(count<q.slots){
            for(int a=lane+1;a<=count;a+=8){
                int j=q.cache[row+a*q.queries];
                pairStep(q,q.solidCoarse?i:j,q.solidCoarse?j:i,true);
            }
            return;
        }
    }
    if(!apply&&q.slots&&!lane)q.cache[row]=0;
    // Every swept contact lies within support of the fine segment.
    // A coarse midpoint can be at most half its travel farther away.
    Sample a=q.samples[i];
    float r=q.kind==2?q.fluid+q.grain:support(q);
    __syncwarp(0xffu<<(threadIdx.x&24));
    auto visit=[&](int j,int part,int count){
        if(pairStep(q,q.solidCoarse?i:j,q.solidCoarse?j:i,apply!=0,part,count)&&!apply&&q.slots){
            int found=1+atomicAdd(q.cache+row,1);
            if(found<q.slots)q.cache[row+found*q.queries]=j;
        }
    };
    const unsigned* bounds=q.bounds;
    float reach=r+.5f*__uint_as_float(bounds[0]);
    auto interval=[&](float x,float y,int axis,float& lo,float& hi){
        float pad=reach+2.e-6f*fmaxf(1.f,fmaxf(reach,fmaxf(fabsf(x),fabsf(y))));
        lo=fminf(x,y)-pad;hi=fmaxf(x,y)+pad;
        return lo<=upper(bounds[axis])&&hi>=-upper(bounds[axis+1]);
    };
    float3 lo,hi;
    if(!interval(a.p.x,a.start.x,1,lo.x,hi.x)||!interval(a.p.y,a.start.y,3,lo.y,hi.y)||
       !interval(a.p.z,a.start.z,5,lo.z,hi.z))return;
    float h=width(q);
    int3 l=cell(lo,h),u=cell(hi,h);
    if((1.+u.x-l.x)*(1.+u.y-l.y)*(1.+u.z-l.z)>q.coarse){
        for(int j=q.base+lane;j<q.base+q.coarse;j+=8)visit(j,-1,1);
    }else{
        int nx=u.x-l.x+1,ny=u.y-l.y+1,nz=u.z-l.z+1;
        for(int id=lane;id<nx*ny*nz;id+=8){
            int x=l.x+id%nx,y=l.y+(id/nx)%ny,z=l.z+id/(nx*ny);
            // Reject cells outside the swept capsule using a sphere
            // enclosing the cell. Short sweeps use the box alone.
            if(nx*ny*nz>64){
                float3 d=add(xyz(a.p),xyz(a.start),-1);
                auto c=make_float3((x+.5f)*h,(y+.5f)*h,(z+.5f)*h);
                auto delta=add(c,xyz(a.start),-1);
                float t=sat(dot3(delta,d)/fmaxf(1.e-18f,dot3(d,d)));
                auto diff=add(delta,d,-t);
                float limit=r+.867f*(h+__uint_as_float(bounds[0]))+
                            4.e-6f*fmaxf(1.f,fmaxf(span(c),span(d)));
                if(dot3(diff,diff)>limit*limit)continue;
            }
            int3 k=make_int3(x,y,z);
            for(int slot=q.heads[hashCell(k,q.buckets)];slot>=0;){
                int4 link=q.links[slot];
                if(link.x==x&&link.y==y&&link.z==z){
                    visit(slot>>4,slot&15,1+(link.w>>24));
                }
                slot=(link.w&0xffffff)-1;
            }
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
__device__ void warpMax(unsigned* dst,unsigned value){
    for(int d=16;d;d>>=1)value=max(value,__shfl_down_sync(0xffffffffu,value,d));
    if((threadIdx.x&31)==0)atomicMax(dst,value);
}
extern "C" __global__ void gatherPhase(Params q,int offset,int count,const float4* p,const float4* v,const float4* start){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    bool active=i<count&&i+offset<q.count;
    Sample a{};
    if(active){
        a={p[i],v[i],start[i]};
        q.samples[i+offset]=a;
        q.results[i+offset]=Result{};
    }
    auto d=add(xyz(a.p),xyz(a.start),-1);
    float travel=sqrtf(dot3(d,d));
    // Reduce across complete warps (the padded tail contributes zero).
    auto b=q.bounds;
    warpMax(b+1,active?ordered(fmaxf(a.p.x,a.start.x)):0);
    warpMax(b+2,active?ordered(-fminf(a.p.x,a.start.x)):0);
    warpMax(b+3,active?ordered(fmaxf(a.p.y,a.start.y)):0);
    warpMax(b+4,active?ordered(-fminf(a.p.y,a.start.y)):0);
    warpMax(b+5,active?ordered(fmaxf(a.p.z,a.start.z)):0);
    warpMax(b+6,active?ordered(-fminf(a.p.z,a.start.z)):0);
    if(active&&(!isfinite(travel)||!isfinite(dot3(xyz(a.v),xyz(a.v)))||!isfinite(a.p.w)||a.p.w<=0||
       !(dot3(xyz(a.p),xyz(a.p))<1.e14f)||!(dot3(xyz(a.start),xyz(a.start))<1.e14f)))
        atomicExch(q.status+1,1u);
}
