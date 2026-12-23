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
