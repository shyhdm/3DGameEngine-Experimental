#pragma once
#include "Physics/RigidBody/RigidBody.h"
#include <extensions/PxD6Joint.h>
namespace engine {
// Lock the current relative pose. Both actors must outlive this constraint.
class FixedJoint final {
public:
    static std::unique_ptr<FixedJoint> connect(PhysicsWorld& world,RigidBody& parent,RigidBody& child) {
        if(parent.GetActor()->is<physx::PxRigidStatic>()&&child.GetActor()->is<physx::PxRigidStatic>())return {};
        return std::make_unique<FixedJoint>(world,parent,child);
    }
    FixedJoint(PhysicsWorld& world,RigidBody& parent,RigidBody& child) {
        auto* a=const_cast<physx::PxRigidActor*>(parent.GetActor());
        auto* b=const_cast<physx::PxRigidActor*>(child.GetActor());
        joint_.reset(physx::PxD6JointCreate(world.GetPhysics(),a,a->getGlobalPose().getInverse()*b->getGlobalPose(),b,physx::PxTransform(physx::PxIdentity)));
        if(!joint_)throw std::runtime_error("Cannot create fixed joint.");
    }
private:
    physics_detail::Owner<physx::PxD6Joint> joint_;
};

// Direct rigid children of an opted-in hierarchy form a star around one real actor.
class FixedJointGroup final:public RigidBody::JointBinding {
    struct Member {
        RigidBody* body;
        std::uint64_t revision;
        physx::PxTransform rest;
        physx::PxRigidDynamic* dynamic;
        physx::PxU32 positions=0,velocities=0;
    };
    bool allDynamic_=true;
    glm::mat4 initialGroup{1.f};
    std::vector<Member> members_;
    std::vector<std::unique_ptr<FixedJoint>> joints_;
    physx::PxTransform initial_{physx::PxIdentity};
public:
    ~FixedJointGroup(){disconnect();}
    void disconnect()override {
        joints_.clear();
        for(auto& entry:members_){
            entry.body->jointBinding.reset();
            entry.body->restoreFamilyFilter();
            if(entry.dynamic)entry.dynamic->setSolverIterationCounts(entry.positions,entry.velocities);
        }
        members_.clear();
    }
    std::size_t count()const{return joints_.size();}
    bool matches(const std::vector<RigidBody*>& bodies)const {
        if(members_.size()!=bodies.size())return false;
        for(std::size_t i=0;i<bodies.size();++i)
            if(members_[i].body!=bodies[i]||members_[i].revision!=bodies[i]->poseRevision())return false;
        return true;
    }
    static std::shared_ptr<FixedJointGroup> bind(PhysicsWorld& world,const std::vector<RigidBody*>& bodies,const glm::mat4& group,std::uint64_t family) {
        auto result=std::make_shared<FixedJointGroup>();
        auto& base=*bodies.front();
        result->initial_=base.GetActor()->getGlobalPose();
        result->initialGroup=group;
        for(auto* body:bodies){
            body->disconnectJoints();
            auto* actor=const_cast<physx::PxRigidActor*>(body->GetActor());
            auto* dynamic=actor->is<physx::PxRigidDynamic>();
            auto& link=result->members_.emplace_back(Member{body,body->poseRevision(),result->initial_.getInverse()*actor->getGlobalPose(),dynamic});
            if(dynamic){
                dynamic->getSolverIterationCounts(link.positions,link.velocities);
                dynamic->setSolverIterationCounts(std::max(16u,link.positions),std::max(4u,link.velocities));
            }else result->allDynamic_=false;
            body->applyFamilyFilter(family,true);
            body->jointBinding=result;
            if(body!=&base)if(auto link=FixedJoint::connect(world,base,*body))result->joints_.push_back(std::move(link));
        }
        return result;
    }
    // PGS can leave visible seams for one frame on impact. Project only the
    // residual pose error of free dynamic stars. D6 still transfers impulses.
    void project()const {
        if(!allDynamic_||joints_.empty())return;
        for(const auto& m:members_)if(m.dynamic->getRigidBodyFlags().isSet(physx::PxRigidBodyFlag::eKINEMATIC))return;
        const auto base=members_.front().dynamic->getGlobalPose();
        for(std::size_t i=1;i<members_.size();++i){
            const auto& m=members_[i];
            const auto target=base*m.rest,actual=m.dynamic->getGlobalPose();
            const auto rotation=target.q*actual.q.getConjugate();
            if((target.p-actual.p).magnitudeSquared()>2.5e-7f||rotation.getImaginaryPart().magnitudeSquared()>1.e-8f)
                m.dynamic->setGlobalPose(target,false);
        }
    }
    glm::mat4 matrix()const {
        const auto delta=members_.front().body->GetActor()->getGlobalPose()*initial_.getInverse();
        return glm::translate(glm::mat4(1.f),glm::vec3(delta.p.x,delta.p.y,delta.p.z))*
            glm::mat4_cast(glm::quat(delta.q.w,delta.q.x,delta.q.y,delta.q.z))*initialGroup;
    }
};
}
