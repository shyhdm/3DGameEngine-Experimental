#pragma once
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
    void begin(const PhysicsWorld& world){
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
            const auto& g=s.getGeometry();
            switch(g.getType()){
            case PxGeometryType::eBOX:{
                auto h=static_cast<const PxBoxGeometry&>(g).halfExtents;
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
        starts_.clear();
    }
};
class WallSweep {
    using Vec=physx::PxVec4;
    physx::PxCudaContextManager& cuda;
    CUmodule module=nullptr;
    CUfunction kernel=nullptr;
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
    } previous,shapes,planes;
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
        for(auto p:{previous.ptr,shapes.ptr,planes.ptr})if(p)ctx->memFree(p);
        if(module)ctx->moduleUnload(module);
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
    void finish(physx::PxParticleBuffer& b,const ColliderSweeps& frame,float radius){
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
        check(ctx->streamSynchronize(nullptr),"finish sweepWalls");
        b.raiseFlags(PxParticleBufferFlag::eUPDATE_POSITION);
        b.raiseFlags(PxParticleBufferFlag::eUPDATE_VELOCITY);
    }
};
}
