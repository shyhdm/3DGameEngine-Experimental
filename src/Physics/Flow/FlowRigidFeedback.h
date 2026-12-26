#pragma once
#include "FlowContext.h"
#include "Gpu/FlowRigid.hlsl.h"
#include <PxPhysicsAPI.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace engine::gas {
// Only live actors are dereferenced. Readback carries object IDs and address
// tokens, never ownership or a pointer to be called after a scene edit.
class FlowRigidFeedback {
    using Vec=physx::PxVec3;
    using Body=physx::PxRigidDynamic;
    using Key=std::pair<std::uint64_t,std::uintptr_t>;
    struct Probe { NvFlowFloat4 positionArea,normal,velocity,arm; };
    struct Result { NvFlowFloat4 force,torque; };
    static_assert(sizeof(Probe)==64&&sizeof(Result)==32);
    struct Target {Key key;Vec center;};
    struct Load {Vec center,force{0.f},torque{0.f};};
    struct Slot {
        NvFlowBuffer *upload=nullptr,*readback=nullptr;
        size_t capacity=0;
        NvFlowUint64 frame=0;
        std::vector<Target> targets;
    };
    FlowContext& flow_;
    NvFlowComputePipeline* pipeline_=nullptr;
    std::array<Slot,4> slots_{};
    std::map<Key,Body*> live_;
    std::map<Key,Load> loads_;
    std::vector<Probe> probes_;
    std::vector<physx::PxShape*> shapes_;
    NvFlowUint64 last_=0;
    float age_=0;
    static NvFlowFloat4 pack(Vec v,float w=0){return {v.x,v.y,v.z,w};}
    static Vec xyz(NvFlowFloat4 v){return Vec(v.x,v.y,v.z);}
    void release(Slot& slot){
        auto& api=flow_.Interface();
        if(slot.upload)api.destroyBuffer(flow_.Context(),slot.upload);
        if(slot.readback)api.destroyBuffer(flow_.Context(),slot.readback);
        slot={};
    }
    void poll(){
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        const auto done=api.getLastFrameCompleted(ctx);
        Slot* latest=nullptr;
        for(auto& s:slots_)if(!s.targets.empty()&&s.frame<=done&&s.frame>last_&&(!latest||s.frame>latest->frame))latest=&s;
        if(!latest)return;
        auto* src=static_cast<const Result*>(api.mapBuffer(ctx,latest->readback));
        if(!src)throw std::runtime_error("Flow rigid readback failed");
        loads_.clear();
        for(size_t i=0;i<latest->targets.size();++i){
            auto& target=latest->targets[i];
            const auto f=xyz(src[i].force),t=xyz(src[i].torque);
            if(!f.isFinite()||!t.isFinite())continue;
            auto& sum=loads_[target.key];
            sum.center=target.center;sum.force+=f;sum.torque+=t;
        }
        api.unmapBuffer(ctx,latest->readback);
        last_=latest->frame;age_=0;
        for(auto& s:slots_)if(s.frame<=last_)s.targets.clear();
    }
    // Integrate one projected patch per quadrant of each box face. For curved
    // or convex shapes, project onto the real surface with local-space rays.
    bool sample(Body& actor,physx::PxShape& shape,Vec center,const NvFlowSparseParams& grid){
        using namespace physx;
        const auto& geom=shape.getGeometry();
        auto type=geom.getType();
        if(type!=PxGeometryType::eBOX&&type!=PxGeometryType::eSPHERE&&
           type!=PxGeometryType::eCAPSULE&&type!=PxGeometryType::eCONVEXMESH)return false;
        auto pose=actor.getGlobalPose()*shape.getLocalPose();
        PxBounds3 bounds;
        if(!PxGeometryQuery::computeGeomBounds(bounds,geom,PxTransform(PxIdentity)))return false;
        Vec c=bounds.getCenter(),h=bounds.getExtents(),pos=pose.transform(c);
        bool nearGas=false;
        for(unsigned i=0;i<grid.layerCount;++i){
            const auto& l=grid.layers[i];if(!l.numLocations)continue;
            Vec size(l.blockSizeWorld.x,l.blockSizeWorld.y,l.blockSizeWorld.z);
            Vec lo(float(l.locationMin.x),float(l.locationMin.y),float(l.locationMin.z));
            Vec hi(float(l.locationMax.x),float(l.locationMax.y),float(l.locationMax.z));
            PxBounds3 region((lo-Vec(1)).multiply(size),(hi+Vec(2)).multiply(size));
            region.fattenFast(h.magnitude());
            if(region.contains(pos)){nearGas=true;break;}
        }
        if(!nearGas)return false;
        const auto linear=actor.getLinearVelocity(),angular=actor.getAngularVelocity();
        for(int a=0;a<3;++a)for(float sign:{-1.f,1.f}){
            int b=(a+1)%3,d=(a+2)%3;
            Vec n(0.f);n[a]=sign;
            for(float u:{-.5f,.5f})for(float v:{-.5f,.5f}){
                Vec local=c+n*h[a];local[b]+=u*h[b];local[d]+=v*h[d];
                float area=h[b]*h[d];
                Vec normal=n;
                if(type!=PxGeometryType::eBOX){
                    PxGeomRaycastHit hit;
                    if(!PxGeometryQuery::raycast(local+n*.001f,-n,geom,PxTransform(PxIdentity),
                        2*h[a]+.002f,PxHitFlag::eDEFAULT,1,&hit)){probes_.push_back({});continue;}
                    local=hit.position;normal=hit.normal;
                    // Partition surface area between the three projections.
                    area*=std::abs(normal[a]);
                }
                Vec p=pose.transform(local),r=p-center;
                probes_.push_back({pack(p,area),pack(pose.rotate(normal)),pack(linear+angular.cross(r)),pack(r)});
            }
        }
        return true;
    }
public:
    explicit FlowRigidFeedback(FlowContext& flow):flow_(flow){}
    ~FlowRigidFeedback(){
        for(auto& s:slots_)release(s);
        if(pipeline_)flow_.Interface().destroyComputePipeline(flow_.Context(),pipeline_);
    }
    void begin(){live_.clear();}
    void add(std::uint64_t id,const physx::PxRigidActor* actor,physx::PxScene& scene){
        using namespace physx;
        auto* a=const_cast<PxRigidActor*>(actor)->is<PxRigidDynamic>();
        if(a&&a->getScene()==&scene&&!(a->getActorFlags()&PxActorFlag::eDISABLE_SIMULATION)&&
           !(a->getRigidBodyFlags()&PxRigidBodyFlag::eKINEMATIC))
            live_.emplace(Key{id,reinterpret_cast<std::uintptr_t>(a)},a);
    }
    bool active()const{return !live_.empty();}
    void invalidate(){loads_.clear();for(auto& slot:slots_)slot.targets.clear();}
    void apply(float dt){
        if(!active()||!(dt>0))return;
        poll();age_+=dt;
        if(age_>.10f)return;
        for(auto [key,a]:live_){
            auto it=loads_.find(key);if(it==loads_.end())continue;
            const auto& load=it->second;
            auto com=a->getGlobalPose()*a->getCMassLocalPose();
            if((com.p-load.center).magnitudeSquared()>1.f)continue;
            Vec f=load.force,t=load.torque;
            if(!f.isFinite()||!t.isFinite())continue;
            // Bound the response of very light bodies to delayed samples.
            float accel=f.magnitude()/a->getMass();
            float angular=com.rotateInv(t).multiply(a->getMassSpaceInvInertiaTensor()).magnitude();
            if(!std::isfinite(accel+angular)||(accel<.005f&&angular<.01f))continue;
            a->addForce(f*(80.f/std::max(80.f,accel)));
            a->addTorque(t*(160.f/std::max(160.f,angular)));
        }
    }
    template<class Dispatch>
    void submit(const NvFlowSparseParams& grid,NvFlowResource (&resources)[8],Dispatch dispatch){
        if(!active())return;
        poll();
        auto& api=flow_.Interface();auto* ctx=flow_.Context();
        auto done=api.getLastFrameCompleted(ctx);
        auto it=std::find_if(slots_.begin(),slots_.end(),[&](auto& s){return s.frame<=done;});
        if(it==slots_.end())return; // Never stall the queue for feedback.
        auto& slot=*it;slot.targets.clear();probes_.clear();
        for(auto [key,a]:live_){
            Vec center=a->getGlobalPose().transform(a->getCMassLocalPose().p);
            shapes_.resize(a->getNbShapes());
            a->getShapes(shapes_.data(),physx::PxU32(shapes_.size()));
            for(auto* shape:shapes_)if((shape->getFlags()&physx::PxShapeFlag::eSIMULATION_SHAPE)&&
                sample(*a,*shape,center,grid))slot.targets.push_back({key,center});
        }
        if(probes_.empty()){invalidate();return;}
        size_t count=slot.targets.size();
        NvFlowBufferDesc desc{};
        if(slot.capacity<count){
            auto targets=std::move(slot.targets);release(slot);slot.targets=std::move(targets);
            slot.capacity=std::max<size_t>(8,count);
            desc.structureStride=sizeof(Probe);desc.sizeInBytes=sizeof(Probe)*24*slot.capacity;
            desc.usageFlags=eNvFlowBufferUsage_structuredBuffer;
            slot.upload=api.createBuffer(ctx,eNvFlowMemoryType_upload,&desc);
            desc.structureStride=sizeof(Result);desc.sizeInBytes=sizeof(Result)*slot.capacity;
            desc.usageFlags=eNvFlowBufferUsage_bufferCopyDst;
            slot.readback=api.createBuffer(ctx,eNvFlowMemoryType_readback,&desc);
        }
        void* mapped=slot.upload&&slot.readback?api.mapBuffer(ctx,slot.upload):nullptr;
        if(!mapped)throw std::runtime_error("Flow rigid buffer allocation failed");
        std::memcpy(mapped,probes_.data(),sizeof(Probe)*probes_.size());
        api.unmapBuffer(ctx,slot.upload);
        desc.structureStride=sizeof(Result);desc.sizeInBytes=sizeof(Result)*count;
        desc.usageFlags=eNvFlowBufferUsage_rwStructuredBuffer|eNvFlowBufferUsage_bufferCopySrc;
        auto* output=api.getBufferTransient(ctx,&desc);
        if(!output)throw std::runtime_error("Flow rigid scratch allocation failed");
        resources[5].bufferTransient=api.registerBufferAsTransient(ctx,slot.upload);
        resources[7].bufferTransient=output;
        const NvFlowDescriptorType types[]={eNvFlowDescriptorType_constantBuffer,eNvFlowDescriptorType_structuredBuffer,
            eNvFlowDescriptorType_texture,eNvFlowDescriptorType_texture,eNvFlowDescriptorType_structuredBuffer,
            eNvFlowDescriptorType_structuredBuffer,eNvFlowDescriptorType_sampler,eNvFlowDescriptorType_rwStructuredBuffer};
        dispatch(pipeline_,FlowRigidForce,types,resources,NvFlowUint3{NvFlowUint(std::min<size_t>(65535,count)),NvFlowUint((count+65534)/65535),1});
        NvFlowPassCopyBufferParams copy{0,0,desc.sizeInBytes,output,api.registerBufferAsTransient(ctx,slot.readback),"Flow rigid readback"};
        api.addPassCopyBuffer(ctx,&copy);
        slot.frame=api.getCurrentFrame(ctx);
    }
};
}
