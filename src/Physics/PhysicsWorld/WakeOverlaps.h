#pragma once
#include <PxPhysicsAPI.h>

namespace engine {
inline void wakeDynamicOverlaps(physx::PxScene* scene,physx::PxBounds3 bounds) {
    using namespace physx;
    if(!scene||bounds.isEmpty()||!bounds.isFinite()||!scene->getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC))return;
    bounds.fattenFast(.1f);
    struct Wake final:PxOverlapCallback {
        PxOverlapHit buffer[64];
        Wake():PxOverlapCallback(buffer,64){}
        PxAgain processTouches(const PxOverlapHit* hits,PxU32 count)override {
            for(PxU32 i=0;i<count;++i)if(auto* body=hits[i].actor->is<PxRigidDynamic>();body&&!(body->getRigidBodyFlags()&PxRigidBodyFlag::eKINEMATIC))body->wakeUp();
            return true;
        }
        void finalizeQuery()override{processTouches(touches,nbTouches);}
    } wake;
    scene->overlap(PxBoxGeometry(bounds.getExtents()),PxTransform(bounds.getCenter()),wake,PxQueryFilterData(PxQueryFlag::eDYNAMIC|PxQueryFlag::eNO_BLOCK));
}
}
