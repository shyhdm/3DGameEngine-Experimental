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
    // Preserve base actor identity for picking and editor tools. Other actors are
    // off-scene editor representations. Only the attached shapes simulate.
    struct Compound {
        physx::PxRigidDynamic* root;
        physx::PxTransform originalCom;
        physx::PxVec3 originalInertia;
        float originalMass;
        std::vector<physx::PxShape*> attached;
        explicit Compound(physx::PxRigidDynamic* a):root(a),originalCom(a->getCMassLocalPose()),
            originalInertia(a->getMassSpaceInertiaTensor()),originalMass(a->getMass()){}
        ~Compound(){for(auto* shape:attached)root->detachShape(*shape);}
    };
    std::unique_ptr<Compound> compound_;
    bool makeCompound(PhysicsWorld& world){
        using namespace physx;
        if(!allDynamic_)return false;
        auto* root=members_.front().dynamic;
        size_t shapeCount=0;
        for(auto& m:members_){
            auto* a=m.dynamic;
            if(!a->getNbShapes()||a->getScene()!=&world.GetScene()||a->getNbConstraints()||
               a->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC)||a->getRigidDynamicLockFlags()||
               a->getActorFlags()!=root->getActorFlags()||a->getRigidBodyFlags()!=root->getRigidBodyFlags()||
               a->getLinearDamping()!=root->getLinearDamping()||a->getAngularDamping()!=root->getAngularDamping()||
               m.positions!=members_.front().positions||m.velocities!=members_.front().velocities)return false;
            shapeCount+=a->getNbShapes();
        }
        const auto defaultMass=members_.front().body->DefaultMass();
        auto body=std::make_unique<Compound>(root);
        body->attached.reserve(shapeCount);
        std::vector<PxMassProperties> masses;
        std::vector<PxTransform> frames;
        PxVec3 momentum(0.f),angular(0.f);
        for(auto& m:members_){
            auto* a=m.dynamic;
            const auto com=a->getCMassLocalPose();
            PxMassProperties p;
            p.mass=a->getMass();p.centerOfMass=PxVec3(0.f);
            p.inertiaTensor=PxMat33::createDiagonal(a->getMassSpaceInertiaTensor());
            masses.push_back(p);frames.push_back(m.rest*com);
            momentum+=a->getLinearVelocity()*p.mass;
            if(a==root)continue;
            m.body->compoundShapes_.reserve(a->getNbShapes());
            for(PxU32 i=0;i<a->getNbShapes();++i){
                PxShape* src=nullptr;a->getShapes(&src,1,i);
                PxMaterial* mat=nullptr;
                if(src->getNbMaterials()!=1||!src->getMaterials(&mat,1))return false;
                physics_detail::Owner<PxShape> shape(world.GetPhysics().createShape(src->getGeometry(),*mat,true,src->getFlags()));
                if(!shape)return false;
                shape->setLocalPose(m.rest*src->getLocalPose());
                shape->setSimulationFilterData(src->getSimulationFilterData());
                shape->setQueryFilterData(src->getQueryFilterData());
                if(src->getContactOffset()>shape->getContactOffset())shape->setContactOffset(src->getContactOffset());
                shape->setRestOffset(src->getRestOffset());shape->setContactOffset(src->getContactOffset());
                if(!root->attachShape(*shape))return false;
                body->attached.push_back(shape.get());
            }
        }
        auto total=PxMassProperties::sum(masses.data(),frames.data(),PxU32(frames.size()));
        PxQuat axes(PxIdentity);
        auto inertia=PxMassProperties::getMassSpaceInertia(total.inertiaTensor,axes);
        if(!PxIsFinite(total.mass)||total.mass<=0||!total.centerOfMass.isFinite()||
           !inertia.isFinite()||inertia.minElement()<=0||!axes.isUnit())return false;
        const auto center=initial_.transform(total.centerOfMass);
        for(auto& m:members_){
            auto* a=m.dynamic;
            auto frame=a->getGlobalPose()*a->getCMassLocalPose();
            angular+=frame.q.rotate(a->getMassSpaceInertiaTensor().multiply(frame.q.rotateInv(a->getAngularVelocity())))
                +(frame.p-center).cross(a->getLinearVelocity()*a->getMass());
        }
        const auto orientation=initial_.q*axes;
        const auto omega=orientation.rotate(PxVec3(1.f/inertia.x,1.f/inertia.y,1.f/inertia.z).multiply(orientation.rotateInv(angular)));
        if(!omega.isFinite()||!momentum.isFinite())return false;
        size_t index=0;
        for(auto& m:members_){
            m.body->compoundRoot_=root;
            if(m.dynamic==root)continue;
            for(PxU32 i=0;i<m.dynamic->getNbShapes();++i)m.body->compoundShapes_.push_back(body->attached[index++]);
            world.GetScene().removeActor(*m.dynamic);
        }
        members_.front().body->componentDefaultMass_=defaultMass;
        members_.front().body->componentCenter_=body->originalCom.p;
        members_.front().body->componentMass_=body->originalMass;
        root->setMass(total.mass);root->setMassSpaceInertiaTensor(inertia);
        root->setCMassLocalPose(PxTransform(total.centerOfMass,axes));
        root->setLinearVelocity(momentum/total.mass);root->setAngularVelocity(omega);
        compound_=std::move(body);
        syncMembers();
        return true;
    }
    void syncMembers()const{
        auto* root=compound_->root;
        auto pose=root->getGlobalPose();
        auto com=pose.transform(root->getCMassLocalPose().p);
        auto w=root->getAngularVelocity();
        for(auto& m:members_)if(m.dynamic!=root){
            auto next=pose*m.rest;
            m.dynamic->setGlobalPose(next,false);
            m.dynamic->setAngularVelocity(w,false);
            m.dynamic->setLinearVelocity(root->getLinearVelocity()+w.cross(next.transform(m.dynamic->getCMassLocalPose().p)-com),false);
        }
    }
    void unpack(){
        syncMembers();
        auto* root=compound_->root;
        const auto dv=root->getAngularVelocity().cross(root->getGlobalPose().q.rotate(compound_->originalCom.p-root->getCMassLocalPose().p));
        root->setMass(compound_->originalMass);root->setMassSpaceInertiaTensor(compound_->originalInertia);
        root->setCMassLocalPose(compound_->originalCom);
        root->setLinearVelocity(root->getLinearVelocity()+dv);
        compound_.reset();
        for(auto& m:members_){
            m.body->compoundRoot_=nullptr;m.body->componentMass_=0;m.body->compoundShapes_.clear();
            if(m.dynamic!=root)root->getScene()->addActor(*m.dynamic);
        }
    }

public:
    ~FixedJointGroup(){disconnect();}
    void disconnect()override {
        if(compound_)unpack();
        joints_.clear();
        for(auto& entry:members_){
            entry.body->jointBinding.reset();
            entry.body->restoreFamilyFilter();
            if(entry.dynamic)entry.dynamic->setSolverIterationCounts(entry.positions,entry.velocities);
        }
        members_.clear();
    }
    std::size_t count()const{return compound_?members_.size()-1:joints_.size();}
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
            }else result->allDynamic_=false;
            body->applyFamilyFilter(family,true);
            body->jointBinding=result;
        }
        if(!result->makeCompound(world))for(auto& m:result->members_){
            if(m.dynamic)m.dynamic->setSolverIterationCounts(std::max(16u,m.positions),std::max(4u,m.velocities));
            if(m.body!=&base)if(auto joint=FixedJoint::connect(world,base,*m.body))result->joints_.push_back(std::move(joint));
        }
        return result;
    }
    // PGS can leave visible seams for one frame on impact. Project only the
    // residual pose error of free dynamic stars. D6 still transfers impulses.
    void project()const {
        if(compound_){syncMembers();return;}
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
