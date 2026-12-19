// CUDA device source. Regenerate SurfaceKernelPtx.h with UtilitiesTools/BuildSurfaceKernel.py.
#include <cuda_runtime.h>
struct V {
    float x,y,z;
    __device__ V operator+(V b)const{return {x+b.x,y+b.y,z+b.z};}
    __device__ V operator-(V b)const{return {x-b.x,y-b.y,z-b.z};}
    __device__ V operator*(float b)const{return {x*b,y*b,z*b};}
};
__device__ V xyz(float4 a){return {a.x,a.y,a.z};}
__device__ V cross3(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
__device__ float dot3(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
__device__ float len(V a){return sqrtf(dot3(a,a));}
template<int op=0> __device__ float reduce(float x){
    __shared__ float s[512];
    const int i=threadIdx.x;
    __syncthreads();s[i]=x;
    #pragma unroll
    for(int h=256;h;h>>=1){
        __syncthreads();
        if(i<h)s[i]=op==0?s[i]+s[i+h]:(op==1?fminf(s[i],s[i+h]):fmaxf(s[i],s[i+h]));
    }
    __syncthreads();return s[0];
}
// One cooperative block per actor. The CSR ring stores oriented opposite
// edges, so vertices gather triangle gradients without inter-thread atomics.
extern "C" __global__ void advanceSurface(float4* x,float4* velocity,const unsigned* ring,
    float* stats,int n,int step,int sheet,int squeeze,float dt,float volume0,float area0,
    float gx,float gy,float gz,float damping,float pressure,float stiffness,float sigma,float gasDensity,float linear,float loss,float launch,
    int anchor,float tx,float ty,float tz,float radius,float strength,float damper,float maxDelta,const float4* rest,float cx,float cy,float cz){
    const unsigned i=threadIdx.x;
    const bool active=i<n;
    const float4 xi=active?x[i]:make_float4(0,0,0,0);
    const float4 vi=active?velocity[i]:make_float4(0,0,0,0);
    const V p=xyz(xi),v=xyz(vi),g={gx,gy,gz};
    if(sheet==3){
        // TGS handles linear and elastic damping. Keep a motion sample for
        // diagnostics without the closed surface's volume and centre reductions.
        float distance=0.f;
        if(active){
            const float* prev=stats+24+3*n+3*i;
            const V d=p-V{prev[0],prev[1],prev[2]};
            distance=dot3(d,d);
        }
        const float peak=reduce<2>(distance);
        if(!i&&step)stats[15]=1000.f*sqrtf(peak);
    }
    const V center=sheet==3?V{}:V{reduce(p.x)/n,reduce(p.y)/n,reduce(p.z)/n};
    if(sheet!=3){
        const float dx=reduce<2>(active?p.x:-1.e20f)-reduce<1>(active?p.x:1.e20f);
        const float low=reduce<1>(active?p.y:1.e20f);
        const float dy=reduce<2>(active?p.y:-1.e20f)-low;
        const float dz=reduce<2>(active?p.z:-1.e20f)-reduce<1>(active?p.z:1.e20f);
        const float vx=reduce(v.x)/n,vy=reduce(v.y)/n;
        if(!i){
            const float aspect=dy/fmaxf(.001f,.5f*(dx+dz));
            if(step==60)stats[0]=center.y;
            if(low<=.018f&&!stats[1])stats[1]=step*dt;
            stats[2]=dy;stats[3]=center.y;stats[4]=step?fminf(stats[4],low):low;
            stats[5]=aspect;stats[6]=step?fminf(stats[6],aspect):aspect;
            stats[7]=center.x;stats[8]=vx;stats[9]=vy;
        }
        if(!i&&stats[1]>0){
            stats[20]=fmaxf(stats[20],center.y);
            stats[21]=fmaxf(stats[21],vy);
        }
    }
    // A material patch follows the same vertex through folding. The spring
    // acts on velocities, never teleporting nodes or moving fixed pins.
    V pull={};
    if(anchor>=0&&active&&xi.w>0){
        const V d=xyz(rest[i])-xyz(rest[anchor]);
        const float w=fmaxf(0.f,1.f-dot3(d,d)/(radius*radius));
        const V error=V{tx,ty,tz}-xyz(x[anchor]);
        const V dv=(error*strength-v*damper)*(dt/(1.f+dt*damper+dt*dt*strength));
        pull=dv*(w*w*fminf(1.f,maxDelta/fmaxf(1.e-6f,len(dv))));
    }
    if(sheet>=2&&active){
        float* saved=stats+24+3*n+3*i;
        saved[0]=p.x;saved[1]=p.y;saved[2]=p.z;
    }
    if(sheet){
        V drift={};
        if(sheet==2){
            const float m=active&&xi.w>0.f?1.f/xi.w:0.f;
            const float inv=1.f/fmaxf(1.e-8f,reduce(m));
            drift=V{reduce(v.x*m),reduce(v.y*m),reduce(v.z*m)}*inv;
        }
        if(active&&xi.w>0){
            // For pinned sheets use local reversals, since supports also exert impulses.
            float* prior=stats+24+3*i;
            const V prev={prior[0],prior[1],prior[2]};
            const V change=v-prev;
            const float norm=dot3(change,change);
            V u=v;
            if(step&&norm>1.e-6f&&dot3(prev,change)<0.f)
                u=u-change*(loss*fmaxf(0.f,dot3(v,change))/norm);
            if(sheet==3)u=u+pull;
            else if(sheet==2){
                u=drift*expf(-linear*dt)+(u-drift)*expf(-(linear+damping)*dt)+pull;
            }else u=u*expf(-(damping+linear)*dt)+g*dt+pull;
            prior[0]=u.x;prior[1]=u.y;prior[2]=u.z;
            velocity[i]=make_float4(u.x,u.y,u.z,vi.w);
        }
        return;
    }
    const float m=active?1.f/xi.w:0.f,total=reduce(m);
    const V mean={reduce(v.x*m)/total,reduce(v.y*m)/total,reduce(v.z*m)/total};
    const V rel=mean*(-1.f); // Still-air resistance.
    const float speed=len(rel);
    const V axis=rel*(speed>.00001f?1.f/speed:0.f);
    V grad={},areaGrad={};
    float projected=0,area=0;
    if(active)for(unsigned k=ring[i];k<ring[i+1];k+=2){
        const V b=xyz(x[ring[k]]),c=xyz(x[ring[k+1]]);
        const V a=cross3(b-p,c-p);
        const float length=len(a);
        area+=length/6.f;
        projected+=fabsf(dot3(axis,a))/12.f;
        grad=grad+a*(1.f/6.f);
        areaGrad=areaGrad+cross3(b-c,a)*(.5f/fmaxf(length,6.e-12f));
    }
    area=reduce(area);projected=reduce(projected);
    const float volume=reduce(dot3(p-center,grad))/3.f;
    const float film=area0*.012f,gas=gasDensity*volume0,displaced=1.204f*fmaxf(volume,.5f*volume0);
    const float inertia=film+gas+.5f*displaced;
    const float drag=.5f*1.204f*.47f*projected*speed*dt/inertia;
    V bulk=mean+rel*(drag/(1+drag))+g*(dt*(film+gas-displaced)/inertia);
    // Internal membrane forces cancel in the mass average. Compare with the
    // submitted bulk velocity to estimate the external impulse in any direction.
    const V prior={stats[16],stats[17],stats[18]};
    const V impulseDelta=mean-prior;
    const float norm=dot3(impulseDelta,impulseDelta);
    if(stats[19]>0.f&&anchor<0&&norm>1.e-8f){
        const float outward=fminf(norm,fmaxf(0.f,dot3(mean,impulseDelta)));
        bulk=bulk-impulseDelta*(loss*outward/norm);
    }
    bulk=bulk*expf(-linear*dt);
    bulk.x+=launch;
    // A free bubble has no support to absorb a patch force. Couple the
    // translation mode to the ray as well, leaving local membrane modes free.
    if(anchor>=0){
        const V delta=V{cx,cy,cz}-center;
        // Faster translation response at the same damping ratio as the local patch.
        const float k=9.f*strength,d=3.f*damper;
        const V dv=(delta*k-mean*d)*(dt/(1.f+dt*d+dt*dt*k));
        bulk=bulk+dv*fminf(1.f,maxDelta/fmaxf(len(dv),1.e-6f));
    }
    __syncthreads();
    if(!i){
        stats[16]=bulk.x;stats[17]=bulk.y;stats[18]=bulk.z;
        stats[19]=(anchor<0&&!squeeze)?1.f:0.f;
    }
    V u=bulk+(v-mean)*expf(-damping*dt)-areaGrad*(2*sigma*dt*xi.w);
    u=u+pull;
    if(squeeze)u.y-=dt*90.f*(p.y-center.y);
    const float dv=reduce(dot3(grad,u)),den=reduce(xi.w*dot3(grad,grad));
    const float laplace=4*sigma*area0/(3*volume0);
    const float k=pressure*(101325.f+laplace)/volume0;
    const float predicted=volume-volume0+dv*dt;
    const float dp=(pressure*laplace-k*predicted)/(1+k*dt*dt*den);
    const float impulse=dp*dt-stiffness*.32f*(predicted+dp*dt*dt*den)/(dt*fmaxf(den,1.e-6f));
    if(active){
        u=u+grad*(xi.w*impulse);
        velocity[i]=make_float4(u.x,u.y,u.z,vi.w);
    }
    if(!i){
        const float ratio=volume/volume0;
        stats[10]=area;stats[11]=dp;stats[12]=projected;stats[13]=ratio;
        stats[14]=step?fminf(stats[14],ratio):ratio;stats[15]=step?fmaxf(stats[15],ratio):ratio;
    }
}

// Native sleep can be prevented by small persistent impulses on curved
// supports. Only fade local residual motion once the bounds have stabilised.
extern "C" __global__ void settleCloth(float4* x,float4* velocity,float* stats,int side,float fade,int sleeping){
    const int i=threadIdx.x,n=side*side;
    float distance=0.f;
    if(i<n){
        const float* saved=stats+24+3*n+3*i;
        const V prev={saved[0],saved[1],saved[2]};
        const V delta=xyz(x[i])-prev;
        const float small=fminf(1.f,fmaxf(0.f,(.045f-len(delta))/.019f));
        const float factor=1.f-.985f*fade*small;
        const V p=prev+delta*factor;
        const V v=xyz(velocity[i])*factor;
        x[i]=make_float4(p.x,p.y,p.z,x[i].w);
        velocity[i]=make_float4(v.x,v.y,v.z,velocity[i].w);
        distance=len(p-prev);
    }
    if(sleeping){
        const float peak=reduce<2>(distance);
        if(!i)stats[23]=1000.f*peak;
    }
}
// Cloth only. Test non-adjacent triangles in the simulation grid, after PhysX
// and before the render mesh reads it. All data stays on the CUDA device.
__device__ bool cutsFace(V p,V q,V a,V e,V f){
    const V r=q-p,h=cross3(r,f),s=p-a,k=cross3(s,e);
    const float det=dot3(e,h);
    if(fabsf(det)<1.e-11f)return false;
    const float u=dot3(s,h)/det,v=dot3(r,k)/det,t=dot3(f,k)/det;
    return u>0.f&&v>0.f&&u+v<1.f&&t>0.f&&t<1.f;
}
__device__ bool cutsTriangle(const V* p,int3 a,int3 b){
    const V o=p[b.x],e=p[b.y]-o,f=p[b.z]-o;
    return cutsFace(p[a.x],p[a.y],o,e,f)||cutsFace(p[a.y],p[a.z],o,e,f)||cutsFace(p[a.z],p[a.x],o,e,f);
}
__device__ V smaller(V a,V b){return {fminf(a.x,b.x),fminf(a.y,b.y),fminf(a.z,b.z)};}
__device__ V larger(V a,V b){return {fmaxf(a.x,b.x),fmaxf(a.y,b.y),fmaxf(a.z,b.z)};}
__device__ int3 faceAt(int i,int n,int k){
    const int a=i+i/n,b=a+n+1;
    if(((i/n)+(i%n))&1)return k?make_int3(a,b+1,a+1):make_int3(a,b,b+1);
    return k?make_int3(b,b+1,a+1):make_int3(a,b,a+1);
}
// Projection of a triangle pair along a separating axis. Keep the ordering
// from the previous step to avoid pushing an edge through the opposite face.
struct FoldAxis { V normal; float depth; };
__device__ float supportMin(const V* p,int3 f,V axis){
    return fminf(dot3(p[f.x],axis),fminf(dot3(p[f.y],axis),dot3(p[f.z],axis)));
}
__device__ void testAxis(FoldAxis& best,const V* p,const V* old,int3 a,int3 b,V axis){
    float norm=dot3(axis,axis);
    if(norm<1.e-16f)return;
    axis=axis*rsqrtf(norm);
    for(int sign=0;sign<2;++sign){
        const V opposite=axis*(-1.f);
        const float depth=-supportMin(p,a,axis)-supportMin(p,b,opposite);
        if(depth<best.depth&&supportMin(old,a,axis)+supportMin(old,b,opposite)>=-1.e-6f)
            best={axis,depth};
        axis=opposite;
    }
}
__device__ V faceEdge(const V* p,int3 t,int e){
    return e==0?p[t.y]-p[t.x]:e==1?p[t.z]-p[t.y]:p[t.x]-p[t.z];
}
__device__ FoldAxis foldAxis(const V* p,const V* old,int3 a,int3 b){
    FoldAxis best={{},1.e10f};
    testAxis(best,p,old,a,b,cross3(faceEdge(old,a,0),faceEdge(old,a,1)));
    testAxis(best,p,old,a,b,cross3(faceEdge(old,b,0),faceEdge(old,b,1)));
    for(int j=0;j<3;++j)for(int k=0;k<3;++k)
        testAxis(best,p,old,a,b,cross3(faceEdge(old,a,j),faceEdge(old,b,k)));
    return best;
}
__device__ float mobility(int3 face,int anchor,int side){
    if(anchor<0)return 1.f;
    int dist=100;
    for(int k=0;k<3;++k){
        int i=k==0?face.x:k==1?face.y:face.z;
        int x=i%side-anchor%side,y=i/side-anchor/side;
        dist=min(dist,x*x+y*y);
    }
    return dist==0?.012f:dist<=2?.35f:1.f;
}
__device__ void addPush(V* sums,V* impulses,int* hits,int3 t,V push,V impulse){
    for(int j=0;j<3;++j){
        const int v=j==0?t.x:j==1?t.y:t.z;
        atomicAdd(&sums[v].x,push.x);atomicAdd(&sums[v].y,push.y);atomicAdd(&sums[v].z,push.z);
        atomicAdd(&impulses[v].x,impulse.x);atomicAdd(&impulses[v].y,impulse.y);atomicAdd(&impulses[v].z,impulse.z);
        atomicAdd(&hits[v],1);
    }
}
__device__ V faceVelocity(const float4* v,int3 t){
    return (xyz(v[t.x])+xyz(v[t.y])+xyz(v[t.z]))*(1.f/3.f);
}
extern "C" __global__ void recoverCloth(float4* x,float4* velocities,float* stats,int side,float fade,int sleeping,int anchor){
    __shared__ V p[512],lo[512],hi[512];
    __shared__ int hit[512];
    const int i=threadIdx.x,count=side*side,n=side-1;
    const float* saved=stats+24+3*count+3*i;
    if(i<count){
        p[i]=xyz(x[i]);
        // Fade the solved displacement and velocity together. Leave large
        // impulses alone and check the resulting geometry for intersections.
        if(fade>=0.f){
            const V prev={saved[0],saved[1],saved[2]};
            const V delta=p[i]-prev;
            const float* prior=stats+24+3*i;
            const V incoming={prior[0],prior[1],prior[2]};
            // Dampen small direction reversals at contacts before the final fade.
            const float reversal=fmaxf(0.f,-dot3(incoming,delta))/fmaxf(1.e-7f,len(incoming)*len(delta));
            const float small=fminf(1.f,fmaxf(0.f,(.035f-len(delta))/.018f));
            const float f=1.f-fmaxf(.985f*fade,.60f*reversal)*small;
            p[i]=prev+delta*f;
            x[i]=make_float4(p[i].x,p[i].y,p[i].z,x[i].w);
            const V u=xyz(velocities[i])*f;
            velocities[i]=make_float4(u.x,u.y,u.z,velocities[i].w);
        }
    }
    bool corrected=false;
    __shared__ V old[512],sums[512],impulses[512];
    if(i<count)old[i]={saved[0],saved[1],saved[2]};
    // Group 8 adjacent quads for broad phase. After a correction only
    // pairs touching a changed quad need to be checked again.
    __shared__ V groupLo[64],groupHi[64];
    __shared__ int changed[512];
    bool dirty=true;
    constexpr int maxPasses=16;
    for(int pass=0;pass<=maxPasses;++pass){
        __syncthreads();
        if(i<n*n){
            const int a=i+i/n,b=a+side;
            dirty=!pass||hit[a]||hit[a+1]||hit[b]||hit[b+1];
            changed[i]=dirty;
        }
        __syncthreads();
        hit[i]=0;sums[i]=impulses[i]={};
        if(i<n*n){
            int a=i+i/n,b=a+side;
            lo[i]=smaller(smaller(p[a],p[b]),smaller(p[a+1],p[b+1]));
            hi[i]=larger(larger(p[a],p[b]),larger(p[a+1],p[b+1]));
        }
        __syncthreads();
        if(i*8<n*n){
            V l=lo[i*8],h=hi[i*8];
            for(int j=i*8+1;j<min(i*8+8,n*n);++j){
                l=smaller(l,lo[j]);h=larger(h,hi[j]);
            }
            groupLo[i]=l;groupHi[i]=h;
        }
        __syncthreads();
        if(i<n*n&&dirty){
            const V l=lo[i],h=hi[i];
            for(int g=pass?0:i/8;g*8<n*n;++g){
              const V gl=groupLo[g],gh=groupHi[g];
              if(l.x>gh.x||h.x<gl.x||l.y>gh.y||h.y<gl.y||l.z>gh.z||h.z<gl.z)continue;
              for(int j=g*8;j<min(g*8+8,n*n);j++){
                if(j<=i&&changed[j])continue;
                if(l.x>hi[j].x||h.x<lo[j].x||l.y>hi[j].y||h.y<lo[j].y||l.z>hi[j].z||h.z<lo[j].z)continue;
                for(int r=0;r<2;r++)for(int s=0;s<2;s++){
                    const int3 a=faceAt(i,n,r),b=faceAt(j,n,s);
                    if(a.x==b.x||a.x==b.y||a.x==b.z||a.y==b.x||a.y==b.y||a.y==b.z||a.z==b.x||a.z==b.y||a.z==b.z)continue;
                    if(cutsTriangle(p,a,b)||cutsTriangle(p,b,a)){
                        FoldAxis contact=foldAxis(p,old,a,b);
                        const float wa=mobility(a,anchor,side),wb=mobility(b,anchor,side);
                        V push={};
                        if(contact.depth<1.e9f)
                            push=contact.normal*((fmaxf(0.f,contact.depth)+.00005f)/(wa+wb));
                        const V relative=faceVelocity(velocities,a)-faceVelocity(velocities,b);
                        V impulse=contact.normal*(-fminf(0.f,dot3(relative,contact.normal))/(wa+wb));
                        addPush(sums,impulses,hit,a,push*wa,impulse*wa);
                        addPush(sums,impulses,hit,b,push*(-wb),impulse*(-wb));
                    }
                }
              }
            }
        }
        __syncthreads();
        if(!__syncthreads_or(hit[i]))break;
        if(!i&&pass==0)stats[22]+=1.f;
        if(pass==maxPasses){
            if(!i)stats[14]+=1.f;
            break;
        }
        if(hit[i]){
            const float inv=1.f/float(hit[i]);
            // For stubborn crossings keep the affected vertices in the grip's moving
            // frame and recheck their neighbours. Unrelated vertices keep moving.
            if(pass>=6){
                const V shift=anchor>=0?xyz(x[anchor])-old[anchor]:V{};
                p[i]=old[i]+shift;
            }else p[i]=p[i]+sums[i]*inv;
            const V slide=xyz(velocities[i])+impulses[i]*inv;
            velocities[i]=make_float4(slide.x,slide.y,slide.z,velocities[i].w);
            corrected=true;
        }
    }
    // Cloth-only probe counters occupy slots unused by open sheets. No CPU synchronization.
    if(anchor>=0){
        const V d=i<count?p[i]-V{saved[0],saved[1],saved[2]}:V{};
        const int moved=__syncthreads_or(dot3(d,d)>1.e-12f);
        if(i==anchor){
            const float shift=len(p[i]-xyz(x[i]))*1000.f;
            stats[10]+=1.f;
            if(!moved)stats[11]+=1.f;
            stats[12]=fmaxf(stats[12],shift);
            if(shift>.1f)stats[13]+=1.f;
        }
    }
    // Only record this diagnostic once per sleep transition, on device.
    if(sleeping){
        float distance=0.f;
        if(i<count)distance=len(p[i]-V{saved[0],saved[1],saved[2]});
        const float peak=reduce<2>(distance);
        if(!i)stats[23]=1000.f*peak;
    }
    if(corrected){
        x[i]=make_float4(p[i].x,p[i].y,p[i].z,x[i].w);
        float* prior=stats+24+3*i;
        const V last=xyz(velocities[i]);
        prior[0]=last.x;prior[1]=last.y;prior[2]=last.z;
    }
}
