#pragma once
#include "ParticleTypes.h"
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "WallSweepKernelPtx.h"
#include <extensions/PxCudaHelpersExt.h>
#include <cudamanager/PxCudaContext.h>
#include <utility>
#include <map>

namespace engine::particles {
// No ownership of actors across simulate/fetch. Match the same instance of a
// shared shape on its owning actor, and discard removed shapes after fetch.
class ColliderSweeps {
    using Vec=physx::PxVec4;
    using Key=std::pair<const physx::PxRigidActor*,const physx::PxShape*>;
    std::map<Key,physx::PxTransform> starts_;
    std::map<const physx::PxRigidActor*,float> wetting_;
    std::map<const physx::PxShape*,float> shapeWet_;
    bool hasWet_=false;
    struct Frame{
        Vec x,y,z;
        explicit Frame(physx::PxTransform t):x(t.q.getBasisVector0(),t.p.x),
            y(t.q.getBasisVector1(),t.p.y),z(t.q.getBasisVector2(),t.p.z){}
    };
    struct Sweep{Frame start,end;Vec velocity,omega,rotation;unsigned first,count;float radius,length;};
    static_assert(sizeof(Sweep)==10*16);
    std::vector<Sweep> shapes_;
    std::vector<Vec> planes_;
    friend class WallSweep;
    static bool supported(physx::PxGeometryType::Enum t){
        using T=physx::PxGeometryType;
        return t==T::eBOX||t==T::ePLANE||t==T::eSPHERE||t==T::eCAPSULE||t==T::eCONVEXMESH;
    }
public:
    void wetShape(const physx::PxShape* s,float value){shapeWet_[s]=value>=0?1.f+2.f*value:0.f;}
    void wet(const physx::PxRigidActor* a,float value){
        if(a&&value>=0)wetting_[a]=1.f+2.f*value;
    }
    void begin(const PhysicsWorld& world){
        shapeWet_.clear();wetting_.clear();hasWet_=false;
        starts_.clear();shapes_.clear();planes_.clear();
        world.ForEachRigidShape([&](const physx::PxRigidActor& a,const physx::PxShape& s){
            if(supported(s.getGeometry().getType()))starts_.emplace(Key{&a,&s},a.getGlobalPose()*s.getLocalPose());
        });
    }
    bool active()const{return !starts_.empty();}
    void finish(const PhysicsWorld& world){
        using namespace physx;
        if(!active())return;
        world.ForEachRigidShape([&](const PxRigidActor& a,const PxShape& s){
            auto it=starts_.find({&a,&s});
            if(it==starts_.end())return;
            const auto end=a.getGlobalPose()*s.getLocalPose();
            PxVec3 w(0.f),u(0.f);
            if(auto* body=a.is<PxRigidDynamic>()){
                w=body->getAngularVelocity();
                const auto com=a.getGlobalPose()*body->getCMassLocalPose();
                u=body->getLinearVelocity()+w.cross(end.p-com.p);
            }
            // Transform start-frame vectors to the final local basis. Keep the
            // shortest quaternion arc and subdivide large angular steps.
            auto q=(end.q.getConjugate()*it->second.q).getNormalized();
            if(q.w<0)q=-q;
            const float angle=2.f*std::acos(std::clamp(q.w,0.f,1.f));
            const float steps=std::max(1.f,std::ceil(angle/.10f));
            Sweep item{Frame(it->second),Frame(end),Vec(u,steps),Vec(w,0),Vec(q.x,q.y,q.z,q.w),unsigned(planes_.size()),0,0,0};
            // omega.w is unused by CCD. Zero disables the contact-line kernel.
            if(auto part=shapeWet_.find(&s);part!=shapeWet_.end()){
                item.omega.w=part->second;hasWet_|=part->second>0;
            }else if(auto wet=wetting_.find(&a);wet!=wetting_.end()){
                item.omega.w=wet->second;hasWet_=true;
            }
            const auto& g=s.getGeometry();
            switch(g.getType()){
            case PxGeometryType::eBOX:{
                auto h=static_cast<const PxBoxGeometry&>(g).halfExtents;
                // Box-only fast rejection. Round shapes use positive radius.
                int axis=h.x<h.y?0:1;
                if(h.z<h[axis])axis=2;
                item.radius=-float(axis+1);item.length=h[axis];
                for(int i=0;i<3;++i){
                    PxVec3 n(0.f);n[i]=1;
                    planes_.emplace_back(n,h[i]);planes_.emplace_back(-n,h[i]);
                }
                break;
            }
            case PxGeometryType::ePLANE:planes_.emplace_back(1.f,0.f,0.f,0.f);break;
            case PxGeometryType::eSPHERE:item.radius=static_cast<const PxSphereGeometry&>(g).radius;break;
            case PxGeometryType::eCAPSULE:{
                const auto& c=static_cast<const PxCapsuleGeometry&>(g);
                item.radius=c.radius;item.length=c.halfHeight;break;
            }
            case PxGeometryType::eCONVEXMESH:{
                const auto& c=static_cast<const PxConvexMeshGeometry&>(g);
                const auto invT=c.scale.toMat33().getInverse().getTranspose();
                for(unsigned j=0;j<c.convexMesh->getNbPolygons();++j){
                    PxHullPolygon face;
                    if(!c.convexMesh->getPolygonData(j,face)){planes_.resize(item.first);return;}
                    auto n=invT*PxVec3(face.mPlane[0],face.mPlane[1],face.mPlane[2]);
                    float length=n.normalize();
                    if(!(length>0)){planes_.resize(item.first);return;}
                    planes_.emplace_back(n,-face.mPlane[3]/length);
                }
                break;
            }
            default:return;
            }
            item.count=unsigned(planes_.size())-item.first;
            if(item.count||item.radius>0)shapes_.push_back(item);
        });
        starts_.clear();wetting_.clear();
    }
};
class WallSweep {
    using Vec=physx::PxVec4;
    physx::PxCudaContextManager& cuda;
    CUmodule module=nullptr;
    CUfunction kernel=nullptr,probe=nullptr,buildWet=nullptr,applyWet=nullptr;
    struct Storage{
        CUdeviceptr ptr=0;
        size_t bytes=0;
        void reserve(physx::PxCudaContext* ctx,size_t required){
            if(bytes>=required)return;
            CUdeviceptr next=0;
            CudaDiagnostics::check(ctx->memAlloc(&next,required).value,"wall sweep allocation");
            if(ptr)ctx->memFree(ptr);
            ptr=next;bytes=required;
        }
    } previous,shapes,planes,grid,bins;
    unsigned recorded=0,bufferId=0;
    static void check(physx::PxCUresult code,const char* where){
        CudaDiagnostics::check(code.value,where);
    }
public:
    explicit WallSweep(physx::PxCudaContextManager& c):cuda(c){}
    WallSweep(const WallSweep&)=delete;
    ~WallSweep(){
        physx::PxScopedCudaLock lock(cuda);
        auto* ctx=cuda.getCudaContext();
        ctx->streamSynchronize(nullptr);
        for(auto p:{previous.ptr,shapes.ptr,planes.ptr,grid.ptr,bins.ptr})if(p)ctx->memFree(p);
        if(module)ctx->moduleUnload(module);
    }
    struct StepSample{float speed;unsigned peak;float occupancy;};
    StepSample measure(physx::PxParticleBuffer& b,float diameter){
        const unsigned n=b.getNbActiveParticles();
        if(!n)return {};
        if(n>b.getMaxParticles()||n>IndexCapacity||!(diameter>0))throw std::runtime_error("Invalid step sample");
        physx::PxScopedCudaLock lock(cuda);
        auto* ctx=cuda.getCudaContext();
        if(!module)check(ctx->moduleLoadDataEx(&module,wallSweepPtx,0,nullptr,nullptr),"load step probe");
        if(!probe)check(ctx->moduleGetFunction(&probe,module,"measureGrainPressure"),"resolve step probe");
        auto p=b.getPositionInvMasses(),v=b.getVelocities();
        if(!p||!v)throw std::runtime_error("Missing PBD sample buffer");
        unsigned slots=256;
        while(slots<2*n)slots*=2;
        const size_t bytes=(slots+4ull)*sizeof(unsigned);
        bins.reserve(ctx,bytes);
        auto grid=bins.ptr,stats=grid+slots*sizeof(unsigned);
        float inverse=1.f/(1.98f*diameter);
        unsigned mask=slots-1,count=n;
        check(ctx->memsetD32Async(grid,0,slots+4,nullptr),"clear step bins");
        void* args[]={&p,&v,&count,&inverse,&mask,&grid,&stats};
        check(ctx->launchKernel(probe,(n+255)/256,1,1,256,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__),"launch step probe");
        struct Result{float speedSquared;unsigned peak,sum,overflow;} result{};
        static_assert(sizeof(result)==16);
        check(ctx->memcpyDtoH(&result,stats,sizeof(result)),"read step metrics");
        // Sum of (2*k-1) on insertion is sum(cellCount^2).
        return {std::sqrt(result.speedSquared),result.overflow?256u:result.peak,float(result.sum)/n};
    }

    void begin(physx::PxParticleBuffer& b){
        recorded=0;
        physx::PxScopedCudaLock lock(cuda);
        auto* ctx=cuda.getCudaContext();
        const auto count=b.getNbActiveParticles();
        if(!count)return;
        if(count>b.getMaxParticles()||!b.getPositionInvMasses())throw std::runtime_error("Invalid sweep source");
        if(!module)check(ctx->moduleLoadDataEx(&module,wallSweepPtx,0,nullptr,nullptr),"load sweep");
        if(!kernel)check(ctx->moduleGetFunction(&kernel,module,"sweepWalls"),"resolve sweep");
        previous.reserve(ctx,sizeof(Vec)*count);
        check(ctx->memcpyDtoDAsync(previous.ptr,reinterpret_cast<CUdeviceptr>(b.getPositionInvMasses()),sizeof(Vec)*count,nullptr),"copy sweep start");
        check(ctx->streamSynchronize(nullptr),"before particle simulate");
        recorded=count;bufferId=b.getUniqueId();
    }
    CUdeviceptr start(physx::PxParticleBuffer& b)const{
        if(!recorded)return 0;
        if(recorded!=b.getNbActiveParticles()||bufferId!=b.getUniqueId()||sizeof(Vec)*recorded>previous.bytes)
            throw std::runtime_error("Stale particle snapshot");
        return previous.ptr;
    }
    void finish(physx::PxParticleBuffer& b,const ColliderSweeps& frame,float radius,float dt=0,float tension=0){
        using namespace physx;
        unsigned count=std::exchange(recorded,0u);
        if(!count||frame.shapes_.empty())return;
        if(count!=b.getNbActiveParticles()||count>b.getMaxParticles()||bufferId!=b.getUniqueId())
            throw std::runtime_error("Particle buffer changed during sweep");
        PxScopedCudaLock lock(cuda);
        auto* ctx=cuda.getCudaContext();
        check(ctx->streamSynchronize(nullptr),"after particle fetch, before sweep");
        auto p=b.getPositionInvMasses(),v=b.getVelocities();
        if(!p||!v||previous.bytes<sizeof(Vec)*count)throw std::runtime_error("Missing sweep target");
        unsigned ns=unsigned(frame.shapes_.size()),np=unsigned(frame.planes_.size());
        const auto sb=sizeof(ColliderSweeps::Sweep)*ns,pb=sizeof(Vec)*np;
        shapes.reserve(ctx,sb);planes.reserve(ctx,pb);
        check(ctx->memcpyHtoD(shapes.ptr,frame.shapes_.data(),sb),"upload collision shapes");
        if(pb)check(ctx->memcpyHtoD(planes.ptr,frame.planes_.data(),pb),"upload collision planes");
        void* args[]={&previous.ptr,&p,&v,&count,&shapes.ptr,&ns,&planes.ptr,&np,&radius};
        check(ctx->launchKernel(kernel,(count+255)/256,1,1,256,1,1,0,nullptr,args,nullptr,__FILE__,__LINE__),"launch sweepWalls");
        if(frame.hasWet_&&dt>0&&tension>0&&radius>0){
            if(!buildWet)check(ctx->moduleGetFunction(&buildWet,module,"wetGrid"),"resolve wetGrid");
            if(!applyWet)check(ctx->moduleGetFunction(&applyWet,module,"wetContact"),"resolve wetContact");
            unsigned slots=256;
            while(slots<count)slots*=2;
            grid.reserve(ctx,(size_t(slots)+count)*sizeof(unsigned));
            auto next=grid.ptr+slots*sizeof(unsigned);
            unsigned mask=slots-1;
            check(ctx->memsetD32Async(grid.ptr,0xffffffffu,slots,nullptr),"clear wetGrid");
            void* build[]={&p,&count,&radius,&grid.ptr,&next,&mask};
            check(ctx->launchKernel(buildWet,(count+255)/256,1,1,256,1,1,0,nullptr,build,nullptr,__FILE__,__LINE__),"wetGrid");
            void* wet[]={&p,&v,&count,&radius,&grid.ptr,&next,&mask,&shapes.ptr,&ns,&planes.ptr,&np,&dt,&tension};
            check(ctx->launchKernel(applyWet,(count+127)/128,1,1,128,1,1,0,nullptr,wet,nullptr,__FILE__,__LINE__),"wetContact");
        }
        check(ctx->streamSynchronize(nullptr),"finish sweepWalls");
        b.raiseFlags(PxParticleBufferFlag::eUPDATE_POSITION);
        b.raiseFlags(PxParticleBufferFlag::eUPDATE_VELOCITY);
    }
};
}
