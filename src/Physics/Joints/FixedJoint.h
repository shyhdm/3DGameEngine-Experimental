#pragma once
#include "Physics/RigidBody/RigidBody.h"
#include <extensions/PxD6Joint.h>
namespace engine {
// Lock the current relative pose. Both actors must outlive this constraint.
class FixedJoint final {
public:
    FixedJoint(PhysicsWorld& world,RigidBody& parent,RigidBody& child) {
        auto* a=const_cast<physx::PxRigidActor*>(parent.GetActor());
        auto* b=const_cast<physx::PxRigidActor*>(child.GetActor());
        joint_.reset(physx::PxD6JointCreate(world.GetPhysics(),a,a->getGlobalPose().getInverse()*b->getGlobalPose(),b,physx::PxTransform(physx::PxIdentity)));
        if(!joint_)throw std::runtime_error("Cannot create fixed joint.");
    }
private:
    physics_detail::Owner<physx::PxD6Joint> joint_;
};
}
