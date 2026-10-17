#include "SoftTransform.h"
#include "GuTetrahedronMesh.h"
namespace engine { namespace soft_detail {
namespace {
void transformRest(physx::PxDeformableVolume& body,const physx::PxMat33& inverse){
    using namespace physx;
    auto* aux=static_cast<Gu::DeformableVolumeAuxData*>(body.getDeformableVolumeAuxData());
    auto* simulationRest=aux->getGridModelRestPosesFast();
    for(PxU32 i=0;i<body.getSimulationMesh()->getNbTetrahedrons();++i)simulationRest[i]=simulationRest[i]*inverse;
    auto* collisionRest=aux->getRestPosesFast();
    for(PxU32 i=0;i<body.getCollisionMesh()->getNbTetrahedrons();++i)collisionRest[i]=collisionRest[i]*inverse;
}
}
void rotateRestFrame(physx::PxDeformableVolume& body,const physx::PxMat33& rotation){transformRest(body,rotation.getTranspose());}
void transform(physx::PxDeformableVolume& body,const physx::PxMat33& linear,const physx::PxVec3& offset,
    const physx::PxVec3& localScale,physx::PxVec4* positions,physx::PxVec4* velocities,
    physx::PxVec4* collision,physx::PxVec4* rest) {
    using namespace physx;
    for(PxU32 i=0;i<body.getSimulationMesh()->getNbVertices();++i){
        positions[i]=PxVec4(linear*positions[i].getXYZ()+offset,positions[i].w);
        velocities[i]=PxVec4(linear*velocities[i].getXYZ(),velocities[i].w);
    }
    for(PxU32 i=0;i<body.getCollisionMesh()->getNbVertices();++i){
        collision[i]=PxVec4(linear*collision[i].getXYZ()+offset,collision[i].w);
        rest[i]=PxVec4(rest[i].getXYZ().multiply(localScale),1.f);
    }
    // Dm' = A*Dm, so inverse(Dm') = inverse(Dm)*inverse(A).
    // Each body owns its auxiliary data; neighboring actors are unaffected.
    transformRest(body,linear.getInverse());
}
}}
