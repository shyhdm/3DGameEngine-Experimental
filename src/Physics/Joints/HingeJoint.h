#pragma once
#include "Physics/RigidBody/RigidBody.h"
#include <extensions/PxD6Joint.h>

namespace engine {
// Coordinates are local to each actor; for a null parent they are world coordinates.
// reference defines the zero-angle direction perpendicular to the hinge axis.
struct HingeFrame {
    glm::vec3 position{0},axis{1,0,0},reference{0,1,0};
};
struct HingeJointDesc {
    HingeFrame parent,child;
    float lowerDegrees=-100,upperDegrees=0;
    bool connectedCollision=false;
};
// Bodies and their world must outlive the joint. No model/prefab/GLB dependencies.
class HingeJoint final {
public:
    HingeJoint(PhysicsWorld& world,RigidBody* parent,RigidBody& child,const HingeJointDesc& desc) {
        using namespace physx;
        validateLimits(desc.lowerDegrees,desc.upperDegrees);
        auto* a=parent?const_cast<PxRigidActor*>(parent->GetActor()):nullptr;
        auto* b=const_cast<PxRigidActor*>(child.GetActor());
        if(a==b||(!b->is<PxRigidDynamic>()&&(!a||!a->is<PxRigidDynamic>())))throw std::invalid_argument("A hinge requires distinct actors and a dynamic body.");
        for(auto* actor:{a,b})if(actor&&actor->getScene()&&actor->getScene()!=&world.GetScene())throw std::invalid_argument("Hinge actors must belong to the same world.");
        const auto parentFrame=frame(desc.parent),childFrame=frame(desc.child);
        joint_.reset(PxD6JointCreate(world.GetPhysics(),a,parentFrame,b,childFrame));
        if(!joint_)throw std::runtime_error("Cannot create hinge joint.");
        joint_->setMotion(PxD6Axis::eTWIST,PxD6Motion::eLIMITED);
        setLimits(desc.lowerDegrees,desc.upperDegrees);
        setConnectedCollision(desc.connectedCollision);
    }
    HingeJoint(const HingeJoint&)=delete;
    HingeJoint& operator=(const HingeJoint&)=delete;
    HingeJoint(HingeJoint&&)=default;
    HingeJoint& operator=(HingeJoint&&)=default;
    void setLimits(float lowerDegrees,float upperDegrees) {
        validateLimits(lowerDegrees,upperDegrees);
        joint_->setTwistLimit(physx::PxJointAngularLimitPair(glm::radians(lowerDegrees),glm::radians(upperDegrees)));
    }
    void setFrames(const HingeFrame& parent,const HingeFrame& child) {
        const auto a=frame(parent),b=frame(child);
        joint_->setLocalPose(physx::PxJointActorIndex::eACTOR0,a);
        joint_->setLocalPose(physx::PxJointActorIndex::eACTOR1,b);
    }
    void setConnectedCollision(bool enabled) {joint_->setConstraintFlag(physx::PxConstraintFlag::eCOLLISION_ENABLED,enabled);}
    float lowerDegrees() const {return glm::degrees(joint_->getTwistLimit().lower);}
    float upperDegrees() const {return glm::degrees(joint_->getTwistLimit().upper);}
    float angleDegrees() const {return glm::degrees(joint_->getTwistAngle());}
    physx::PxTransform parentFrame() const {return joint_->getLocalPose(physx::PxJointActorIndex::eACTOR0);}
    physx::PxTransform childFrame() const {return joint_->getLocalPose(physx::PxJointActorIndex::eACTOR1);}
private:
    physics_detail::Owner<physx::PxD6Joint> joint_;
    static void validateLimits(float lower,float upper) {
        if(!std::isfinite(lower)||!std::isfinite(upper)||lower>=upper||lower<=-180||upper>=180)throw std::invalid_argument("Hinge limits must satisfy -180 < lower < upper < 180 degrees.");
    }
public:
    static physx::PxTransform frame(const HingeFrame& value) {
        const auto finite=[](glm::vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
        if(!finite(value.position)||!finite(value.axis)||!finite(value.reference)||glm::dot(value.axis,value.axis)<1e-12f)throw std::invalid_argument("Invalid hinge frame.");
        const auto x=glm::normalize(value.axis);auto y=value.reference-x*glm::dot(value.reference,x);
        if(glm::dot(y,y)<1e-12f)throw std::invalid_argument("Hinge reference must not be parallel to its axis.");
        y=glm::normalize(y);const auto z=glm::cross(x,y);
        const physx::PxMat33 basis({x.x,x.y,x.z},{y.x,y.y,y.z},{z.x,z.y,z.z});
        return {{value.position.x,value.position.y,value.position.z},physx::PxQuat(basis).getNormalized()};
    }
};
} // namespace engine
