// Pair impulses on immutable post-PhysX snapshots. The coarse phase owns
// the spatial hash, so a fine sample never scans an entire fine cloud.
struct Sample {float4 p,v,start;};
struct Result {float4 dp,dv;float load,volume;};
struct Params {
    Sample* samples;
    Result* results;
    int2* heads;
    int4* links;
    unsigned* status;
    unsigned* bounds;
    int* cache;
    int* pages;
    int pageCount,slots,count,coarse,buckets,solidCoarse;
    int base,query,queries,kind; // mixed=0, fluid pair=1, granular pair=2
    float fluid,grain,dt,gx,gy,gz,coefficient;
};
static_assert(sizeof(Params)==136 && sizeof(Sample)==48 && sizeof(Result)==48,"coupling ABI");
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
// Compact clouds use a direct row-major grid. For wide sparse clouds
// retain full keys and check collisions in the hash fallback.
struct Layout {
    int3 origin;
    int nx,ny;
    __device__ Layout(const Params& q){
        auto b=q.bounds;
        float h=width(q);
        origin=cell(make_float3(-upper(b[2]),-upper(b[4]),-upper(b[6])),h);
        auto hi=cell(make_float3(upper(b[1]),upper(b[3]),upper(b[5])),h);
        nx=hi.x-origin.x+1;ny=hi.y-origin.y+1;
        if(double(nx)*ny*(hi.z-origin.z+1)>q.buckets)nx=0;
    }
    __device__ unsigned bin(int3 k,int buckets)const{
        if(!nx)return hashCell(k,buckets);
        // Wrap boundary cells so rounding in interpolated midpoints
        // cannot address outside this group's allocation.
        unsigned id=unsigned(k.x-origin.x)+unsigned(nx)*(unsigned(k.y-origin.y)+unsigned(ny)*unsigned(k.z-origin.z));
        return id&(buckets-1);
    }
};
// Count then pack subsegments. No pointer chasing on the read path.
// A warp reserves one contiguous range for its 32 bins.
template<bool write> __device__ void binSegments(Params q){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.coarse||q.status[1])return;
    i+=q.base;
    const Sample& a=q.samples[i];
    auto d=add(xyz(a.p),xyz(a.start),-1);
    float travel=span(d);
    Layout layout(q);
    int count=parts(travel,q.fluid);
    if(!write)atomicMax(q.bounds,__float_as_uint(travel/count));
    for(int part=0;part<count;++part){
        auto m=add(xyz(a.start),d,(part+.5f)/count);
        auto k=cell(m,width(q));
        auto& bin=q.heads[layout.bin(k,q.buckets)];
        if(!write)atomicAdd(&bin.y,1);
        else{
            int slot=atomicSub(&bin.x,1)-1;
            if(slot<16*q.base||slot>=16*(q.base+q.coarse)){
                atomicExch(q.status+1,2u);
                return;
            }
            // Particle indices fit in 23 bits. Four bits per time field.
            int ref=i|(part<<23)|((count-1)<<27);
            q.links[slot]=make_int4(k.x,k.y,k.z,ref);
        }
    }
}
extern "C" __global__ void indexCoarse(Params q){binSegments<false>(q);}
extern "C" __global__ void packBins(Params q){binSegments<true>(q);}
extern "C" __global__ void reserveBins(Params q){
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=q.buckets||q.status[1])return;
    int lane=threadIdx.x&31;
    int end=q.heads[i].y;
    for(int d=1;d<=16;d*=2){
        int prev=__shfl_up_sync(0xffffffffu,end,d);
        if(lane>=d)end+=prev;
    }
    int start=0;
    if(lane==31&&end)start=atomicAdd(q.bounds+7,unsigned(end));
    end+=__shfl_sync(0xffffffffu,start,31)+16*q.base;
    q.heads[i]=make_int2(end,end);
}
// Diagonal mass scaling keeps a grain touched by many fluid samples from
// receiving a full collision impulse per neighbour. Each pair uses ONE
// common factor in both directions, including for the pressure term.
__device__ bool pairStep(Params q,Result& local,int f,int s,bool apply,int part=-1,int count=1){
    const Sample& a=q.samples[f];const Sample& b=q.samples[s];
    float3 x=add(xyz(a.p),xyz(b.p),-1);
    float3 x0=add(xyz(a.start),xyz(b.start),-1);
    float3 dx=add(x,x0,-1);
    float h=support(q),r=q.fluid+q.grain;
    if(!apply){
        // Per-axis interval rejection before the exact closest point.
        float guard=h+2.e-6f*fmaxf(1.f,span(dx));
        if(fmaxf(fmaxf(fabsf(x.x+x0.x)-fabsf(dx.x),fabsf(x.y+x0.y)-fabsf(dx.y)),
                 fabsf(x.z+x0.z)-fabsf(dx.z))>2*guard)return false;
    }
    float t=sat(-dot3(x0,dx)/fmaxf(1.e-18f,dot3(dx,dx)));
    // Only the interval containing the exact closest time owns this
    // interaction. Always evaluate the original full relative sweep.
    if(part>=0){
        if(min(int(t*count),count-1)!=part)return false;
    }
    float3 closest=add(x0,dx,t);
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
    // One thread owns the fine particle. Its terms need no atomics.
    Result& rf=q.solidCoarse?local:q.results[f];
    Result& rs=q.solidCoarse?q.results[s]:local;
    if(!apply){
        if(q.solidCoarse){
            local.load+=u*weight;atomicAdd(&rs.load,v*weight);
            if(!q.kind){local.volume+=ws;atomicAdd(&rs.volume,wf);}
        }else{
            local.load+=v*weight;atomicAdd(&rf.load,u*weight);
            if(!q.kind){local.volume+=wf;atomicAdd(&rf.volume,ws);}
        }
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
        if(q.solidCoarse)accumulate(&rs.dp,dp,-1);
        else accumulate(&rf.dp,dp,1);
        local.dp.x+=q.solidCoarse?dp.x:-dp.x;
        local.dp.y+=q.solidCoarse?dp.y:-dp.y;
        local.dp.z+=q.solidCoarse?dp.z:-dp.z;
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
    if(q.solidCoarse)accumulate(&rs.dv,impulse,-1);
    else accumulate(&rf.dv,impulse,1);
    local.dv.x+=q.solidCoarse?impulse.x:-impulse.x;
    local.dv.y+=q.solidCoarse?impulse.y:-impulse.y;
    local.dv.z+=q.solidCoarse?impulse.z:-impulse.z;
    return true;
}
// A cooperative group owns one query. Reduce fine-side impulses
// before writing the shared results. Coarse updates stay atomic.
template<int lanes> __device__ float groupSum(float x,unsigned mask){
    for(int d=lanes/2;d>0;d/=2)x+=__shfl_down_sync(mask,x,d,lanes);
    return x;
}
template<bool apply,int lanes> __device__ void exchange(Params q){
    int thread=blockIdx.x*blockDim.x+threadIdx.x;
    int row=thread/lanes,lane=thread%lanes;
    if(row>=q.queries||q.status[1])return;
    int i=q.query+row;
    unsigned mask=((1u<<lanes)-1)<<((threadIdx.x&31)-lane);
    Result local{};
    if(apply){
        local.load=q.results[i].load;
        local.volume=q.results[i].volume;
    }
    auto flush=[&](){
        Result& target=q.results[i];
        if(apply){
            float3 p=make_float3(groupSum<lanes>(local.dp.x,mask),groupSum<lanes>(local.dp.y,mask),groupSum<lanes>(local.dp.z,mask));
            float3 v=make_float3(groupSum<lanes>(local.dv.x,mask),groupSum<lanes>(local.dv.y,mask),groupSum<lanes>(local.dv.z,mask));
            if(!lane){
                target.dp.x+=p.x;target.dp.y+=p.y;target.dp.z+=p.z;
                target.dv.x+=v.x;target.dv.y+=v.y;target.dv.z+=v.z;
            }
        }else{
            float w=groupSum<lanes>(local.load,mask),volume=groupSum<lanes>(local.volume,mask);
            if(!lane){target.load+=w;target.volume+=volume;}
        }
    };
    int capacity=q.slots>=3?q.slots-2:0;
    auto interact=[&](int j,int part,int count){
        return pairStep(q,local,q.solidCoarse?i:j,q.solidCoarse?j:i,apply,part,count);
    };
    if(apply&&capacity){
        int n=q.cache[row];
        if(!n)return;
        if(n<=capacity+32){
            int page=n>capacity?q.cache[row+q.queries]:-1;
            if(n<=capacity||page>=0){
                for(int k=lane;k<n;k+=lanes){
                    int j=k<capacity?q.cache[row+(k+2)*q.queries]:q.pages[32*page+k-capacity];
                    interact(j,-1,1);
                }
                flush();
                return;
            }
        }
    }
    if(!apply&&capacity){
        if(!lane){q.cache[row]=0;q.cache[row+q.queries]=-1;}
        if(lanes>1)__syncwarp(mask);
    }
    Sample a=q.samples[i];
    float r=q.kind==2?q.fluid+q.grain:support(q);
    auto visit=[&](int j,int part,int count){
        if(!interact(j,part,count)||apply||!capacity)return;
        int k=atomicAdd(q.cache+row,1);
        if(k<capacity)q.cache[row+(k+2)*q.queries]=j;
        else if(k<capacity+32){
            // Install one shared page on demand. Races may leave unused
            // pages, but a failed allocation always triggers exact replay.
            int* handle=q.cache+row+q.queries;
            int page=atomicAdd(handle,0);
            if(page==-1){
                unsigned next=atomicAdd(q.status,1u);
                int proposal=next<unsigned(q.pageCount)?int(next):-2;
                int previous=atomicCAS(handle,-1,proposal);
                page=previous==-1?proposal:previous;
            }
            if(page>=0)q.pages[32*page+k-capacity]=j;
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
    Layout layout(q);
    int3 l=cell(lo,h),u=cell(hi,h);
    if((1.+u.x-l.x)*(1.+u.y-l.y)*(1.+u.z-l.z)>q.coarse){
        for(int j=q.base+lane;j<q.base+q.coarse;j+=lanes)visit(j,-1,1);
    }else{
        int nx=u.x-l.x+1,ny=u.y-l.y+1,nz=u.z-l.z+1;
        for(int id=lane;id<nx*ny*nz;id+=lanes){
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
            int2 range=q.heads[layout.bin(k,q.buckets)];
            for(int slot=range.x;slot<range.y;++slot){
                int4 link=q.links[slot];
                if(link.x==x&&link.y==y&&link.z==z)
                    visit(link.w&0x7fffff,(link.w>>23)&15,1+(link.w>>27));
            }
        }
    }
    flush();
}
extern "C" __global__ void pairWeights(Params q){exchange<false,8>(q);}
extern "C" __global__ void pairImpulses(Params q){exchange<true,8>(q);
}
// With sparse coarse particles most query intervals miss. One lane
// checks each fine sweep once. The exact pair predicate, overflow
// replay, volume weights and equal/opposite updates are unchanged.
// gatherPhase bounds both endpoints, hence every point on each sweep.
// Only reject if the entire pair of swept clouds is separated. Both
// passes see the same immutable bounds, so neither reads a skipped cache.
__device__ bool overlap(Params q,const unsigned* fine){
    for(int i=1;i<7;i+=2){
        float hi=upper(q.bounds[i]),lo=-upper(q.bounds[i+1]);
        float end=upper(fine[i]),start=-upper(fine[i+1]);
        float pad=support(q)+8.e-6f*fmaxf(1.f,fmaxf(fmaxf(fabsf(hi),fabsf(lo)),fmaxf(fabsf(end),fabsf(start))));
        if(hi+pad<start||end+pad<lo)return false;
    }
    return true;
}
extern "C" __global__ void pairWeights1(Params q,const unsigned* fine){
    if(overlap(q,fine))exchange<false,1>(q);
}
extern "C" __global__ void pairImpulses1(Params q,const unsigned* fine){
    if(overlap(q,fine))exchange<true,1>(q);
}
extern "C" __global__ void pairWeights4(Params q){exchange<false,4>(q);}
extern "C" __global__ void pairImpulses4(Params q){exchange<true,4>(q);}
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
