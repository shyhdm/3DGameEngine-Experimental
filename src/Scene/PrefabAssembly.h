#pragma once
#include "Physics/RigidBody.h"
#include "Rendering/Models/ModelImporter.h"
#include "Physics/HingeJoint.h"
#include <optional>
#include "Physics/FixedJoint.h"
#include "Scene/PrefabParameters.h"

namespace engine {
// Owns each node body and its joints; the shape-free root anchors the assembly.
class PrefabAssembly final {
public:
    struct Part {
        std::size_t node=0;
        std::string name;
        glm::mat4 meshTransform{1};
        std::unique_ptr<RigidBody> body;
        std::unique_ptr<HingeJoint> joint;
        std::unique_ptr<FixedJoint> fixed;
        std::optional<HingeJointDesc> hinge;
    };
    // Resource conventions are interpreted here, never in the model loader or physics primitives.
    static std::optional<HingeJointDesc> hingeDescription(const ImportedNode& node,glm::vec3 scale) {
        const auto& extras=node.extras;
        if(!extras.is_object()||!extras.contains("hinge_axis_blender"))return std::nullopt;
        if(extras.at("hinge_axis_blender")!="LOCAL +Z")throw std::runtime_error("Unsupported prefab hinge metadata axis.");
        const float opening=extras.value("opening_degrees",-100.f);
        if(!std::isfinite(opening)||opening>=0||opening< -175)throw std::runtime_error("Unsupported prefab hinge limit.");
        // This export convention maps Blender local +Z to glTF node local +Y.
        HingeJointDesc desc;desc.lowerDegrees=opening;desc.upperDegrees=0;
        desc.parent.position=glm::vec3(node.transform[3])*scale;
        desc.parent.axis=glm::mat3(node.transform)*glm::vec3(0,1,0);
        desc.parent.reference=glm::mat3(node.transform)*glm::vec3(-1,0,0);
        desc.child.axis={0,1,0};desc.child.reference={-1,0,0};return desc;
    }
    static RigidBodyDesc rootDescription(RigidBodyDesc desc) {
        desc.createCollisionShape=false;
        return desc;
    }
    PrefabAssembly(PhysicsWorld& world,RigidBody& root,const ModelData& model,glm::vec3 scale,float density,const std::vector<PrefabPhysics>& settings={}):world_(world),root_(root),previous_(root.GetActor()->getGlobalPose()) {
        using namespace physx;
        if(std::abs(scale.x-scale.y)>1e-5f||std::abs(scale.x-scale.z)>1e-5f)throw std::runtime_error("Hinged GLB prefabs require uniform scale.");
        static std::uint64_t nextFamily=0;
        if(nextFamily==std::numeric_limits<std::uint64_t>::max())throw std::overflow_error("Collision family IDs exhausted.");
        const auto family=++nextFamily;
        for(std::size_t i=0;i<model.nodes.size();++i) {
            const auto& node=model.nodes[i];const auto hinge=hingeDescription(node,scale);
            if(hinge)for(int axis=0;axis<3;++axis)if(std::abs(glm::length(glm::vec3(node.transform[axis]))-1.f)>1e-4f)throw std::runtime_error("Hinge node scaling must be baked before export.");
            const auto q=hinge?glm::normalize(glm::quat_cast(glm::mat3(node.transform))):glm::quat(1,0,0,0);const auto origin=glm::vec3(node.transform[3])*scale;
            const PxTransform local({origin.x,origin.y,origin.z},{q.x,q.y,q.z,q.w});const auto pose=previous_*local;
            RigidBodyDesc desc;desc.shape=BodyShape::ConvexMesh;desc.size=scale;desc.density=i<settings.size()?settings[i].density:density;
            if(i<settings.size())desc.collisionMaxVertices=static_cast<PxU16>(settings[i].collision.maxVertices);
            if(i<settings.size())desc.generation=settings[i].collision;
            if(desc.generation.mode==CollisionMode::Authored) {
                if(node.collisionHulls.empty())throw std::runtime_error("No COL_ collision proxies for node: "+node.name);
                auto hulls=std::make_shared<ConvexDecomposition::Hulls>(node.collisionHulls);
                if(!hinge)for(auto& hull:*hulls)for(auto& point:hull)point=glm::mat3(node.transform)*point;
                desc.generatedHulls=std::move(hulls);
            }
            desc.collisionIndices=node.mesh->indices;
            desc.isStatic=!hinge;
            desc.collisionFamily=family;desc.excludeFamilyContacts=!hinge;
            desc.position={pose.p.x,pose.p.y,pose.p.z};desc.rotation={pose.q.w,pose.q.x,pose.q.y,pose.q.z};
            for(const auto& vertex:node.mesh->vertices)desc.collisionVertices.push_back(hinge?vertex.position:glm::mat3(node.transform)*vertex.position);
            Part part;part.node=i;part.name=node.name;part.meshTransform=hinge?glm::mat4(1):glm::mat4(glm::mat3(node.transform));part.body=std::make_unique<RigidBody>(world,desc);
            part.hinge=hinge;
            if(hinge)part.body->SetDamping(.05f,1.5f);
            if(i<settings.size()) {
                settings[i].validate();part.body->SetStatic(settings[i].isStatic);settings[i].apply(*part.body);
                if(part.hinge){part.hinge->lowerDegrees=settings[i].lowerDegrees;part.hinge->upperDegrees=settings[i].upperDegrees;}
            } else if(!root.GetProperties().isStatic)part.body->SetStatic(false);
            parts_.push_back(std::move(part));
        }
        rebuildJoints();
    }
    void sync() {
        const auto now=root_.GetActor()->getGlobalPose();
        if(root_.poseRevision()==revision_){previous_=now;return;}
        revision_=root_.poseRevision();
        if((now.p-previous_.p).magnitudeSquared()<1e-14f&&std::abs(now.q.dot(previous_.q))>1.f-1e-7f)return;
        const auto delta=now*previous_.getInverse();
        for(auto& part:parts_) {
            auto* actor=const_cast<physx::PxRigidActor*>(part.body->GetActor());actor->setGlobalPose(delta*actor->getGlobalPose());
            if(auto* body=actor->is<physx::PxRigidDynamic>()){body->setLinearVelocity({0,0,0});body->setAngularVelocity({0,0,0});}
        }
        previous_=now;
    }
    void setStatic(bool value) {
        changeStatic(value,std::nullopt);
    }
    void setNodeStatic(std::size_t node,bool value) {
        if(node>=parts_.size())throw std::out_of_range("Unknown assembly node.");
        changeStatic(value,node);
    }
    void setEnabled(bool enabled) {sync();for(auto& part:parts_)part.body->SetSceneEnabled(enabled);}
    glm::mat4 matrix(std::size_t node,const glm::mat4& fallback) const {
        for(const auto& part:parts_)if(part.node==node)return part.body->GetMatrix()*part.meshTransform;return fallback;
    }
    bool owns(const physx::PxRigidActor* actor) const {for(const auto& p:parts_)if(p.body->GetActor()==actor)return true;return false;}
    auto& parts(){return parts_;}
    const auto& parts()const{return parts_;}
private:
    PhysicsWorld& world_;
    RigidBody& root_;
    std::uint64_t revision_=0;
    void rebuildJoints() {
        std::vector<RigidBody*> bodies;for(auto& p:parts_)bodies.push_back(p.body.get());balanceAnchor(root_,bodies);
        for(auto& part:parts_) {
            part.joint.reset();part.fixed.reset();
            if(root_.GetProperties().isStatic&&part.body->GetProperties().isStatic)continue;
            if(part.hinge)part.joint=std::make_unique<HingeJoint>(world_,&root_,*part.body,*part.hinge);
            else if(!root_.GetProperties().isStatic)part.fixed=std::make_unique<FixedJoint>(world_,root_,*part.body);
        }
    }
    // Match anchor inertia to attached bodies so the solver avoids extreme mass ratios.
    static void balanceAnchor(RigidBody& root,const std::vector<RigidBody*>& bodies) {
        auto* anchor=const_cast<physx::PxRigidActor*>(root.GetActor())->is<physx::PxRigidDynamic>();if(!anchor)return;
        float mass=0;physx::PxVec3 inertia(0);
        const auto inverse=anchor->getGlobalPose().getInverse();
        for(auto* body:bodies)if(const auto* dynamic=body->GetActor()->is<physx::PxRigidDynamic>()) {
            const auto m=dynamic->getMass();const auto offset=inverse.transform(dynamic->getGlobalPose().p);
            mass+=m;const auto diagonal=dynamic->getMassSpaceInertiaTensor();
            const auto maximum=std::max({diagonal.x,diagonal.y,diagonal.z});
            inertia+=physx::PxVec3(maximum)+m*physx::PxVec3(offset.y*offset.y+offset.z*offset.z,offset.x*offset.x+offset.z*offset.z,offset.x*offset.x+offset.y*offset.y);
        }
        anchor->setMass(std::max(mass,1.f));
        anchor->setMassSpaceInertiaTensor({std::max(inertia.x,1.f),std::max(inertia.y,1.f),std::max(inertia.z,1.f)});
    }
    void changeStatic(bool value,std::optional<std::size_t> node) {
        sync();
        // Prepare actors and joints before changing the live assembly.
        auto rootNext=root_.replacement(node?root_.GetProperties().isStatic:value);
        std::vector<std::unique_ptr<RigidBody>> bodies;
        std::vector<std::unique_ptr<HingeJoint>> hinges(parts_.size());
        std::vector<std::unique_ptr<FixedJoint>> fixed(parts_.size());
        std::vector<std::optional<HingeJointDesc>> descriptions;
        for(std::size_t i=0;i<parts_.size();++i) {
            auto& part=parts_[i];auto desc=part.hinge;
            if(desc&&part.joint){desc->lowerDegrees=part.joint->lowerDegrees();desc->upperDegrees=part.joint->upperDegrees();}
            descriptions.push_back(desc);
            bool target=part.body->GetProperties().isStatic;
            if(node){if(i==*node)target=value;}
            else if(!value||!part.hinge)target=value;
            bodies.push_back(part.body->replacement(target));
            if(rootNext->GetProperties().isStatic&&target)continue;
            if(desc)hinges[i]=std::make_unique<HingeJoint>(world_,rootNext.get(),*bodies.back(),*desc);
            else if(!rootNext->GetProperties().isStatic)fixed[i]=std::make_unique<FixedJoint>(world_,*rootNext,*bodies.back());
        }
        std::vector<RigidBody*> pointers;for(auto& b:bodies)pointers.push_back(b.get());balanceAnchor(*rootNext,pointers);
        for(auto& part:parts_){part.joint.reset();part.fixed.reset();}
        root_=std::move(*rootNext);
        for(std::size_t i=0;i<parts_.size();++i){auto& p=parts_[i];p.body=std::move(bodies[i]);p.joint=std::move(hinges[i]);p.fixed=std::move(fixed[i]);p.hinge=descriptions[i];}
        previous_=root_.GetActor()->getGlobalPose();revision_=root_.poseRevision();
    }
    physx::PxTransform previous_;
    std::vector<Part> parts_;
};
} // namespace engine
