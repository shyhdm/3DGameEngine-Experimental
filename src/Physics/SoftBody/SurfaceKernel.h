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
    const V center={reduce(p.x)/n,reduce(p.y)/n,reduce(p.z)/n};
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
