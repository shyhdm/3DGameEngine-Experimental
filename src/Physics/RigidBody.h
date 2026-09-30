#pragma once
#include "Physics/PhysicsWorld.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace engine {
struct RigidBodyDesc {
    BodyShape shape=BodyShape::Box;
    glm::vec3 position{0};
    glm::quat rotation{1,0,0,0};
    // Model scale; sphere, capsule and torus require equal components.
    glm::vec3 size{1};
    float density=10;
    float staticFriction=0.6f,dynamicFriction=0.5f,restitution=0.15f;
    bool isStatic=false;
};

class RigidBody final {
public:
    RigidBody(PhysicsWorld& world,const RigidBodyDesc& desc)
        : state_(world.state_),size_(desc.size) {
        using namespace physx;
        const auto finite=[](glm::vec3 v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); };
        const float qLength=glm::dot(desc.rotation,desc.rotation);
        if(!finite(desc.position) || !finite(size_) || glm::any(glm::lessThanEqual(size_,glm::vec3{0})) ||
           !std::isfinite(qLength) || qLength<1e-12f || !std::isfinite(desc.density) || desc.density<=0 ||
           !std::isfinite(desc.staticFriction) || desc.staticFriction<0 ||
           !std::isfinite(desc.dynamicFriction) || desc.dynamicFriction<0 ||
           !std::isfinite(desc.restitution) || desc.restitution<0 || desc.restitution>1 ||
           (static_cast<unsigned>(desc.shape)>static_cast<unsigned>(BodyShape::Torus)))
            throw std::invalid_argument("Invalid rigid body description.");
        if((desc.shape==BodyShape::Sphere || desc.shape==BodyShape::Capsule || desc.shape==BodyShape::Torus) && (size_.x!=size_.y || size_.x!=size_.z))
            throw std::invalid_argument("Sphere, capsule and torus require uniform scale.");
        auto& physics=*state_->context->physics;
        const auto q=glm::normalize(desc.rotation);
        const PxTransform pose({desc.position.x,desc.position.y,desc.position.z},{q.x,q.y,q.z,q.w});
        if(desc.isStatic) actor_.reset(physics_detail::Require(physics.createRigidStatic(pose)));
        else actor_.reset(physics_detail::Require(physics.createRigidDynamic(pose)));
        physics_detail::Owner<PxMaterial> material(physics_detail::Require(
            physics.createMaterial(desc.staticFriction,desc.dynamicFriction,desc.restitution)));
        state_->collisions->Attach(*actor_,desc.shape,size_,*material);
        if(auto* dynamic=actor_->is<PxRigidDynamic>()) {
            CollisionLibrary::UpdateMass(*dynamic,desc.density);
            dynamic->setAngularDamping(0.2f);
            dynamic->setRigidBodyFlag(PxRigidBodyFlag::eENABLE_CCD,true);
        }
        state_->scene->addActor(*actor_);
    }
    RigidBody(const RigidBody&)=delete;
    RigidBody& operator=(const RigidBody&)=delete;
    RigidBody(RigidBody&&)=default;
    // Keep the old world's lifetime until its actor has been released.
    RigidBody& operator=(RigidBody&&)=delete;
    [[nodiscard]] glm::vec3 GetPosition() const {
        const auto p=actor_->getGlobalPose().p;
        return {p.x,p.y,p.z};
    }
    [[nodiscard]] glm::mat4 GetMatrix() const {
        const auto pose=actor_->getGlobalPose();
        const glm::quat q{pose.q.w,pose.q.x,pose.q.y,pose.q.z};
        return glm::scale(glm::translate(glm::mat4{1},glm::vec3{pose.p.x,pose.p.y,pose.p.z})*glm::mat4_cast(q),size_);
    }
    void SetVelocity(glm::vec3 velocity) {
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic) throw std::logic_error("Cannot set velocity on a static body.");
        if(!std::isfinite(velocity.x)||!std::isfinite(velocity.y)||!std::isfinite(velocity.z))
            throw std::invalid_argument("Velocity must be finite.");
        dynamic->setLinearVelocity({velocity.x,velocity.y,velocity.z});
    }
private:
    std::shared_ptr<physics_detail::WorldState> state_;
    glm::vec3 size_;
    physics_detail::Owner<physx::PxRigidActor> actor_;
};
} // namespace engine
