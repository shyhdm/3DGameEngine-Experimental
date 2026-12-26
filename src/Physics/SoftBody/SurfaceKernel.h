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
    int anchor,float tx,float ty,float tz,float radius,float strength,float damper,float maxDelta,const float4* rest,float cx,float cy,float cz,
    float dragCoeff,float liftCoeff,int aeroSide,float flutterGain,float cupGain,float lateralGain,int hasWind){
    // One block loops over the cloth. The velocity update reads only neighbours' positions.
    if(sheet>=2){
        const int lane=threadIdx.x;
        float peak=0.f,mass=0.f;
        V momentum={},drift={};
        for(int j=lane;j<n;j+=blockDim.x){
            if(sheet==3){
                const float* prev=stats+24+3*n+3*j;
                const V d=xyz(x[j])-V{prev[0],prev[1],prev[2]};
                peak=fmaxf(peak,dot3(d,d));
            }else if(x[j].w>0.f){
                const float m=1.f/x[j].w;
                mass+=m;momentum=momentum+xyz(velocity[j])*m;
            }
        }
        if(sheet==3){
            peak=reduce<2>(peak);
            if(!lane&&step)stats[15]=1000.f*sqrtf(peak);
        }else{
            const float inv=1.f/fmaxf(1.e-8f,reduce(mass));
            drift=V{reduce(momentum.x),reduce(momentum.y),reduce(momentum.z)}*inv;
        }
        for(int j=lane;j<n;j+=blockDim.x){
            const V p=xyz(x[j]),v=xyz(velocity[j]);
            float* saved=stats+24+3*n+3*j;
            saved[0]=p.x;saved[1]=p.y;saved[2]=p.z;
            if(x[j].w<=0.f)continue;
            float* prior=stats+24+3*j;
            const V prev={prior[0],prior[1],prior[2]},change=v-prev;
            const float norm=dot3(change,change);
            V u=v;
            if(step&&norm>1.e-6f&&dot3(prev,change)<0.f)
                u=u-change*(loss*fmaxf(0.f,dot3(v,change))/norm);
            if(sheet==2)u=drift*expf(-linear*dt)+(u-drift)*expf(-(linear+damping)*dt);
            // One aerodynamic solve in the local air frame, including flutter.
            // The final two float4 arrays are disjoint from recovery and wake state.
            float4* winds=(float4*)(stats+24+28*n);
            float4* impulses=winds+n;
            const V air=hasWind?xyz(winds[j]):V{};
            const V beforeAir=u;
            u=u-air;
            // Each material point carries a convected wake mode. Its frequency
            // follows normal travel, not wall time. The recovery kernel owns
            // the first 24 floats per vertex, reserved separately below.
            float* wake=stats+24+24*n+2*j;
            // The mouse spring never resets circulation. Let it decay at rest.
            if(aeroSide && dot3(u,u)<=.04f){
                wake[0]*=.85f; wake[1]*=.85f;
            }
            // Two-sided projected area in the air frame. Implicit drag and a bounded
            // lift rotation cannot add kinetic energy, even for very light silk.
            const float speed2=dot3(u,u);
            if(speed2>1.e-4f&&(dragCoeff>0.f||liftCoeff>0.f)){
                V area={},laplace={};
                for(unsigned k=ring[j];k<ring[j+1];k+=2){
                    const V e=xyz(x[ring[k]])-p,f=xyz(x[ring[k+1]])-p;
                    area=area+cross3(e,f);
                    laplace=laplace+e+f;
                }
                const float area2=dot3(area,area);
                if(area2>1.e-18f){
                    const float speed=sqrtf(speed2);
                    const V dir=u*(1.f/speed),normal=area*rsqrtf(area2);
                    const float c=dot3(dir,normal);
                    const float q=.5f*1.204f*dt*x[j].w*sqrtf(area2)*speed/6.f;
                    V turn=(dir*c-normal)*(liftCoeff*q*c);
                    float drag=dragCoeff*q*fabsf(c);
                    if(aeroSide && speed2>.04f){
                        // Reduced-order flutter in relative flow. Sample the
                        // deformed chord. Opposite edges see different pressure
                        // as circulation develops and sheds across the span.
                        const int col=j%aeroSide,row=j/aeroSide;
                        const float du=2.f/(aeroSide-1);
                        const float a=du*col-1.f,b=du*row-1.f;
                        const V edge=xyz(x[j+(col+1<aeroSide)])-xyz(x[j-(col>0)]);
                        const V tangent=edge*rsqrtf(fmaxf(1.e-16f,dot3(edge,edge)));
                        const float span=fmaxf(.35f,sqrtf(area0));
                        // Signed sag on two mid-range chords. A bowl facing
                        // the motion traps air; a ridge can vent along its axis.
                        // Use positions only: neighbouring velocities update in-place.
                        const int reach=max(1,aeroSide/6);
                        const int h=min(reach,min(col,aeroSide-1-col));
                        const int vStep=min(reach,min(row,aeroSide-1-row));
                        const int k=vStep*aeroSide;
                        const float scale=.5f*(aeroSide-1)/(span*reach);
                        const float sx=dot3(xyz(x[j-h])+xyz(x[j+h])-p*2.f,normal)*scale;
                        const float sy=dot3(xyz(x[j-k])+xyz(x[j+k])-p*2.f,normal)*scale;
                        const float bowl=fminf(1.f,fmaxf(0.f,2.5f*min(c*sx,c*sy)));
                        const float vent=fminf(1.f,fmaxf(0.f,1.f-fabsf(sx-sy)));
                        // Ramp down retention near open hems, where air escapes.
                        const float edgeWeight=fmaxf(a*a,b*b);
                        const float rim=edgeWeight*edgeWeight;
                        const float cup=fminf(1.f,bowl*vent*(1.f-edgeWeight)*cupGain);
                        const float travel=dt*speed*fabsf(c)/span;
                        // Bounded quadrature oscillator, integrated in distance.
                        // Spanwise decorrelation seeds symmetry breaking without
                        // a prescribed wind, acceleration or animation curve.
                        float r=wake[0],i=wake[1];
                        if(r*r+i*i<1.e-6f){r=.08f+.035f*b;i=.02f*a;}
                        // Bend and oblique flow detune the wake. Trapped air
                        // slows shedding, while diagonal folds change its direction.
                        const V across=cross3(normal,tangent);
                        const float slip=dot3(dir,across);
                        const float skew=fminf(1.f,fmaxf(-1.f,c*(sx-sy)));
                        const float w=fminf(.45f,travel*(5.2f+.74f*b+.32f*a
                            +1.25f*skew+.85f*slip-1.35f*cup));
                        const float inv=rsqrtf(1.f+w*w);
                        const float incidence=dot3(dir,tangent);
                        const float gain=inv*(1.f+fminf(.20f,travel*9.f)*(1.f-r*r-i*i));
                        const float cr=(r-w*i)*gain+w*(.19f*slip-.12f*skew);
                        const float ci=(i+w*r)*gain+w*(.22f*incidence+.24f*skew);
                        wake[0]=cr;wake[1]=ci;
                        // Edge unloading and alternating pressure curl the
                        // sheet through its own FEM bending response. Keep
                        // damping near rest and at contacts unchanged.
                        const float flight=fminf(1.f,fmaxf(0.f,(speed-.35f)*1.45f));
                        // Normal component of the one-ring Laplacian rejects
                        // rigid tilt. Dampen small-scale flutter on sharp folds.
                        const float curve=fabsf(dot3(laplace,normal))*rsqrtf(area2);
                        const float flex=1.f/(1.f+.65f*curve*curve);
                        // A free edge sheds pressure faster than the interior.
                        // Let the two rims unload at different stages of the
                        // local cycle; heavier sheets respond less through q.
                        // Scale oscillating pressure only. Preserve steady hem unloading at zero.
                        const float pr=cr*flutterGain,pi=ci*flutterGain;
                        const float pressure=.66f*a*pr+.36f*b*pi-rim*(.86f+.44f*(a*pi-b*pr)+.18f*skew);
                        drag*=1.f+flight*fminf(1.f,2.f*liftCoeff)*(flex*fmaxf(-.94f,pressure)+.25f*(1.f-flex));
                        // Bounded extra normal pressure from dynamic pressure.
                        // Resolve its dissipative and steering parts separately.
                        const float pocket=dragCoeff*q*flight*cup*.60f;
                        drag+=pocket*fabsf(c)*c*c;
                        turn=turn+(dir*c-normal)*(pocket*c);
                        const V side=tangent*cr+across*(.48f*ci+.22f*skew);
                        const V lateral=side-dir*dot3(side,dir);
                        turn=turn+lateral*(1.56f*flight*flex*liftCoeff*q*c*c*lateralGain);
                    }
                    // Rotate before implicit drag; lift cannot increase speed.
                    u=(dir+turn)*(speed*rsqrtf(1.f+dot3(turn,turn))/(1.f+drag));
                }
            }
            u=u+air;
            if(hasWind){
                // Equal and opposite impulse in N s, excluding grip and material damping.
                const V impulse=(beforeAir-u)*(1.f/x[j].w);
                impulses[j]=make_float4(impulse.x,impulse.y,impulse.z,0.f);
            }
            if(anchor>=0){
                const V d=xyz(rest[j])-xyz(rest[anchor]);
                const float w=fmaxf(0.f,1.f-dot3(d,d)/(radius*radius));
                const V error=V{tx,ty,tz}-xyz(x[anchor]);
                const V dv=(error*strength-v*damper)*(dt/(1.f+dt*damper+dt*dt*strength));
                u=u+dv*(w*w*fminf(1.f,maxDelta/fmaxf(1.e-6f,len(dv))));
            }
            prior[0]=u.x;prior[1]=u.y;prior[2]=u.z;
            velocity[j]=make_float4(u.x,u.y,u.z,velocity[j].w);
        }
        return;
    }
    const unsigned i=threadIdx.x;
    const bool active=i<n;
    const float4 xi=active?x[i]:make_float4(0,0,0,0);
    const float4 vi=active?velocity[i]:make_float4(0,0,0,0);
    const V p=xyz(xi),v=xyz(vi),g={gx,gy,gz};
    const V center={reduce(p.x)/n,reduce(p.y)/n,reduce(p.z)/n};
    {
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
    if(sheet){
        if(active&&xi.w>0){
            // For pinned sheets use local reversals, since supports also exert impulses.
            float* prior=stats+24+3*i;
            const V prev={prior[0],prior[1],prior[2]};
            const V change=v-prev;
            const float norm=dot3(change,change);
            V u=v;
            if(step&&norm>1.e-6f&&dot3(prev,change)<0.f)
                u=u-change*(loss*fmaxf(0.f,dot3(v,change))/norm);
            u=u*expf(-(damping+linear)*dt)+g*dt+pull;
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
    const int n=side*side;
    float distance=0.f;
    for(int i=threadIdx.x;i<n;i+=blockDim.x){
        const float* saved=stats+24+3*n+3*i;
        const V prev={saved[0],saved[1],saved[2]};
        const V delta=xyz(x[i])-prev;
        const float small=fminf(1.f,fmaxf(0.f,(.045f-len(delta))/.019f));
        const float factor=1.f-.985f*fade*small;
        const V p=prev+delta*factor;
        const V v=xyz(velocity[i])*factor;
        x[i]=make_float4(p.x,p.y,p.z,x[i].w);
        velocity[i]=make_float4(v.x,v.y,v.z,velocity[i].w);
        distance=fmaxf(distance,len(p-prev));
    }
    if(sleeping){
        const float peak=reduce<2>(distance);
        if(!threadIdx.x)stats[23]=1000.f*peak;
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
// Only held cloth: project excessive stretch along the grid edges. A colour
// visits disjoint pairs, so no two lanes write the same position or velocity.
__device__ void limitGripStretch(V* p,const float4* rest,float4* v,int* corrected,int side){
    const int n=side-1;
    for(int sweep=0;sweep<4;++sweep){
        int active=0;
        for(int color=0;color<4;++color){
            __syncthreads();
            const int width=(n+1)/2;
            for(int k=threadIdx.x;k<side*width;k+=blockDim.x){
                const int a=2*(k%width)+(color&1),b=k/width;
                if(a>=n)continue;
                const int i=color<2?b*side+a:a*side+b,j=i+(color<2?1:side);
                const V d=p[j]-p[i],r=xyz(rest[j])-xyz(rest[i]);
                const float d2=dot3(d,d),limit2=1.35f*1.35f*dot3(r,r);
                if(d2<=limit2||limit2<1.e-14f)continue;
                const float wi=rest[i].w,wj=rest[j].w;
                if(wi+wj<=0.f)continue;
                const float f=wi/(wi+wj);
                const V gap=d*(1.f-sqrtf(limit2/d2));
                p[i]=p[i]+gap*f;p[j]=p[j]-gap*(1.f-f);
                // Remove only separating velocity. No impulse on release.
                const V vi=xyz(v[i]),vj=xyz(v[j]);
                const V dv=d*(fmaxf(0.f,dot3(vj-vi,d))/d2);
                const V u=vi+dv*f,w=vj-dv*(1.f-f);
                v[i]=make_float4(u.x,u.y,u.z,v[i].w);
                v[j]=make_float4(w.x,w.y,w.z,v[j].w);
                corrected[i]=corrected[j]=1;
                active=1;
            }
        }
        if(!__syncthreads_or(active))break;
    }
}
extern "C" __global__ void __launch_bounds__(512) recoverCloth(float4* x,float4* velocities,float* stats,int side,float fade,int sleeping,int anchor,const float4* rest){
    const int lane=threadIdx.x,count=side*side,n=side-1;
    // Scratch after the persistent samples, sized by the actor. No per-step allocation.
    V* p=reinterpret_cast<V*>(stats+24+6*count);
    V* lo=p+count;V* hi=lo+count;V* sums=hi+count;V* impulses=sums+count;
    int* hit=reinterpret_cast<int*>(impulses+count);
    int* changed=hit+count;
    int* corrected=changed+count;
    const V* old=reinterpret_cast<const V*>(stats+24+3*count);
    for(int i=lane;i<count;i+=blockDim.x){
        corrected[i]=0;
        const float* saved=stats+24+3*count+3*i;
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
    if(anchor>=0)limitGripStretch(p,rest,velocities,corrected,side);
    // Up to 40x40 quads in groups of eight.
    __shared__ V groupLo[200],groupHi[200];
    bool hadCrossing=false;
    constexpr int maxPasses=16;
    for(int pass=0;pass<=maxPasses;++pass){
        __syncthreads();
        for(int i=lane;i<n*n;i+=blockDim.x){
            const int a=i+i/n,b=a+side;
            changed[i]=!pass||hit[a]||hit[a+1]||hit[b]||hit[b+1];
        }
        __syncthreads();
        for(int i=lane;i<count;i+=blockDim.x){hit[i]=0;sums[i]=impulses[i]={};}
        for(int i=lane;i<n*n;i+=blockDim.x){
            int a=i+i/n,b=a+side;
            lo[i]=smaller(smaller(p[a],p[b]),smaller(p[a+1],p[b+1]));
            hi[i]=larger(larger(p[a],p[b]),larger(p[a+1],p[b+1]));
        }
        __syncthreads();
        for(int i=lane;i*8<n*n;i+=blockDim.x){
            V l=lo[i*8],h=hi[i*8];
            for(int j=i*8+1;j<min(i*8+8,n*n);++j){
                l=smaller(l,lo[j]);h=larger(h,hi[j]);
            }
            groupLo[i]=l;groupHi[i]=h;
        }
        __syncthreads();
        for(int i=lane;i<n*n;i+=blockDim.x)if(changed[i]){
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
        int any=0;
        for(int i=lane;i<count;i+=blockDim.x)any|=hit[i];
        if(!__syncthreads_or(any))break;
        hadCrossing=true;
        if(!lane&&pass==0)stats[22]+=1.f;
        if(pass==maxPasses){
            if(!lane)stats[14]+=1.f;
            break;
        }
        for(int i=lane;i<count;i+=blockDim.x)if(hit[i]){
            const float inv=1.f/float(hit[i]);
            // A trapped fold follows its local patch, not the displacement of
            // a remote mouse anchor. x still holds the immutable PhysX result.
            if(pass>=6){
                V shift={};
                if(anchor>=0){
                    const int col=i%side,row=i/side;
                    int neighbours=0;
                    for(int j=0;j<4;++j){
                        const int k=j==0?(col?i-1:i):j==1?(col<n?i+1:i):
                                    j==2?(row?i-side:i):(row<n?i+side:i);
                        if(k==i)continue;
                        shift=shift+(xyz(x[k])-old[k]);++neighbours;
                    }
                    shift=shift*(1.f/neighbours);
                }
                p[i]=old[i]+shift;
            }else p[i]=p[i]+sums[i]*inv;
            const V slide=xyz(velocities[i])+impulses[i]*inv;
            velocities[i]=make_float4(slide.x,slide.y,slide.z,velocities[i].w);
            corrected[i]=1;
        }
    }
    __syncthreads();
    if(anchor>=0&&hadCrossing)limitGripStretch(p,rest,velocities,corrected,side);
    if(anchor>=0||sleeping){
        float peak=0.f;
        for(int i=lane;i<count;i+=blockDim.x){
            const V d=p[i]-old[i];
            peak=fmaxf(peak,dot3(d,d));
        }
        peak=reduce<2>(peak);
        if(!lane&&sleeping)stats[23]=1000.f*sqrtf(peak);
        if(!lane&&anchor>=0){
            const float shift=len(p[anchor]-xyz(x[anchor]))*1000.f;
            stats[10]+=1.f;
            if(peak<=1.e-12f)stats[11]+=1.f;
            stats[12]=fmaxf(stats[12],shift);
            if(shift>.1f)stats[13]+=1.f;
        }
        __syncthreads();
    }
    for(int i=lane;i<count;i+=blockDim.x)if(corrected[i]){
        x[i]=make_float4(p[i].x,p[i].y,p[i].z,x[i].w);
        float* prior=stats+24+3*i;
        const V last=xyz(velocities[i]);
        prior[0]=last.x;prior[1]=last.y;prior[2]=last.z;
    }
}

// Scratch aliases recoverCloth only after its launch completes on the same stream.
struct SheetPatch {
    float4 *x,*v;
    float* stats;
    int side,moving;
    V *p,*lo,*hi,*push,*dv;
    const V* old;
    int* hits;
    __device__ void bind(){
        const int count=side*side;
        p=reinterpret_cast<V*>(stats+24+6*count);
        lo=p+count;hi=lo+count;push=hi+count;dv=push+count;
        hits=reinterpret_cast<int*>(dv+count);
        old=moving?reinterpret_cast<const V*>(stats+24+3*count):p;
    }
    __device__ void prepare(){
        const int n=side-1;
        for(int i=threadIdx.x;i<side*side;i+=blockDim.x){
            p[i]=xyz(x[i]);hits[i]=0;push[i]=dv[i]={};
        }
        __syncthreads();
        for(int i=threadIdx.x;i<n*n;i+=blockDim.x){
            int a=i+i/n,b=a+side;
            lo[i]=smaller(smaller(p[a],p[a+1]),smaller(p[b],p[b+1]));
            hi[i]=larger(larger(p[a],p[a+1]),larger(p[b],p[b+1]));
        }
    }
    __device__ void apply(){
        if(!moving)return;
        for(int i=threadIdx.x;i<side*side;i+=blockDim.x)if(hits[i]&&x[i].w>0.f){
            const float w=1.f/hits[i];
            V q=p[i]+push[i]*w,u=xyz(v[i])+dv[i]*w;
            x[i]=make_float4(q.x,q.y,q.z,x[i].w);
            v[i]=make_float4(u.x,u.y,u.z,v[i].w);
        }
    }
};
__device__ bool sheetCut(const V* p,int3 a,const V* q,int3 b){
    V o=q[b.x],e=q[b.y]-o,f=q[b.z]-o;
    return cutsFace(p[a.x],p[a.y],o,e,f)||cutsFace(p[a.y],p[a.z],o,e,f)||cutsFace(p[a.z],p[a.x],o,e,f);
}
__device__ void sheetAxis(FoldAxis& best,const SheetPatch& a,int3 u,const SheetPatch& b,int3 v,V axis){
    float l=dot3(axis,axis);
    if(l<1.e-16f)return;
    axis=axis*rsqrtf(l);
    for(int j=0;j<2;++j){
        V opposite=axis*(-1.f);
        const float depth=-supportMin(a.p,u,axis)-supportMin(b.p,v,opposite);
        // Preserve the last separated ordering. Never infer a side from body centres.
        if(depth>=0.f&&depth<best.depth&&supportMin(a.old,u,axis)+supportMin(b.old,v,opposite)>=-1.e-6f)
            best={axis,depth};
        axis=opposite;
    }
}
__device__ bool sheetContact(SheetPatch& a,int3 u,SheetPatch& b,int3 v){
    if(!sheetCut(a.p,u,b.p,v)&&!sheetCut(b.p,v,a.p,u))return false;
    FoldAxis best={{},1.e10f};
    sheetAxis(best,a,u,b,v,cross3(faceEdge(a.old,u,0),faceEdge(a.old,u,1)));
    sheetAxis(best,a,u,b,v,cross3(faceEdge(b.old,v,0),faceEdge(b.old,v,1)));
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)
        sheetAxis(best,a,u,b,v,cross3(faceEdge(a.old,u,i),faceEdge(b.old,v,j)));
    if(best.depth>1.e9f)return false;
    const float wa=a.moving?(a.x[u.x].w+a.x[u.y].w+a.x[u.z].w):0.f;
    const float wb=b.moving?(b.x[v.x].w+b.x[v.y].w+b.x[v.z].w):0.f;
    if(wa+wb<=0.f)return false;
    const float t=wa/(wa+wb);
    const V relative=faceVelocity(a.v,u)-faceVelocity(b.v,v);
    const V dv=best.normal*fmaxf(0.f,-dot3(relative,best.normal));
    const V push=best.normal*fminf(.004f,best.depth+.00005f);
    if(wa>0.f)addPush(a.push,a.dv,a.hits,u,push*t,dv*t);
    if(wb>0.f)addPush(b.push,b.dv,b.hits,v,push*(t-1.f),dv*(t-1.f));
    return true;
}
extern "C" __global__ void __launch_bounds__(512) separateSheets(
    float4* xa,float4* va,float* sa,int na,int ma,float4* xb,float4* vb,float* sb,int nb,int mb){
    SheetPatch a={xa,va,sa,na,ma},b={xb,vb,sb,nb,mb};
    a.bind();b.bind();
    const int lane=threadIdx.x,n=na-1,m=nb-1;
    __shared__ V lows[200],highs[200];
    for(int pass=0;pass<3;pass++){
        a.prepare();b.prepare();__syncthreads();
        if(lane*8<m*m){
            int j=lane*8;
            V l=b.lo[j],h=b.hi[j];
            for(int k=j+1;k<min(j+8,m*m);k++){l=smaller(l,b.lo[k]);h=larger(h,b.hi[k]);}
            lows[lane]=l;highs[lane]=h;
        }
        __syncthreads();
        int changed=0;
        for(int i=lane;i<n*n;i+=blockDim.x){
            V l=a.lo[i],h=a.hi[i];
            for(int g=0;g*8<m*m;g++){
                V gl=lows[g],gh=highs[g];
                if(l.x>gh.x||l.y>gh.y||l.z>gh.z||h.x<gl.x||h.y<gl.y||h.z<gl.z)continue;
                for(int j=g*8;j<min(m*m,g*8+8);j++){
                    if(l.x>b.hi[j].x||l.y>b.hi[j].y||l.z>b.hi[j].z||h.x<b.lo[j].x||h.y<b.lo[j].y||h.z<b.lo[j].z)continue;
                    for(int r=0;r<2;r++)for(int s=0;s<2;s++)
                        changed|=sheetContact(a,faceAt(i,n,r),b,faceAt(j,m,s));
                }
            }
        }
        if(!__syncthreads_or(changed))break;
        a.apply();b.apply();__syncthreads();
    }
}
