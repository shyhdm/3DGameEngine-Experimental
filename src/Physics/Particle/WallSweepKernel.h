// Compiled by UtilitiesTools/BuildWallSweep.py. Units: metres, seconds.
// Each collider has its own pair of rigid frames. Clip the relative segment
// against the finite shape; an opening simply has no shape at its location.
struct Frame {float4 x,y,z;};
struct Sweep {Frame before,after;float4 velocity,omega,rotation;uint4 range;};
__device__ float3 sub(float3 a,float3 b){return make_float3(a.x-b.x,a.y-b.y,a.z-b.z);}
__device__ float3 plus(float3 a,float3 b,float t){return make_float3(a.x+b.x*t,a.y+b.y*t,a.z+b.z*t);}
__device__ float3 xyz(float4 p){return make_float3(p.x,p.y,p.z);}
__device__ float3 center(const Frame& f){return make_float3(f.x.w,f.y.w,f.z.w);}
__device__ float dot3(float3 a,float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
__device__ float3 local(float3 p,const Frame& f){
    auto d=sub(p,center(f));
    return make_float3(dot3(d,xyz(f.x)),dot3(d,xyz(f.y)),dot3(d,xyz(f.z)));
}
__device__ float3 world(float3 n,const Frame& f){
    return plus(plus(plus(make_float3(0,0,0),xyz(f.x),n.x),xyz(f.y),n.y),xyz(f.z),n.z);
}
struct Hit {float time,depth;float3 normal;};
// Plane offsets are signed distances from the shape origin. The latest
// entering plane and earliest exit clip both faces and the panel edges.
__device__ bool clip(float3 a,float3 b,const float4* planes,unsigned count,float skin,Hit& h){
    float enter=-1,leave=1,nearest=-1.e30f;
    float3 nearN={};
    for(unsigned k=0;k<count;++k){
        float4 plane=planes[k];
        auto n=xyz(plane);
        float x=dot3(a,n)-plane.w-skin,y=dot3(b,n)-plane.w-skin;
        if(x>=0&&y>=0)return false;
        if(x>nearest){nearest=x;nearN=n;}
        if(x>=0&&y<0){
            float t=x/(x-y);
            if(t>enter){enter=t;h.normal=n;h.depth=-y;}
        }else if(x<0&&y>=0)leave=fminf(leave,x/(x-y));
        if(enter>leave)return false;
    }
    if(enter<0){
        // Initially in the contact skin: permit separation, stop inward motion.
        h.normal=nearN;h.depth=-nearest-dot3(sub(b,a),nearN);
        if(h.depth<=0)return false;
        enter=0;
    }
    h.time=enter;return h.depth>1.e-6f;
}
// Conservative advancement against the closest point on a capsule axis.
// A sphere is the zero-length case.
__device__ bool rounded(float3 a,float3 b,float radius,float halfLength,Hit& h){
    float3 d=sub(b,a);float t=0;
    for(int j=0;j<12;++j){
        float3 q=plus(a,d,t);
        q.x-=fminf(halfLength,fmaxf(-halfLength,q.x));
        float len=sqrtf(dot3(q,q));
        if(len<1.e-8f)return false;
        float3 n=make_float3(q.x/len,q.y/len,q.z/len);
        float speed=-dot3(d,n);
        if(speed<=1.e-6f)return false;
        if(len<=radius+1.e-5f){
            h.time=t;h.depth=(1.f-t)*speed;h.normal=n;return h.depth>1.e-6f;
        }
        t+=(len-radius)/speed;
        if(t>=1)return false;
    }
    return false;
}
__device__ float3 cross3(float3 a,float3 b){
    return make_float3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
}
// Rotate the relative world segment into an intermediate local basis.
// Normalized quaternion interpolation avoids a chord cutting through a
// finite wall when a particle actually passes around its rotating edge.
__device__ float3 intermediate(float3 a,float3 endInStart,float4 rotation,float t){
    float3 d=plus(a,sub(endInStart,a),t);
    float3 q=plus(make_float3(0,0,0),xyz(rotation),t);
    float w=1.f+t*(rotation.w-1.f);
    float3 c=cross3(q,d);
    return plus(d,plus(cross3(q,c),c,w),2.f/(w*w+dot3(q,q)));
}
extern "C" __global__ void sweepWalls(const float4* previous,float4* positions,float4* velocities,
    unsigned count,const Sweep* shapes,unsigned shapeCount,const float4* planes,unsigned planeCount,float skin){
    const unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count||positions[i].w<=0.f)return;
    const float3 start=xyz(previous[i]);
    float3 p=xyz(positions[i]),v=xyz(velocities[i]);
    bool changed=false;
    // Resolve the earliest contact first, then re-test the sliding endpoint
    // against neighbouring shapes (corners and intersecting panels).
    float3 lastNormal={};
    for(int pass=0;pass<12;++pass){
        Hit best={2.f,0,{}};
        unsigned selected=shapeCount;
        for(unsigned j=0;j<shapeCount;++j){
            const auto& s=shapes[j];
            float3 a=local(start,s.before),b=local(p,s.after);
            auto r=s.range;
            if(r.y&&(r.x>planeCount||r.y>planeCount-r.x))continue;
            const int steps=int(s.velocity.w);
            float3 from=a,endInStart={};
            if(steps>1){
                auto d=sub(p,center(s.after));
                endInStart=make_float3(dot3(d,xyz(s.before.x)),dot3(d,xyz(s.before.y)),dot3(d,xyz(s.before.z)));
            }
            for(int k=0;k<steps;++k){
                float3 to=k+1==steps?b:intermediate(a,endInStart,s.rotation,float(k+1)/steps);
                // Test the thin slab for each angular segment independently.
                // Keep the full clip for every possible crossing and edge.
                float tag=__uint_as_float(r.z);
                if(r.y==6&&tag<0){
                    float limit=__uint_as_float(r.w)+skin+1.e-6f;
                    float x=tag==-1?from.x:tag==-2?from.y:from.z;
                    float y=tag==-1?to.x:tag==-2?to.y:to.z;
                    if(fminf(x,y)>limit||fmaxf(x,y)<-limit){from=to;continue;}
                }
                Hit h={};
                bool contact=r.y?clip(from,to,planes+r.x,r.y,skin,h):
                    rounded(from,to,__uint_as_float(r.z)+skin,__uint_as_float(r.w),h);
                from=to;
                if(!contact)continue;
                h.time=(k+h.time)/steps;
                h.depth+=dot3(sub(to,b),h.normal);
                if(h.depth<=1.e-6f)continue;
                if(h.time<best.time||(h.time==best.time&&h.depth>best.depth)){best=h;selected=j;}
                break;
            }
        }
        if(selected==shapeCount)break;
        const auto& hit=shapes[selected];
        const auto n=world(best.normal,hit.after);
        // In a closing wedge, alternating projections can leave the particle
        // inside one wall. Slide along the previous contact plane to satisfy
        // both constraints in one correction. Bound travel for parallel faces.
        float cosine=dot3(n,lastNormal);
        float3 correction=n;
        float depth=best.depth+4.e-6f;
        if(cosine<0.f){
            float3 tangent=plus(n,lastNormal,-cosine);
            float denom=dot3(tangent,tangent);
            if(denom>1.e-6f){
                float scale=fminf(depth/denom,1.f/sqrtf(denom));
                correction=plus(make_float3(0,0,0),tangent,scale);
                correction=plus(correction,n,fmaxf(0.f,depth-scale*denom));
                depth=1.f;
            }
        }
        p=plus(p,correction,depth);
        lastNormal=n;
        auto r=sub(p,center(hit.after)),w=xyz(hit.omega);
        float3 spin=make_float3(w.y*r.z-w.z*r.y,w.z*r.x-w.x*r.z,w.x*r.y-w.y*r.x);
        float inward=dot3(sub(sub(v,xyz(hit.velocity)),spin),n);
        if(inward<0)v=plus(v,n,-inward);
        changed=true;
    }
    if(changed){
        positions[i]=make_float4(p.x,p.y,p.z,positions[i].w);
        velocities[i]=make_float4(v.x,v.y,v.z,velocities[i].w);
    }
}

// Post-CCD wetting. Positions stay immutable during both passes.
__device__ int3 wetCell(float3 p,float r){
    float s=.25f/r;
    return make_int3(__float2int_rd(p.x*s),__float2int_rd(p.y*s),__float2int_rd(p.z*s));
}
__device__ unsigned wetHash(int3 c,unsigned mask){
    return (c.x*73856093u^c.y*19349663u^c.z*83492791u)&mask;
}
extern "C" __global__ void wetGrid(const float4* p,unsigned count,float r,unsigned* heads,unsigned* next,unsigned mask){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i<count)next[i]=atomicExch(heads+wetHash(wetCell(xyz(p[i]),r),mask),i);
}
extern "C" __global__ void wetContact(const float4* p,float4* vel,unsigned count,float r,
    const unsigned* heads,const unsigned* next,unsigned mask,const Sweep* shapes,unsigned ns,
    const float4* planes,unsigned np,float dt,float tension){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    if(i>=count||p[i].w<=0)return;
    float3 x=xyz(p[i]),n={};
    int wall=-1;
    float nearest=3.f*r;
    for(unsigned j=0;j<ns;j++){
        const auto& s=shapes[j];
        if(!s.omega.w)continue;
        auto b=local(x,s.after);
        auto range=s.range;
        float d=-1.e30f;float3 axis={};
        if(range.y){
            if(range.x>np||range.y>np-range.x)continue;
            for(unsigned k=0;k<range.y;k++){
                auto plane=planes[range.x+k];
                float gap=dot3(b,xyz(plane))-plane.w;
                if(gap>d){d=gap;axis=xyz(plane);}
                if(d>=nearest)break;
            }
        }else{
            float h=__uint_as_float(range.w);
            b.x-=fminf(h,fmaxf(-h,b.x));
            float len=sqrtf(dot3(b,b));
            if(len<=1.e-7f)continue;
            d=len-__uint_as_float(range.z);
            axis=make_float3(b.x/len,b.y/len,b.z/len);
        }
        if(d>=0&&d<nearest){nearest=d;wall=j;n=world(axis,s.after);}
    }
    if(wall<0)return;
    // Estimate the bisector of the liquid wedge at the first mobile layer.
    // The inward tangent points into the liquid. A filled layer has no
    // preferred tangent and must not be pulled up the wall.
    int3 c=wetCell(x,r);
    float3 moment={};float weight=0;
    for(int z=-1;z<=1;z++)for(int y=-1;y<=1;y++)for(int a=-1;a<=1;a++){
        int3 cell=make_int3(c.x+a,c.y+y,c.z+z);
        for(unsigned j=heads[wetHash(cell,mask)];j<count;j=next[j]){
            if(i==j)continue;
            float3 q=xyz(p[j]),u=sub(q,x);
            float d2=dot3(u,u);
            if(d2>=16*r*r)continue;
            auto actual=wetCell(q,r);
            if(actual.x!=cell.x||actual.y!=cell.y||actual.z!=cell.z)continue;
            float w=1.f-d2/(16*r*r);
            moment=plus(moment,u,w);weight+=w;
        }
    }
    if(weight<1.f)return;
    float h=dot3(moment,n);
    float3 t=plus(moment,n,-h);
    float len=sqrtf(dot3(t,t));
    float edge=fminf(1.f,(len/(r*weight)-.32f)*2.f);
    if(edge<=0)return;
    t=make_float3(-t.x/len,-t.y/len,-t.z/len);
    h=fmaxf(0.f,h+.35f*r*weight);
    float cosine=(len*len-h*h)/(len*len+h*h);
    const auto& s=shapes[wall];
    float3 v=xyz(vel[i]);
    float3 wallV=plus(xyz(s.velocity),cross3(xyz(s.omega),sub(x,center(s.after))),1);
    // Young imbalance along the outward tangent. Relax relative speed
    // rather than accumulating an unbounded impulse on resting layers.
    float error=(s.omega.w-2.f)-cosine;
    float mobility=fminf(1.5f,sqrtf(tension));
    float target=mobility*error;
    float fade=fminf(1.f,(3.f-nearest/r)*.8f);
    float speed=dot3(sub(v,wallV),t);
    float dv=(1.f-expf(-32.f*dt*edge*fade))*fminf(.9f,fmaxf(-.9f,target-speed));
    v=plus(v,t,dv);
    vel[i]=make_float4(v.x,v.y,v.z,vel[i].w);
}

// Granular pressure grid only. No truncation of the PhysX or coupling neighbor lists.
// Saturation, a long probe chain or invalid input requests maximum resolution.
extern "C" __global__ void measureGrainPressure(const float4* pos,const float4* vel,
    unsigned count,float invCell,unsigned mask,unsigned* grid,unsigned* stats){
    unsigned i=blockIdx.x*blockDim.x+threadIdx.x;
    unsigned peak=0,speed=0,weight=0;
    if(i<count){
        float3 p=xyz(pos[i]),v=xyz(vel[i]);
        float vv=dot3(v,v);
        if(!isfinite(vv)||!isfinite(p.x)||!isfinite(p.y)||!isfinite(p.z)){
            atomicExch(stats+3,1u);
        }else{
            speed=__float_as_uint(vv);
            unsigned h=__float2int_rd(p.x*invCell)*73856093u +
                       __float2int_rd(p.y*invCell)*19349663u +
                       __float2int_rd(p.z*invCell)*83492791u;
            h^=h>>16;h*=0x7feb352du;h^=h>>15;
            // A fingerprint collision only overestimates pressure.
            unsigned tag=h&0xffffff00u;if(!tag)tag=0x100u;
            for(unsigned k=0;k<32;k++){
                unsigned* slot=grid+((h+k)&mask);
                unsigned old=atomicCAS(slot,0u,tag);
                if(old&&(old&0xffffff00u)!=tag)continue;
                for(;;){
                    if(!old)old=tag;
                    if((old&255u)==255u)break;
                    unsigned observed=atomicCAS(slot,old,old+1);
                    if(observed==old){peak=(old&255u)+1;weight=2*peak-1;break;}
                    old=observed;
                }
                break;
            }
            if(!peak)atomicExch(stats+3,1u);
        }
    }
    for(int d=16;d;d/=2){
        peak=max(peak,__shfl_down_sync(0xffffffffu,peak,d));
        speed=max(speed,__shfl_down_sync(0xffffffffu,speed,d));
        weight+=__shfl_down_sync(0xffffffffu,weight,d);
    }
    if((threadIdx.x&31)==0){
        atomicMax(stats,speed);atomicMax(stats+1,peak);atomicAdd(stats+2,weight);
    }
}
