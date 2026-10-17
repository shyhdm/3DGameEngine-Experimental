#pragma once
#include <PxPhysicsAPI.h>
namespace engine { namespace soft_detail {
// Reorients the rest frame without moving any deformed vertices. Actor must be outside its scene.
void rotateRestFrame(physx::PxDeformableVolume& body,const physx::PxMat33& rotation);
// Updates both vertex buffers and FEM inverse rest matrices. Actor must be outside its scene.
void transform(physx::PxDeformableVolume& body,const physx::PxMat33& linear,const physx::PxVec3& offset,
    const physx::PxVec3& localScale,physx::PxVec4* positions,physx::PxVec4* velocities,
    physx::PxVec4* collision,physx::PxVec4* rest);
}}
