#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Tools/Camera.h"
#include <functional>

namespace engine {

// 必须先于被选中的刚体销毁；使用世界锚点的弹簧关节，不直接修改刚体位置。
class MousePicker
{
public:
    ~MousePicker() { Clear(); }
    MousePicker() = default;
    MousePicker(const MousePicker&) = delete;
    MousePicker& operator=(const MousePicker&) = delete;

    static bool MakeRay(const Camera& camera, double x, double y, int width, int height, glm::vec3& direction)
    {
        if (width <= 0 || height <= 0 || !std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= width || y >= height) return false;
        glm::vec4 p = glm::inverse(camera.projection(float(width) / height) * camera.view()) *
            glm::vec4(float(2 * x / width - 1), float(1 - 2 * y / height), 1, 1);
        if (std::abs(p.w) < 0.000001f) return false;
        direction = glm::normalize(glm::vec3(p) / p.w - camera.position);
        return std::isfinite(direction.x) && std::isfinite(direction.y) && std::isfinite(direction.z);
    }

    void Configure(float strength,float damping,float forceLimit) {
        const auto valid=[](float value,float previous,float maximum) {
            return std::isfinite(value)?std::clamp(value,0.0f,maximum):previous;
        };
        strength=valid(strength,strength_,2000); damping=valid(damping,damping_,200); forceLimit=valid(forceLimit,forceLimit_,10000);
        if(strength==strength_ && damping==damping_ && forceLimit==forceLimit_) return;
        strength_=strength; damping_=damping; forceLimit_=forceLimit;
        if(joint && selected) ApplyDrive();
    }
    bool Begin(PhysicsWorld& world, glm::vec3 origin, glm::vec3 direction,const std::function<physx::PxRigidDynamic*(const physx::PxRaycastHit&)>& target={})
    {
        using namespace physx;
        Clear();
        PxVec3 ray(direction.x, direction.y, direction.z);
        if (!ray.isFinite() || ray.magnitudeSquared() < 0.000001f) return false;
        ray.normalize();
        PxRaycastBuffer hit;
        // 包括静态地面，使被地面挡住的物体不能穿透选中。
        if (!world.GetScene().raycast(PxVec3(origin.x, origin.y, origin.z), ray, 100.0f, hit) || !hit.hasBlock) return false;
        auto* body = target?target(hit.block):hit.block.actor->is<PxRigidDynamic>();
        return BeginAt(world,body,{hit.block.position.x,hit.block.position.y,hit.block.position.z},hit.block.distance);
    }
    bool BeginAt(PhysicsWorld& world,physx::PxRigidDynamic* body,glm::vec3 point,float hitDistance) {
        using namespace physx;Clear();
        if (!body || body->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC)) return false;
        const PxVec3 hit(point.x,point.y,point.z);const auto pose=body->getGlobalPose();
        joint=PxD6JointCreate(world.GetPhysics(),nullptr,PxTransform(hit),body,PxTransform(pose.transformInv(hit)));
        if(!joint)throw std::runtime_error("Cannot create mouse drag joint.");
        for(int axis=0;axis<6;++axis)joint->setMotion(static_cast<PxD6Axis::Enum>(axis),PxD6Motion::eFREE);
        selected=body;ApplyDrive();distance=hitDistance;body->wakeUp();return true;
    }

    void Move(glm::vec3 origin, glm::vec3 direction)
    {
        if (!joint) return;
        glm::vec3 target = origin + direction * distance;
        physx::PxVec3 p(target.x, target.y, target.z);
        if (!p.isFinite()) return;
        joint->setLocalPose(physx::PxJointActorIndex::eACTOR0, physx::PxTransform(p));
        selected->wakeUp();
    }

    void ReleaseDrag() { if (joint) { joint->release(); joint = nullptr; } }
    void Clear() { ReleaseDrag(); selected = nullptr; }
    void Forget(const physx::PxRigidActor* actor) { if (selected == actor) Clear(); }
    const physx::PxRigidActor* GetSelected() const { return selected; }
    bool IsDragging() const { return joint != nullptr; }

private:
    float strength_=120,damping_=22,forceLimit_=200;
    void ApplyDrive() {
        const float mass=selected->getMass();
        const physx::PxD6JointDrive drive(strength_*mass,damping_*mass,forceLimit_*mass);
        joint->setDrive(physx::PxD6Drive::eX,drive);
        joint->setDrive(physx::PxD6Drive::eY,drive);
        joint->setDrive(physx::PxD6Drive::eZ,drive);
    }
    physx::PxRigidDynamic* selected = nullptr;
    physx::PxD6Joint* joint = nullptr;
    float distance = 0;
};

} // namespace engine
