#pragma once
#include "Physics/RigidBody/RigidBody.h"
#include "Physics/SoftBody/SoftBody.h"
#include "Rendering/Models/ModelImporter.h"
#include "Physics/Joints/HingeJoint.h"
#include <optional>
#include "Physics/Joints/FixedJoint.h"
#include "Scene/PrefabParameters.h"

namespace engine {
// Owns each node body and its joints; the shape-free root anchors the assembly.
class PrefabAssembly final {
    friend class EditorState;
public:
    struct Part {
        std::shared_ptr<SoftBody> softCache;
        std::shared_ptr<const SoftBody::Snapshot> softRest;
        bool soft=false;
        bool isStatic()const{return soft?softCache->IsStatic():body->GetProperties().isStatic;}
        std::size_t node=0;
        std::string name,fixedParent;
        glm::mat4 meshTransform{1};
        std::unique_ptr<RigidBody> body;
        std::unique_ptr<HingeJoint> joint;
        std::unique_ptr<FixedJoint> fixed;
        std::optional<HingeJointDesc> hinge;
        glm::mat4 restTransform{1};
        glm::quat restRotation{1,0,0,0};
        std::optional<HingeJointDesc> restHinge;
    };
    ~PrefabAssembly(){for(auto& p:parts_)if(p.softCache){p.softCache->SetRigidReplacement(nullptr);p.softCache->SetSceneEnabled(false);}if(softAnchor_)softAnchor_->SetRigidReplacement(nullptr);}
    bool hasSoft()const{for(const auto& p:parts_)if(p.soft)return true;return false;}
    bool hasSoftCache()const{return bool(softAnchor_);}
    std::shared_ptr<SoftBody> wholeDragSoftBody()const {
        if(!softAnchor_||root_.GetProperties().isStatic)return {};
        // Pull the actual support surface. The shape-free root follows its
        // existing bonds rather than injecting an off-center rigid-body drive.
        for(const auto& part:parts_)if(part.soft&&!part.softCache->IsStatic()&&softAnchor_->HasFixedAssemblyBond(*part.softCache))return part.softCache;
        return {};
    }
    void setSoftAnchor(std::shared_ptr<SoftBody> anchor){softAnchor_=std::move(anchor);softAnchor_->SetRigidReplacement(&root_);softAnchor_->SetSceneEnabled(false);root_.SetSceneEnabled(true);}
    template<class Visitor> void forEachSoftBody(Visitor&& visitor)const{for(const auto& p:parts_)if(p.soft&&p.softCache)visitor(*p.softCache);}
    void setPartSoft(std::size_t index,bool value,bool preserveRigid=false) {
        auto& p=parts_.at(index);if(p.soft==value)return;
        if(!p.softCache)throw std::logic_error("Soft node cache is not initialized.");
        auto& soft=*p.softCache;
        if(value){
            const auto pose=p.body->GetProperties();soft.SetRigidReplacement(nullptr);
            soft.SetTransform(pose.position,pose.rotationDegrees,pose.scale);soft.SetStatic(pose.isStatic);
            if(pose.mass>0)soft.SetMass(pose.mass);soft.SetDynamicFriction(pose.dynamicFriction);soft.SetLinearDamping(pose.linearDamping);
            p.body->SetSceneEnabled(false);soft.SetSceneEnabled(true);
        }else{
            if(!preserveRigid){
            soft.RefreshRigidPose();const auto position=soft.GetPosition(),rotation=soft.GetRotation(),scale=soft.GetScaleXYZ();const bool fixed=soft.IsStatic();
            if(p.softRest){auto state=soft.capture();const auto& rest=*p.softRest;state.simulation=rest.simulation;state.velocity=rest.velocity;state.collision=rest.collision;state.rest=rest.rest;state.rotation=rest.rotation;state.scale=rest.scale;state.centerAnchors=rest.centerAnchors;soft.restore(state);soft.SetTransform(position,rotation,scale);soft.SetStatic(fixed);}
            p.body->SetStatic(fixed);p.body->SetScale(scale);p.body->SetPose(position,rotation);
            auto properties=p.body->GetProperties();properties.mass=soft.GetMass();properties.linearDamping=soft.GetActor().getLinearDamping();
            properties.dynamicFriction=soft.GetPhysicalMaterial().getDynamicFriction();p.body->RememberDynamicProperties(properties);
            p.body->SetMaterial(properties.staticFriction,properties.dynamicFriction,properties.restitution);
            if(!fixed){p.body->SetMass(properties.mass);p.body->SetDamping(properties.linearDamping,properties.angularDamping);}
            }
            soft.SetRigidReplacement(p.body.get());soft.SetSceneEnabled(false);p.body->SetSceneEnabled(true);
        }
        p.soft=value;
    }
    void rebindSoftCaches(){
        if(!softAnchor_)return;softAnchor_->SetSceneEnabled(false);softAnchor_->SetRigidReplacement(&root_,true);
        for(auto& p:parts_)if(p.softCache){p.softCache->SetSceneEnabled(p.soft);p.softCache->SetRigidReplacement(p.soft?nullptr:p.body.get(),true);p.body->SetSceneEnabled(!p.soft);}
        root_.SetSceneEnabled(true);balanceActiveAnchor();
    }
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
        desc.parent.axis=scale*(glm::mat3(node.transform)*glm::vec3(0,1,0));
        desc.parent.reference=scale*(glm::mat3(node.transform)*glm::vec3(-1,0,0));
        const auto inverse=glm::conjugate(nodeRotation(node));
        desc.child.axis=inverse*desc.parent.axis;desc.child.reference=inverse*desc.parent.reference;return desc;
    }
    static std::string fixedParentName(const ImportedNode& node) {
        return node.extras.is_object()?node.extras.value("fixed_parent",std::string{}):std::string{};
    }
    static glm::quat nodeRotation(const ImportedNode& node) {
        const auto basis=glm::mat3(node.transform);
        const auto x=glm::normalize(basis[0]);const auto z=glm::normalize(glm::cross(x,basis[1]));
        const auto y=glm::cross(z,x);
        return glm::normalize(glm::quat_cast(glm::mat3(x,y,z)));
    }
    static std::uint64_t newCollisionFamily(std::uint64_t minimum=0) {
        static std::uint64_t next=0;
        next=std::max(next,minimum);
        if(next==std::numeric_limits<std::uint64_t>::max())throw std::overflow_error("Collision family IDs exhausted.");
        return ++next;
    }
    static RigidBodyDesc rootDescription(RigidBodyDesc desc) {
        desc.createCollisionShape=false;
        return desc;
    }
    PrefabAssembly(PhysicsWorld& world,RigidBody& root,const ModelData& model,glm::vec3 scale,float density,const std::vector<PrefabPhysics>& settings={}):world_(world),root_(root),previous_(root.GetActor()->getGlobalPose()) {
        using namespace physx;
        const auto family=newCollisionFamily();
        for(std::size_t i=0;i<model.nodes.size();++i) {
            const auto& node=model.nodes[i];const auto hinge=hingeDescription(node,scale);
            const auto q=hinge?nodeRotation(node):glm::quat(1,0,0,0);const auto origin=glm::vec3(node.transform[3])*scale;
            const auto deformation=glm::mat3(glm::scale(glm::mat4(1),glm::vec3(1)/scale))*glm::mat3_cast(glm::conjugate(q))*
                glm::mat3(glm::scale(glm::mat4(1),scale))*glm::mat3(node.transform);
            const PxTransform local({origin.x,origin.y,origin.z},{q.x,q.y,q.z,q.w});const auto pose=previous_*local;
            RigidBodyDesc desc;desc.shape=BodyShape::ConvexMesh;desc.size=scale;desc.density=i<settings.size()?settings[i].density:density;
            if(i<settings.size())desc.collisionMaxVertices=static_cast<PxU16>(settings[i].collision.maxVertices);
            if(i<settings.size())desc.generation=settings[i].collision;
            if(!node.collisionHulls.empty()) {
                if(node.collisionHulls.empty())throw std::runtime_error("No COL_ collision proxies for node: "+node.name);
                auto hulls=std::make_shared<ConvexDecomposition::Hulls>(node.collisionHulls);
                for(auto& hull:*hulls)for(auto& point:hull)point=deformation*point;
                desc.authoredHulls=hulls;
                if(desc.generation.mode==CollisionMode::Authored)desc.generatedHulls=std::move(hulls);
            }
            desc.collisionIndices=node.mesh->indices;
            desc.isStatic=!hinge&&fixedParentName(node).empty();
            desc.collisionFamily=family;desc.excludeFamilyContacts=!hinge;
            desc.position={pose.p.x,pose.p.y,pose.p.z};desc.rotation={pose.q.w,pose.q.x,pose.q.y,pose.q.z};
            for(const auto& vertex:node.mesh->vertices)desc.collisionVertices.push_back(deformation*vertex.position);
            Part part;part.node=i;part.name=node.name;part.meshTransform=glm::mat4(deformation);part.body=std::make_unique<RigidBody>(world,desc);
            part.hinge=hinge;part.fixedParent=fixedParentName(node);
            part.restTransform=node.transform;part.restRotation=q;part.restHinge=hingeDescription(node,glm::vec3(1));
            // Hinged parts share the same default damping as other rigid bodies.
            if(i<settings.size()) {
                settings[i].validate();part.body->SetStatic(settings[i].isStatic);settings[i].apply(*part.body);
                if(part.hinge){part.hinge->lowerDegrees=settings[i].lowerDegrees;part.hinge->upperDegrees=settings[i].upperDegrees;}
            } else if(!root.GetProperties().isStatic)part.body->SetStatic(false);
            parts_.push_back(std::move(part));
        }
        for(std::size_t i=0;i<parts_.size();++i) {
            auto cursor=i;
            for(std::size_t depth=0;!parts_[cursor].fixedParent.empty();++depth) {
                if(depth>=parts_.size())throw std::runtime_error("Cyclic fixed-parent metadata.");
                cursor=parentIndex(parts_[cursor]);
            }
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
            if(part.soft){const auto matrix=glm::translate(glm::mat4(1),glm::vec3(delta.p.x,delta.p.y,delta.p.z))*glm::mat4_cast(glm::quat(delta.q.w,delta.q.x,delta.q.y,delta.q.z));const auto position=glm::vec3(matrix*glm::vec4(part.softCache->GetPosition(),1));const auto rotation=glm::degrees(glm::eulerAngles(glm::quat(delta.q.w,delta.q.x,delta.q.y,delta.q.z)*glm::quat(glm::radians(part.softCache->GetRotation()))));part.softCache->SetTransform(position,rotation,part.softCache->GetScaleXYZ());continue;}
            auto* actor=const_cast<physx::PxRigidActor*>(part.body->GetActor());actor->setGlobalPose(delta*actor->getGlobalPose());
            if(auto* body=actor->is<physx::PxRigidDynamic>()){body->setLinearVelocity({0,0,0});body->setAngularVelocity({0,0,0});}
        }
        previous_=now;
    }
    void setScale(glm::vec3 value) {
        const auto old=root_.GetProperties().scale;const auto ratio=value/old;
        for(int axis=0;axis<3;++axis)if(!std::isfinite(ratio[axis])||ratio[axis]<=0)throw std::invalid_argument("Invalid assembly scale.");
        if(value==old)return;
        if(softAnchor_){sync();const auto origin=root_.GetPosition();const auto q=glm::quat(glm::radians(root_.GetProperties().rotationDegrees));
            for(auto& p:parts_){const auto info=p.body->GetProperties();const auto position=p.soft?p.softCache->GetPosition():info.position;const auto rotation=p.soft?p.softCache->GetRotation():info.rotationDegrees;const auto scale=p.soft?p.softCache->GetScaleXYZ():info.scale;const auto target=origin+q*(ratio*(glm::inverse(q)*(position-origin)));
                if(p.soft)p.softCache->SetTransform(target,rotation,scale*ratio);else{p.body->SetScale(scale*ratio);p.body->SetPose(target,rotation);}}
            root_.SetScale(value);return;
        }
        sync();const auto pivot=root_.GetPosition();
        const auto rootPose=root_.GetActor()->getGlobalPose();
        const auto rootRotation=glm::mat3_cast(glm::quat{rootPose.q.w,rootPose.q.x,rootPose.q.y,rootPose.q.z});
        const auto worldTransform=rootRotation*glm::mat3(glm::scale(glm::mat4(1),ratio))*glm::transpose(rootRotation);
        struct Change {std::unique_ptr<RigidBody> prepared;glm::vec3 position,rotation;glm::mat4 mesh;std::optional<HingeJointDesc> hinge;};
        std::vector<Change> changes;changes.reserve(parts_.size());
        for(const auto& part:parts_) {
            const auto p=part.body->GetProperties();const auto pose=part.body->GetActor()->getGlobalPose();
            if(part.restHinge) {
                auto hinge=*part.restHinge;
                hinge.lowerDegrees=part.joint?part.joint->lowerDegrees():part.hinge->lowerDegrees;
                hinge.upperDegrees=part.joint?part.joint->upperDegrees():part.hinge->upperDegrees;
                hinge.parent.position*=value;hinge.parent.axis*=value;hinge.parent.reference*=value;
                hinge.child.axis=glm::conjugate(part.restRotation)*hinge.parent.axis;
                hinge.child.reference=glm::conjugate(part.restRotation)*hinge.parent.reference;
                const auto oldParent=hingeRotation(part.hinge->parent),oldChild=hingeRotation(part.hinge->child);
                const glm::quat current{pose.q.w,pose.q.x,pose.q.y,pose.q.z};
                const glm::quat rootQ{rootPose.q.w,rootPose.q.x,rootPose.q.y,rootPose.q.z};
                const auto relative=glm::conjugate(rootQ*oldParent)*current*oldChild;
                const float angle=part.joint?glm::radians(part.joint->angleDegrees()):std::remainder(2.f*std::atan2(relative.x,relative.w),glm::two_pi<float>());
                const auto nextRotation=glm::normalize(rootQ*hingeRotation(hinge.parent)*glm::angleAxis(angle,glm::vec3(1,0,0))*glm::conjugate(hingeRotation(hinge.child)));
                const auto nextPosition=pivot+rootQ*hinge.parent.position-nextRotation*hinge.child.position;
                const auto nextMesh=glm::mat3(glm::scale(glm::mat4(1),glm::vec3(1)/value))*glm::mat3_cast(glm::conjugate(part.restRotation))*
                    glm::mat3(glm::scale(glm::mat4(1),value))*glm::mat3(part.restTransform);
                const auto localTransform=glm::mat3(glm::scale(glm::mat4(1),value))*nextMesh*
                    glm::inverse(glm::mat3(glm::scale(glm::mat4(1),p.scale))*glm::mat3(part.meshTransform));
                changes.push_back({part.body->PrepareAffineScale(value,localTransform),nextPosition,
                    glm::degrees(glm::eulerAngles(nextRotation)),glm::mat4(nextMesh),hinge});
                continue;
            }
            const auto rotation=glm::mat3_cast(glm::quat{pose.q.w,pose.q.x,pose.q.y,pose.q.z});
            const auto localTransform=glm::transpose(rotation)*worldTransform*rotation;
            const auto nextScale=p.scale*ratio;
            const auto meshTransform=glm::mat3(glm::scale(glm::mat4(1),glm::vec3(1)/nextScale))*localTransform*
                glm::mat3(glm::scale(glm::mat4(1),p.scale));
            auto hinge=part.hinge;
            if(hinge) {
                if(part.joint){hinge->lowerDegrees=part.joint->lowerDegrees();hinge->upperDegrees=part.joint->upperDegrees();}
                hinge->parent.position*=ratio;hinge->parent.axis*=ratio;hinge->parent.reference*=ratio;
                hinge->child.position=localTransform*hinge->child.position;
                hinge->child.axis=localTransform*hinge->child.axis;hinge->child.reference=localTransform*hinge->child.reference;
            }
            changes.push_back({part.body->PrepareAffineScale(nextScale,localTransform),pivot+worldTransform*(p.position-pivot),
                p.rotationDegrees,glm::mat4(meshTransform)*part.meshTransform,hinge});
        }
        root_.SetScale(value);
        for(std::size_t i=0;i<parts_.size();++i) {
            auto& part=parts_[i];auto& change=changes[i];
            part.body->ApplyAffineScale(std::move(change.prepared));part.body->SetPose(change.position,change.rotation);
            part.meshTransform=change.mesh;part.hinge=change.hinge;
        }
        rebuildJoints();
    }
    void setStatic(bool value) {
        changeStatic(value,std::nullopt);
    }
    std::vector<std::size_t> attachedGroup(std::size_t index) const {
        if(index>=parts_.size())throw std::out_of_range("Unknown assembly node.");
        std::vector<std::size_t> group{index};
        for(std::size_t cursor=0;cursor<group.size();++cursor)
            for(std::size_t i=0;i<parts_.size();++i)
                if(!parts_[i].fixedParent.empty()&&parts_[i].fixedParent==parts_[group[cursor]].name&&
                   std::find(group.begin(),group.end(),i)==group.end())group.push_back(i);
        return group;
    }
    std::unique_ptr<PrefabAssembly> detachGroup(std::size_t index,std::unique_ptr<RigidBody>& anchor) {
        sync();const auto group=attachedGroup(index);
        const auto properties=parts_[index].body->GetProperties();
        auto nextRoot=root_.replacement(properties.isStatic);
        nextRoot->SetPose(properties.position,properties.rotationDegrees);
        auto next=std::unique_ptr<PrefabAssembly>(new PrefabAssembly(world_,*nextRoot));
        next->parts_.reserve(group.size());
        std::vector<Part> remaining;remaining.reserve(parts_.size()-group.size());
        std::unique_ptr<FixedJoint> rootJoint;
        if(!properties.isStatic)rootJoint=std::make_unique<FixedJoint>(world_,*nextRoot,*parts_[index].body);
        std::vector<RigidBody*> attached,retained;
        attached.reserve(group.size());retained.reserve(parts_.size()-group.size());
        for(std::size_t i=0;i<parts_.size();++i) {
            auto& part=parts_[i];
            if(std::find(group.begin(),group.end(),i)==group.end()) {
                retained.push_back(part.body.get());remaining.push_back(std::move(part));continue;
            }
            if(i==index) {
                part.joint.reset();part.hinge.reset();part.restHinge.reset();part.fixedParent.clear();
                part.fixed=std::move(rootJoint);
            }
            part.body->ClearCollisionFamily();attached.push_back(part.body.get());
            next->parts_.push_back(std::move(part));
        }
        parts_=std::move(remaining);balanceAnchor(root_,retained);balanceAnchor(*nextRoot,attached);
        next->revision_=nextRoot->poseRevision();anchor=std::move(nextRoot);return next;
    }
    std::unique_ptr<RigidBody> detach(std::size_t index) {
        if(index>=parts_.size())throw std::out_of_range("Unknown assembly node.");
        for(const auto& part:parts_)if(part.fixedParent==parts_[index].name)
            throw std::runtime_error("Detach attached child parts before their parent.");
        sync();
        std::vector<RigidBody*> remaining;remaining.reserve(parts_.size()-1);
        for(std::size_t i=0;i<parts_.size();++i)if(i!=index)remaining.push_back(parts_[i].body.get());
        auto& part=parts_[index];part.joint.reset();part.fixed.reset();
        auto body=std::move(part.body);parts_.erase(parts_.begin()+index);
        body->ClearCollisionFamily();balanceAnchor(root_,remaining);
        return body;
    }
    // Lock fixed joints at the newly edited pose instead of snapping back.
    void finishPartEdit(std::size_t index) {
        if(index>=parts_.size())return;
        auto& part=parts_[index];if(part.soft)return;const auto rootPose=root_.GetActor()->getGlobalPose(),pose=part.body->GetActor()->getGlobalPose();
        const glm::quat rootQ{rootPose.q.w,rootPose.q.x,rootPose.q.y,rootPose.q.z},q{pose.q.w,pose.q.x,pose.q.y,pose.q.z};
        part.restTransform=glm::inverse(root_.GetMatrix())*part.body->GetMatrix()*part.meshTransform;
        part.restRotation=glm::normalize(glm::conjugate(rootQ)*q);
        if(part.hinge) {
            if(part.joint){part.hinge->lowerDegrees=part.joint->lowerDegrees();part.hinge->upperDegrees=part.joint->upperDegrees();}
            const auto local=rootPose.getInverse()*pose;
            const auto point=local.transform(physx::PxVec3{part.hinge->child.position.x,part.hinge->child.position.y,part.hinge->child.position.z});
            part.hinge->parent.position={point.x,point.y,point.z};
            part.hinge->parent.axis=part.restRotation*part.hinge->child.axis;
            part.hinge->parent.reference=part.restRotation*part.hinge->child.reference;
            part.restHinge=part.hinge;const auto scale=root_.GetProperties().scale;
            part.restHinge->parent.position/=scale;part.restHinge->parent.axis/=scale;part.restHinge->parent.reference/=scale;
        }
        rebuildJoints();
    }
    void setNodeStatic(std::size_t node,bool value) {
        if(node>=parts_.size())throw std::out_of_range("Unknown assembly node.");
        changeStatic(value,node);
    }
    void setEnabled(bool enabled) {sync();for(auto& part:parts_){part.body->SetSceneEnabled(enabled&&!part.soft);if(part.soft)part.softCache->SetSceneEnabled(enabled);}}
    glm::mat4 matrix(std::size_t node,const glm::mat4& fallback) const {
        for(const auto& part:parts_)if(part.node==node)return part.body->GetMatrix()*part.meshTransform;return fallback;
    }
    bool owns(const physx::PxRigidActor* actor) const {for(const auto& p:parts_)if(p.body->GetActor()==actor)return true;return false;}
    auto& parts(){return parts_;}
    const auto& parts()const{return parts_;}
private:
    PrefabAssembly(PhysicsWorld& world,RigidBody& root):world_(world),root_(root),revision_(root.poseRevision()),previous_(root.GetActor()->getGlobalPose()) {}
    static glm::quat hingeRotation(const HingeFrame& frame) {
        const auto x=glm::normalize(frame.axis);
        const auto y=glm::normalize(frame.reference-x*glm::dot(frame.reference,x));
        return glm::normalize(glm::quat_cast(glm::mat3(x,y,glm::cross(x,y))));
    }
    PhysicsWorld& world_;
    RigidBody& root_;
    std::uint64_t revision_=0;
    std::size_t parentIndex(const Part& part) const {
        std::optional<std::size_t> result;
        for(std::size_t i=0;i<parts_.size();++i)if(parts_[i].name==part.fixedParent) {
            if(result)throw std::runtime_error("Ambiguous fixed parent: "+part.fixedParent);
            result=i;
        }
        if(!result)throw std::runtime_error("Missing fixed parent: "+part.fixedParent);
        return *result;
    }
    void rebuildJoints() {
        if(softAnchor_){rebindSoftCaches();return;}
        std::vector<RigidBody*> bodies;for(auto& p:parts_)bodies.push_back(p.body.get());balanceAnchor(root_,bodies);
        for(auto& part:parts_) {
            part.joint.reset();part.fixed.reset();
            if(!part.fixedParent.empty()) {
                auto& parent=*parts_[parentIndex(part)].body;
                if(!parent.GetProperties().isStatic||!part.body->GetProperties().isStatic)
                    part.fixed=std::make_unique<FixedJoint>(world_,parent,*part.body);
                continue;
            }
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
    // The shape-free root is also the whole-object mouse-drag endpoint. Match
    // its mass/inertia to ACTIVE parts after static/type changes; dormant rigid
    // actors cannot describe the mass of an all-soft assembly.
    void balanceActiveAnchor() {
        auto* anchor=const_cast<physx::PxRigidActor*>(root_.GetActor())->is<physx::PxRigidDynamic>();if(!anchor)return;
        float mass=0;physx::PxVec3 inertia(0);const auto inverse=anchor->getGlobalPose().getInverse();
        for(const auto& part:parts_){
            float m=0,diagonal=0;glm::vec3 position;
            if(part.soft){
                const auto& soft=*part.softCache;if(soft.IsStatic())continue;
                m=soft.GetMass();const auto [low,high]=soft.GetBounds();position=(low+high)*.5f;
                const auto size=high-low;const auto squared=size*size;
                diagonal=m*std::max({squared.x+squared.y,squared.y+squared.z,squared.z+squared.x})/12.f;
            }else{
                const auto* body=part.body->GetActor()->is<physx::PxRigidDynamic>();if(!body)continue;
                m=body->getMass();const auto p=body->getGlobalPose().p;position={p.x,p.y,p.z};
                const auto tensor=body->getMassSpaceInertiaTensor();diagonal=std::max({tensor.x,tensor.y,tensor.z});
            }
            const auto offset=inverse.transform(physx::PxVec3(position.x,position.y,position.z));mass+=m;
            inertia+=physx::PxVec3(diagonal)+m*physx::PxVec3(offset.y*offset.y+offset.z*offset.z,offset.x*offset.x+offset.z*offset.z,offset.x*offset.x+offset.y*offset.y);
        }
        anchor->setMass(std::max(mass,1.f));
        anchor->setMassSpaceInertiaTensor({std::max(inertia.x,1.f),std::max(inertia.y,1.f),std::max(inertia.z,1.f)});
    }
    void changeStatic(bool value,std::optional<std::size_t> node) {
        sync();
        if(softAnchor_){if(!node)root_.SetStatic(value);for(std::size_t i=0;i<parts_.size();++i)if(!node||i==*node){auto& p=parts_[i];if(p.soft)p.softCache->SetStatic(value);else p.body->SetStatic(value);}balanceActiveAnchor();return;}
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
            else target=value;
            bodies.push_back(part.body->replacement(target));
        }
        for(std::size_t i=0;i<parts_.size();++i) {
            const auto& part=parts_[i];const auto& desc=descriptions[i];
            if(!part.fixedParent.empty()) {
                auto& parent=*bodies[parentIndex(part)];
                if(!parent.GetProperties().isStatic||!bodies[i]->GetProperties().isStatic)
                    fixed[i]=std::make_unique<FixedJoint>(world_,parent,*bodies[i]);
                continue;
            }
            if(rootNext->GetProperties().isStatic&&bodies[i]->GetProperties().isStatic)continue;
            if(desc)hinges[i]=std::make_unique<HingeJoint>(world_,rootNext.get(),*bodies[i],*desc);
            else if(!rootNext->GetProperties().isStatic)fixed[i]=std::make_unique<FixedJoint>(world_,*rootNext,*bodies[i]);
        }
        std::vector<RigidBody*> pointers;for(auto& b:bodies)pointers.push_back(b.get());balanceAnchor(*rootNext,pointers);
        for(auto& part:parts_){part.joint.reset();part.fixed.reset();}
        root_=std::move(*rootNext);
        for(std::size_t i=0;i<parts_.size();++i){auto& p=parts_[i];p.body=std::move(bodies[i]);p.joint=std::move(hinges[i]);p.fixed=std::move(fixed[i]);p.hinge=descriptions[i];}
        previous_=root_.GetActor()->getGlobalPose();revision_=root_.poseRevision();
    }
    std::shared_ptr<SoftBody> softAnchor_;
    physx::PxTransform previous_;
    std::vector<Part> parts_;
};
} // namespace engine
