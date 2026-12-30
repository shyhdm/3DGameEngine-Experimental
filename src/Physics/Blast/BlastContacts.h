#pragma once
#include <PxPhysicsAPI.h>
#include <unordered_map>
namespace engine::fracture {
constexpr unsigned tag=0x424c5354,fragmentTag=0x424c5346;
inline bool watched(unsigned value){return value==tag||value==fragmentTag;}
struct Impact {
    physx::PxVec3 point{0.f},impulse{0.f};
    float speed=0;
    // Approximate relative impact energy from solver impulse and effective mass.
    float energy()const{return .5f*impulse.magnitude()*speed;}
};
struct Contacts final:physx::PxSimulationEventCallback {
    std::unordered_map<const physx::PxShape*,Impact> hits;
    void onConstraintBreak(physx::PxConstraintInfo*,physx::PxU32)override{}
    void onWake(physx::PxActor**,physx::PxU32)override{}
    void onSleep(physx::PxActor**,physx::PxU32)override{}
    void onTrigger(physx::PxTriggerPair*,physx::PxU32)override{}
    void onAdvance(const physx::PxRigidBody*const*,const physx::PxTransform*,const physx::PxU32)override{}
    void onContact(const physx::PxContactPairHeader& h,const physx::PxContactPair* pairs,physx::PxU32 count)override{
        using namespace physx;
        if(h.flags&(PxContactPairHeaderFlag::eREMOVED_ACTOR_0|PxContactPairHeaderFlag::eREMOVED_ACTOR_1))return;
        float inv=0;
        for(auto* a:h.actors)if(auto* d=a->is<PxRigidDynamic>())inv+=d->getInvMass();
        // One callback covers one pair of actors. A fragment may land on
        // multiple convex pieces at once. Threshold their net impulse once.
        // Assembly parts use the ordinary tag and remain independent.
        struct ContactSum {
            PxVec3 impulse{0.f},position{0.f};
            const PxShape* shape=nullptr;
            float weight=0;
        } totals[2];
        auto record=[&](const PxShape* shape,PxVec3 position,PxVec3 impulse,float weight){
            float speed=impulse.magnitude()*inv;
            if(!(speed>3.f)||!(weight>0))return;
            auto& best=hits[shape];
            if(speed>best.speed)best={position/weight,impulse,speed};
        };
        for(unsigned i=0;i<count;i++){
            auto& p=pairs[i];
            if(p.flags&(PxContactPairFlag::eREMOVED_SHAPE_0|PxContactPairFlag::eREMOVED_SHAPE_1))continue;
            PxContactPairPoint points[64];unsigned n=p.extractContacts(points,64);
            PxVec3 impulse(0.f),pos(0.f);float weight=0;
            for(unsigned k=0;k<n;k++){
                float w=points[k].impulse.magnitude();
                impulse+=points[k].impulse;pos+=points[k].position*w;weight+=w;
            }
            if(!(weight>0))continue;
            for(unsigned j=0;j<2;j++){
                auto* shape=p.shapes[j];
                auto kind=shape->getSimulationFilterData().word3;
                if(kind==fragmentTag&&count>1){
                    auto& t=totals[j];
                    t.shape=shape;t.impulse+=(j?-impulse:impulse);
                    t.position+=pos;t.weight+=weight;
                }else if(watched(kind))record(shape,pos,j?-impulse:impulse,weight);
            }
        }
        for(auto& t:totals)if(t.shape)record(t.shape,t.position,t.impulse,t.weight);
    }
};
}
