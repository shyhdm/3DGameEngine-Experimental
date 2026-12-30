#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Physics/RigidBody/ConvexDecomposition.h"
#include "Physics/PhysicsWorld/WakeOverlaps.h"
#include <glm/glm.hpp>
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace engine {
struct RigidBodyDesc {
    BodyShape shape=BodyShape::Box;
    glm::vec3 position{0};
    glm::quat rotation{1,0,0,0};
    // Model scale; sphere, capsule and torus require equal components.
    glm::vec3 size{1};
    glm::vec3 collisionOffset{0};
    float density=PhysicsDefaults::density;
    float staticFriction=PhysicsDefaults::staticFriction,dynamicFriction=PhysicsDefaults::dynamicFriction,restitution=PhysicsDefaults::restitution;
    bool isStatic=false;
    std::vector<glm::vec3> collisionVertices;
    std::vector<std::uint32_t> collisionIndices;
    CollisionSettings generation;
    ConvexDecomposition::Result generatedHulls,authoredHulls;
    bool triangleCollision=false;
    std::shared_ptr<const TerrainData> terrain;
    std::shared_ptr<const HeightFieldCollision::Prepared> terrainPrepared;
    bool primitiveCollision=false;
    std::uint64_t collisionFamily=0;
    bool excludeFamilyContacts=false;
    bool createCollisionShape=true; // Static joint anchors can omit geometry.
    physx::PxU16 collisionMaxVertices=64;
    bool collisionGPUData=true;
};

class RigidBody final {
    friend class EditorState;
    friend class FixedJointGroup;
    physx::PxRigidDynamic* compoundRoot_=nullptr;
    float componentMass_=0,componentDefaultMass_=0;
    physx::PxVec3 componentCenter_{0.f};
    std::vector<const physx::PxShape*> compoundShapes_;
public:
    RigidBody(PhysicsWorld& world,const RigidBodyDesc& desc)
        :RigidBody(world.state_,desc) {}
private:
    RigidBody(std::shared_ptr<physics_detail::WorldState> state,const RigidBodyDesc& desc)
        :state_(std::move(state)),size_(desc.size),sourceDesc_(desc) {
        using namespace physx;
        const auto finite=[](glm::vec3 v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); };
        const float qLength=glm::dot(desc.rotation,desc.rotation);
        if(!finite(desc.position) || !finite(desc.collisionOffset) || !finite(size_) || glm::any(glm::lessThanEqual(size_,glm::vec3{0})) ||
           !std::isfinite(qLength) || qLength<1e-12f || !std::isfinite(desc.density) || desc.density<=0 ||
           !std::isfinite(desc.staticFriction) || desc.staticFriction<0 ||
           !std::isfinite(desc.dynamicFriction) || desc.dynamicFriction<0 ||
           !std::isfinite(desc.restitution) || desc.restitution<0 || desc.restitution>1 ||
           (static_cast<unsigned>(desc.shape)>static_cast<unsigned>(BodyShape::ConvexMesh)))
            throw std::invalid_argument("Invalid rigid body description.");
        auto& physics=*state_->context->physics;
        const auto q=glm::normalize(desc.rotation);
        const PxTransform pose({desc.position.x,desc.position.y,desc.position.z},{q.x,q.y,q.z,q.w});
        if(desc.isStatic) actor_.reset(physics_detail::Require(physics.createRigidStatic(pose)));
        else actor_.reset(physics_detail::Require(physics.createRigidDynamic(pose)));
        physics_detail::Owner<PxMaterial> material(physics_detail::Require(
            physics.createMaterial(desc.staticFriction,desc.dynamicFriction,desc.restitution)));
        if(desc.createCollisionShape && desc.generation.mode!=CollisionMode::None) {
            if(desc.terrain)state_->collisions->AttachHeightField(*actor_,size_,*material,*desc.terrain,state_->scene->getFlags().isSet(PxSceneFlag::eENABLE_GPU_DYNAMICS),desc.terrainPrepared.get());
            else if(desc.generation.mode==CollisionMode::Authored) {
                if(!sourceDesc_.authoredHulls)sourceDesc_.authoredHulls=desc.generatedHulls;
                if(!desc.generatedHulls||desc.generatedHulls->empty())throw std::runtime_error("No authored collision proxies for this model node.");
                // Authored geometry is independent of the automatic-generation simplification limit.
                for(const auto& hull:*desc.generatedHulls)state_->collisions->Attach(*actor_,BodyShape::ConvexMesh,size_,*material,hull,255,desc.collisionGPUData);
            } else if(desc.generation.mode==CollisionMode::Decomposition) {
                const auto hulls=desc.generatedHulls?desc.generatedHulls:ConvexDecomposition::generate(desc.collisionVertices,desc.collisionIndices,desc.generation);
                sourceDesc_.generatedHulls=hulls;
                for(const auto& hull:*hulls)state_->collisions->Attach(*actor_,BodyShape::ConvexMesh,size_,*material,hull,desc.generation.maxVertices,desc.collisionGPUData);
            } else if(desc.generation.mode==CollisionMode::SingleConvex && !desc.triangleCollision && !desc.collisionVertices.empty())
                state_->collisions->Attach(*actor_,BodyShape::ConvexMesh,size_,*material,desc.collisionVertices,desc.collisionMaxVertices,desc.collisionGPUData);
            else if(desc.triangleCollision)
                state_->collisions->AttachTriangles(*actor_,size_,*material,desc.collisionVertices,desc.collisionIndices,desc.collisionGPUData);
            else if(desc.shape==BodyShape::Box&&!desc.primitiveCollision&&!desc.collisionVertices.empty()) {
                glm::vec3 lo(std::numeric_limits<float>::max()),hi(-std::numeric_limits<float>::max());
                for(auto point:desc.collisionVertices){lo=glm::min(lo,point);hi=glm::max(hi,point);}
                state_->collisions->Attach(*actor_,BodyShape::Box,size_*(hi-lo),*material);
                PxShape* shape=nullptr;actor_->getShapes(&shape,1);const auto center=(lo+hi)*.5f*size_;
                shape->setLocalPose(PxTransform(PxVec3(center.x,center.y,center.z)));
            } else state_->collisions->Attach(*actor_,desc.shape,size_,*material,desc.collisionVertices,desc.collisionMaxVertices,desc.collisionGPUData);
        }
        if(desc.collisionOffset!=glm::vec3(0))for(PxU32 i=0;i<actor_->getNbShapes();++i){PxShape* shape=nullptr;actor_->getShapes(&shape,1,i);auto local=shape->getLocalPose();local.p+=PxVec3(desc.collisionOffset.x*size_.x,desc.collisionOffset.y*size_.y,desc.collisionOffset.z*size_.z);shape->setLocalPose(local);}
        if(desc.collisionFamily) {
            const PxFilterData filter(static_cast<PxU32>(desc.collisionFamily),static_cast<PxU32>(desc.collisionFamily>>32),desc.excludeFamilyContacts?1u:0u,desc.terrain?HeightFieldCollision::filterTag:0);
            for(PxU32 i=0;i<actor_->getNbShapes();++i){PxShape* shape=nullptr;actor_->getShapes(&shape,1,i);shape->setSimulationFilterData(filter);}
        }
        if(auto* dynamic=actor_->is<PxRigidDynamic>()) {
            if(actor_->getNbShapes())CollisionLibrary::UpdateMass(*dynamic,desc.density);
            else {dynamic->setMass(.001f);dynamic->setMassSpaceInertiaTensor({.001f,.001f,.001f});}
            dynamic->setLinearDamping(PhysicsDefaults::linearDamping);
            dynamic->setAngularDamping(PhysicsDefaults::angularDamping);
            dynamic->setRigidBodyFlag(PxRigidBodyFlag::eENABLE_CCD,true);
        }
        state_->scene->addActor(*actor_);
    }
public:
    // Assembly attachments must release native references before actor replacement.
    std::function<void(int)> actorChange; // 0: before removal, 1: available, 2: destruction
    // Scene constraints must be released before either actor leaves the world.
    struct JointBinding { virtual void disconnect()=0; };
    std::weak_ptr<JointBinding> jointBinding;
    void disconnectJoints(){if(auto group=jointBinding.lock())group->disconnect();}
    ~RigidBody(){disconnectJoints();if(actorChange)actorChange(2);}
    RigidBody(const RigidBody&)=delete;
    RigidBody& operator=(const RigidBody&)=delete;
    RigidBody(RigidBody&&)=default;
    // Keep the old world's lifetime until its actor has been released.
    RigidBody& operator=(RigidBody&& other) {
        if(this!=&other) {
            disconnectJoints();other.disconnectJoints();
            impactActor_=nullptr;
            if(actorChange)actorChange(0);
            actor_.reset();
            state_=std::move(other.state_); size_=other.size_;
            sourceDesc_=std::move(other.sourceDesc_);dynamicMemory_=other.dynamicMemory_;poseRevision_=other.poseRevision_;
            displayRotation_=other.displayRotation_;displayOrientation_=other.displayOrientation_;displayRotationValid_=other.displayRotationValid_;
            actor_=std::move(other.actor_);
            collisionJob_=std::move(other.collisionJob_);requestedCollision_=other.requestedCollision_;collisionError_=std::move(other.collisionError_);
            editorMoving_=other.editorMoving_; savedFlags_=other.savedFlags_;
            savedVelocity_=other.savedVelocity_; savedAngularVelocity_=other.savedAngularVelocity_;
            if(actorChange)actorChange(1);
        }
        return *this;
    }
    [[nodiscard]] const physx::PxRigidActor* GetActor() const noexcept { return actor_.get(); }
    const physx::PxRigidActor* simulationActor()const noexcept{return compoundRoot_?compoundRoot_:actor_.get();}
    const physx::PxRigidActor* impactActor_=nullptr;
    bool impactEnabled_=false;
    unsigned impactTag_=fracture::tag;
    void watchImpacts(bool enable,bool fragment=false){
        auto* active=simulationActor();
        const auto kind=fragment&&!compoundRoot_?fracture::fragmentTag:fracture::tag;
        if(enable==impactEnabled_&&(!enable||(active==impactActor_&&kind==impactTag_)))return;
        impactTag_=kind;
        impactActor_=active;impactEnabled_=enable;
        visitImpactShapes([&](physx::PxShape* s){
            auto f=s->getSimulationFilterData();
            if(f.word3&&!fracture::watched(f.word3))return;
            f.word3=enable?impactTag_:0;s->setSimulationFilterData(f);
        });
    }
    template<class F> void visitImpactShapes(F f)const{
        if(compoundRoot_&&!compoundShapes_.empty()){
            for(auto* s:compoundShapes_)f(const_cast<physx::PxShape*>(s));
        }else for(unsigned i=0;i<actor_->getNbShapes();i++){
            physx::PxShape* s=nullptr;if(actor_->getShapes(&s,1,i))f(s);
        }
    }
    const auto& compoundShapes()const noexcept{return compoundShapes_;}
    [[nodiscard]] glm::vec3 GetPosition() const {
        const auto p=actor_->getGlobalPose().p;
        return {p.x,p.y,p.z};
    }
    [[nodiscard]] glm::vec3 GetCollisionOffset()const{return sourceDesc_.collisionOffset;}
    [[nodiscard]] glm::mat4 GetMatrix() const {
        const auto pose=actor_->getGlobalPose();
        const glm::quat q{pose.q.w,pose.q.x,pose.q.y,pose.q.z};
        return glm::scale(glm::translate(glm::mat4{1},glm::vec3{pose.p.x,pose.p.y,pose.p.z})*glm::mat4_cast(q),size_);
    }
    struct Properties {
        glm::vec3 position{0},rotationDegrees{0},scale{1},velocity{0},angularVelocity{0};
        float mass=0,staticFriction=PhysicsDefaults::staticFriction,dynamicFriction=PhysicsDefaults::dynamicFriction,restitution=PhysicsDefaults::restitution;
        float linearDamping=PhysicsDefaults::linearDamping,angularDamping=PhysicsDefaults::angularDamping;
        bool isStatic=true,sleeping=false;
    };
    [[nodiscard]] Properties GetProperties() const {
        Properties value;value.staticFriction=sourceDesc_.staticFriction;value.dynamicFriction=sourceDesc_.dynamicFriction;value.restitution=sourceDesc_.restitution;
        const auto pose=actor_->getGlobalPose();
        value.position={pose.p.x,pose.p.y,pose.p.z};
        value.rotationDegrees=continuousRotation(glm::quat{pose.q.w,pose.q.x,pose.q.y,pose.q.z});
        value.scale=size_;
        if(const auto* dynamic=actor_->is<physx::PxRigidDynamic>()) {
            value.isStatic=false; auto* active=compoundRoot_?compoundRoot_:dynamic;
            value.sleeping=!active->getScene()||active->isSleeping(); value.mass=componentMass_>0?componentMass_:dynamic->getMass();
            auto v=dynamic->getLinearVelocity();
            const auto w=dynamic->getAngularVelocity();
            if(componentMass_>0)v+=w.cross(pose.q.rotate(componentCenter_-dynamic->getCMassLocalPose().p));
            value.velocity={v.x,v.y,v.z}; value.angularVelocity={w.x,w.y,w.z};
            value.linearDamping=dynamic->getLinearDamping(); value.angularDamping=dynamic->getAngularDamping();
        }
        physx::PxShape* shape=nullptr;
        if(actor_->getShapes(&shape,1)==1) {
            physx::PxMaterial* material=nullptr;
            if(shape->getMaterials(&material,1)==1) {
                value.staticFriction=material->getStaticFriction(); value.dynamicFriction=material->getDynamicFriction();
                value.restitution=material->getRestitution();
            }
        }
        return value;
    }
    // Build first; callers release constraints before replacing an actor.
    std::unique_ptr<RigidBody> replacement(bool isStatic) const {
        if(sourceDesc_.terrain&&!isStatic)throw std::logic_error("Terrain heightfield must remain static.");
        auto desc=sourceDesc_;const auto p=GetProperties();
        desc.isStatic=isStatic;desc.position=p.position;
        desc.rotation=glm::quat(glm::radians(p.rotationDegrees));
        desc.staticFriction=p.staticFriction;desc.dynamicFriction=p.dynamicFriction;desc.restitution=p.restitution;
        desc.triangleCollision=sourceDesc_.triangleCollision&&isStatic;
        if(sourceDesc_.triangleCollision&&!isStatic)desc.shape=BodyShape::ConvexMesh;
        auto result=std::unique_ptr<RigidBody>(new RigidBody(state_,desc));
        result->sourceDesc_=sourceDesc_;result->poseRevision_=poseRevision_;
        result->displayRotation_=displayRotation_;result->displayOrientation_=displayOrientation_;result->displayRotationValid_=displayRotationValid_;
        result->collisionJob_=collisionJob_;result->requestedCollision_=requestedCollision_;result->collisionError_=collisionError_;
        result->dynamicMemory_=p.isStatic?dynamicMemory_:p;
        if(!isStatic) {
            const auto& saved=result->dynamicMemory_;
            if(saved.mass>0)result->SetMass(saved.mass);
            result->SetDamping(saved.linearDamping,saved.angularDamping);
            result->SetVelocity(saved.velocity);result->SetAngularVelocity(saved.angularVelocity);
        }
        if(!simulationActor()->getScene())result->SetSceneEnabled(false);
        return result;
    }
    // Keep the existing actor and joint frames while replacing a fractured skin.
    void replaceFractureHulls(ConvexDecomposition::Result hulls,float fraction){
        auto d=sourceDesc_;auto current=GetProperties();
        d.isStatic=current.isStatic;d.position=current.position;
        auto q=actor_->getGlobalPose().q;d.rotation={q.w,q.x,q.y,q.z};
        d.staticFriction=current.staticFriction;d.dynamicFriction=current.dynamicFriction;d.restitution=current.restitution;
        d.shape=BodyShape::ConvexMesh;d.generation.mode=CollisionMode::Authored;
        d.triangleCollision=false;d.primitiveCollision=false;
        d.collisionVertices.clear();d.collisionIndices.clear();
        d.generatedHulls=d.authoredHulls=std::move(hulls);
        replaceGeometry(std::move(d));
        if(!current.isStatic)SetMass(std::max(.001f,current.mass*fraction));
        impactActor_=nullptr;
    }
    void SetStatic(bool value) {
        if(value==GetProperties().isStatic)return;
        auto next=replacement(value);*this=std::move(*next);
    }
    bool supportsCollisionGeneration() const {return !sourceDesc_.collisionIndices.empty();}
    bool hasAuthoredCollision() const {return bool(sourceDesc_.authoredHulls);}
    bool hasPrimitiveCollision() const {return !sourceDesc_.terrain&&(sourceDesc_.primitiveCollision||sourceDesc_.shape!=BodyShape::ConvexMesh);}
    const CollisionSettings& collisionSettings() const {return collisionJob_.valid()?requestedCollision_:sourceDesc_.generation;}
    bool collisionPending() const {return collisionJob_.valid();}
    const std::string& collisionError() const {return collisionError_;}
    void requestCollision(CollisionSettings settings) {
        settings.validate();if(!supportsCollisionGeneration())throw std::logic_error("No source mesh for collision generation.");
        collisionError_.clear();collisionJob_={};requestedCollision_=settings;
        if(settings.mode==CollisionMode::Decomposition)
            collisionJob_=ConvexDecomposition::request(sourceDesc_.collisionVertices,sourceDesc_.collisionIndices,settings);
        else applyCollision(settings,{});
    }
    void pollCollision() {
        if(!ConvexDecomposition::ready(collisionJob_))return;
        try {auto hulls=collisionJob_.get();collisionJob_={};applyCollision(requestedCollision_,std::move(hulls));}
        catch(const std::exception& e){collisionJob_={};collisionError_=e.what();}
    }
    std::uint64_t collisionFamily()const noexcept{return sourceDesc_.collisionFamily;}
    // Own the local-space recipe, including authored/cooked hulls. No actor or world is retained.
    std::shared_ptr<const RigidBodyDesc> captureCollision()const{
        auto copy=std::make_shared<RigidBodyDesc>(sourceDesc_);
        if(collisionJob_.valid()){
            copy->generatedHulls=collisionJob_.get();
            copy->generation=requestedCollision_;
            copy->collisionMaxVertices=static_cast<physx::PxU16>(requestedCollision_.maxVertices);
        }
        return copy;
    }
    BodyShape collisionShape() const {return sourceDesc_.shape;}
    void SetCollisionShape(BodyShape shape) {
        if(!hasPrimitiveCollision()||sourceDesc_.generation.mode!=CollisionMode::Primitive)throw std::logic_error("Base shape is unavailable.");
        auto desc=sourceDesc_;auto current=GetProperties();desc.shape=shape;desc.isStatic=current.isStatic;desc.position=current.position;
        const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};desc.staticFriction=current.staticFriction;desc.dynamicFriction=current.dynamicFriction;desc.restitution=current.restitution;
        replaceGeometry(std::move(desc));
    }
    std::unique_ptr<RigidBody> PrepareAffineScale(glm::vec3 value,const glm::mat3& localTransform) const {
        if(!Finite(value)||glm::any(glm::lessThanEqual(value,glm::vec3(0))))throw std::invalid_argument("Invalid affine scale.");
        auto desc=sourceDesc_;const auto current=GetProperties();
        desc.size=value;desc.isStatic=current.isStatic;desc.position=current.position;
        const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};
        const auto transform=glm::mat3(glm::scale(glm::mat4(1),glm::vec3(1)/value))*localTransform*
            glm::mat3(glm::scale(glm::mat4(1),size_));
        for(auto& vertex:desc.collisionVertices)vertex=transform*vertex;
        const auto deform=[&](ConvexDecomposition::Result hulls) -> ConvexDecomposition::Result {
            if(!hulls)return hulls;
            auto copy=std::make_shared<ConvexDecomposition::Hulls>(*hulls);
            for(auto& hull:*copy)for(auto& vertex:hull)vertex=transform*vertex;
            return copy;
        };
        desc.generatedHulls=deform(desc.generatedHulls);desc.authoredHulls=deform(desc.authoredHulls);
        auto prepared=std::unique_ptr<RigidBody>(new RigidBody(state_,desc));prepared->SetSceneEnabled(false);
        return prepared;
    }
    void ApplyAffineScale(std::unique_ptr<RigidBody> prepared) {
        auto desc=prepared->sourceDesc_;
        replaceGeometry(std::move(desc),std::move(prepared));collisionJob_={};
    }
    void ClearCollisionFamily() {SetCollisionFamily(0);}
    void SetCollisionFamily(std::uint64_t family) {
        sourceDesc_.collisionFamily=family;sourceDesc_.excludeFamilyContacts=family!=0;
        applyFamilyFilter(family,family!=0);
    }
    // Runtime-only filtering for a fixed group must not leak into archives or clones.
    void restoreFamilyFilter(){applyFamilyFilter(sourceDesc_.collisionFamily,sourceDesc_.excludeFamilyContacts);}
    void applyFamilyFilter(std::uint64_t family,bool exclude) {
        for(physx::PxU32 i=0;i<actor_->getNbShapes();++i) {
            physx::PxShape* shape=nullptr;actor_->getShapes(&shape,1,i);
            shape->setSimulationFilterData(physx::PxFilterData(static_cast<physx::PxU32>(family),static_cast<physx::PxU32>(family>>32),exclude?1u:0u,sourceDesc_.terrain?HeightFieldCollision::filterTag:impactEnabled_?impactTag_:0));
        }
        if(actor_->getScene())actor_->getScene()->resetFiltering(*actor_);
    }
    // Replace only the shapes, preserving actor identity, pose and physical material.
    void SetTerrainGeometry(std::shared_ptr<const TerrainData> terrain,glm::vec3 dimensions=glm::vec3(0),std::span<const physx::PxHeightFieldSample> prepared={},std::shared_ptr<const HeightFieldCollision::Prepared> cooked={}) {
        if(!GetProperties().isStatic)throw std::logic_error("Terrain requires a static body.");
        const bool resize=dimensions!=glm::vec3(0)&&dimensions!=size_;
        if(terrain&&!resize&&sourceDesc_.terrain&&terrain->resolution==sourceDesc_.terrain->resolution&&terrain->visibleBounds==sourceDesc_.terrain->visibleBounds&&terrain->heights.sharesStorage(sourceDesc_.terrain->heights)) {
            sourceDesc_.terrain=std::move(terrain);collisionError_.clear();return;
        }
        if(terrain&&!resize&&sourceDesc_.terrain&&actor_->getNbShapes()>1&&HeightFieldCollision::updateTiled(*actor_,*terrain,*sourceDesc_.terrain,size_,sourceDesc_.collisionOffset)) {sourceDesc_.terrain=std::move(terrain);collisionError_.clear();++poseRevision_;return;}
        if(terrain&&!resize&&sourceDesc_.terrain&&actor_->getNbShapes()==1) {
            physx::PxShape* shape=nullptr;actor_->getShapes(&shape,1);
            if(HeightFieldCollision::update(*shape,*terrain,*sourceDesc_.terrain,size_,sourceDesc_.collisionOffset,prepared)) {
                sourceDesc_.terrain=std::move(terrain);collisionError_.clear();++poseRevision_;return;
            }
        }
        auto desc=sourceDesc_;const auto current=GetProperties();
        desc.position=current.position;const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};
        desc.staticFriction=current.staticFriction;desc.dynamicFriction=current.dynamicFriction;desc.restitution=current.restitution;
        desc.generation.mode=CollisionMode::Primitive;desc.createCollisionShape=true;
        desc.generatedHulls.reset();desc.authoredHulls.reset();
        desc.terrain=std::move(terrain);desc.terrainPrepared=std::move(cooked);desc.triangleCollision=false;desc.primitiveCollision=!desc.terrain;
        if(resize)desc.size=dimensions;
        desc.shape=BodyShape::Box;desc.collisionVertices.clear();desc.collisionIndices.clear();
        replaceGeometry(std::move(desc));sourceDesc_.terrainPrepared.reset();collisionJob_={};collisionError_.clear();++poseRevision_;
    }
    void SetTerrainRootGeometry() {
        auto desc=sourceDesc_;const auto current=GetProperties();desc.size=glm::vec3(1);desc.position=current.position;
        const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};desc.staticFriction=current.staticFriction;desc.dynamicFriction=current.dynamicFriction;desc.restitution=current.restitution;
        desc.terrain.reset();desc.generation.mode=CollisionMode::None;desc.createCollisionShape=false;desc.primitiveCollision=false;desc.triangleCollision=false;
        replaceGeometry(std::move(desc));++poseRevision_;
    }
    void SetScale(glm::vec3 value) {
        if(value==size_)return;
        auto desc=sourceDesc_;const auto current=GetProperties();desc.size=value;desc.isStatic=current.isStatic;desc.position=current.position;
        const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};
        desc.staticFriction=current.staticFriction;desc.dynamicFriction=current.dynamicFriction;desc.restitution=current.restitution;
        replaceGeometry(std::move(desc));++poseRevision_;
    }
    std::uint64_t poseRevision() const noexcept {return poseRevision_;}
    void RememberDynamicProperties(const Properties& p) {dynamicMemory_=p;}
    float DefaultMass() const {
        if(componentMass_>0)return componentDefaultMass_;
        const auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic||!dynamic->getNbShapes())return 1.f;
        return CollisionLibrary::MassProperties(*dynamic,sourceDesc_.density).mass;
    }
    void SetMass(float mass) {
        if(compoundRoot_)disconnectJoints();
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic || !std::isfinite(mass) || mass<=0) throw std::invalid_argument("Invalid dynamic body mass.");
        const auto inertia=dynamic->getMassSpaceInertiaTensor()*(mass/dynamic->getMass());
        dynamic->setMass(mass); dynamic->setMassSpaceInertiaTensor(inertia);
    }
    void SetVelocity(glm::vec3 velocity) {
        if(compoundRoot_)disconnectJoints();
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic || editorMoving_) throw std::logic_error("Cannot set velocity on a static body or during an editor move.");
        if(!std::isfinite(velocity.x)||!std::isfinite(velocity.y)||!std::isfinite(velocity.z))
            throw std::invalid_argument("Velocity must be finite.");
        dynamic->setLinearVelocity({velocity.x,velocity.y,velocity.z});
    }
    void SetPose(glm::vec3 position,glm::vec3 rotationDegrees) {
        if(!Finite(position)||!Finite(rotationDegrees)) throw std::invalid_argument("Invalid body pose.");
        const auto q=glm::normalize(glm::quat(glm::radians(rotationDegrees)));
        setActorPose(physx::PxTransform({position.x,position.y,position.z},{q.x,q.y,q.z,q.w}));
        displayRotation_=rotationDegrees;displayOrientation_=q;displayRotationValid_=true;
    }
    void SetAngularVelocity(glm::vec3 velocity) {
        if(compoundRoot_)disconnectJoints();
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic||!Finite(velocity)) throw std::invalid_argument("Invalid angular velocity.");
        dynamic->setAngularVelocity({velocity.x,velocity.y,velocity.z});
    }
    void SetDamping(float linear,float angular) {
        if(compoundRoot_)disconnectJoints();
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic||!std::isfinite(linear)||!std::isfinite(angular)||linear<0||angular<0)
            throw std::invalid_argument("Invalid damping.");
        dynamic->setLinearDamping(linear); dynamic->setAngularDamping(angular);
        if(dynamic->getScene())dynamic->wakeUp();
    }
    void SetMaterial(float staticFriction,float dynamicFriction,float restitution) {
        if(!std::isfinite(staticFriction)||!std::isfinite(dynamicFriction)||!std::isfinite(restitution)||
           staticFriction<0||dynamicFriction<0||restitution<0||restitution>1)
            throw std::invalid_argument("Invalid physics material.");
        // All collision shapes of this body share its own material, including torus segments.
        sourceDesc_.staticFriction=staticFriction;sourceDesc_.dynamicFriction=dynamicFriction;sourceDesc_.restitution=restitution;
        physx::PxShape* shape=nullptr;
        physx::PxMaterial* material=nullptr;
        if(actor_->getShapes(&shape,1)==1 && shape->getMaterials(&material,1)==1) {
            material->setStaticFriction(staticFriction);
            material->setDynamicFriction(dynamicFriction);
            material->setRestitution(restitution);
        }
        if(auto* dynamic=const_cast<physx::PxRigidActor*>(simulationActor())->is<physx::PxRigidDynamic>();dynamic&&dynamic->getScene())dynamic->wakeUp();
    }

    // A direct editor move must not compete with gravity or a mouse spring joint.
    void BeginEditorMove() {
        if(compoundRoot_)disconnectJoints();
        if(editorMoving_) return;
        if(auto* body=actor_->is<physx::PxRigidDynamic>()) {
            savedFlags_=body->getRigidBodyFlags();
            savedVelocity_=body->getLinearVelocity(); savedAngularVelocity_=body->getAngularVelocity();
            body->setRigidBodyFlag(physx::PxRigidBodyFlag::eENABLE_CCD,false);
            body->setRigidBodyFlag(physx::PxRigidBodyFlag::eKINEMATIC,true);
        }
        editorMoving_=true;
    }
    // Exact support projection of simulation shapes, including their local poses and mesh scales.
    float MinimumProjection(glm::vec3 direction) const {
        using namespace physx;
        const PxVec3 n(direction.x,direction.y,direction.z);
        float minimum=std::numeric_limits<float>::max();
        for(PxU32 i=0;i<actor_->getNbShapes();++i) {
            PxShape* shape=nullptr;actor_->getShapes(&shape,1,i);
            if(!shape->getFlags().isSet(PxShapeFlag::eSIMULATION_SHAPE))continue;
            const auto pose=actor_->getGlobalPose()*shape->getLocalPose();
            const auto local=pose.q.rotateInv(n);const auto& geometry=shape->getGeometry();
            float value=pose.p.dot(n);
            switch(geometry.getType()) {
            case PxGeometryType::eBOX: {
                const auto h=static_cast<const PxBoxGeometry&>(geometry).halfExtents;
                value-=std::abs(local.x)*h.x+std::abs(local.y)*h.y+std::abs(local.z)*h.z;break;
            }
            case PxGeometryType::eSPHERE:value-=static_cast<const PxSphereGeometry&>(geometry).radius*n.magnitude();break;
            case PxGeometryType::eCAPSULE: {
                const auto& c=static_cast<const PxCapsuleGeometry&>(geometry);
                value-=std::abs(local.x)*c.halfHeight+c.radius*n.magnitude();break;
            }
            case PxGeometryType::eCONVEXMESH: {
                const auto& c=static_cast<const PxConvexMeshGeometry&>(geometry);float support=std::numeric_limits<float>::max();
                for(PxU32 j=0;j<c.convexMesh->getNbVertices();++j)support=std::min(support,local.dot(c.scale.transform(c.convexMesh->getVertices()[j])));
                value+=support;break;
            }
            default: {
                PxBounds3 bounds;if(!PxGeometryQuery::computeGeomBounds(bounds,geometry,pose))continue;
                const auto e=bounds.getExtents();value=bounds.getCenter().dot(n)-std::abs(n.x)*e.x-std::abs(n.y)*e.y-std::abs(n.z)*e.z;break;
            }
            }
            minimum=std::min(minimum,value);
        }
        return minimum;
    }
    bool PlacementSeparation(const RigidBody& other,glm::vec3& correction) const {
        using namespace physx;
        if(!actor_->getWorldBounds().intersects(other.actor_->getWorldBounds())) return false;
        float deepest=0; bool overlaps=false;
        for(PxU32 i=0;i<actor_->getNbShapes();++i) {
            PxShape* a=nullptr; actor_->getShapes(&a,1,i);
            if(!a->getFlags().isSet(PxShapeFlag::eSIMULATION_SHAPE)) continue;
            for(PxU32 j=0;j<other.actor_->getNbShapes();++j) {
                PxShape* b=nullptr; other.actor_->getShapes(&b,1,j);
                if(!b->getFlags().isSet(PxShapeFlag::eSIMULATION_SHAPE)) continue;
                PxVec3 direction; float depth=0;
                if(PxGeometryQuery::computePenetration(direction,depth,a->getGeometry(),actor_->getGlobalPose()*a->getLocalPose(),
                    b->getGeometry(),other.actor_->getGlobalPose()*b->getLocalPose()) && depth>0) {
                    overlaps=true;
                    if(depth>deepest) { deepest=depth; correction=glm::vec3(direction.x,direction.y,direction.z)*(depth+.005f); }
                }
            }
        }
        return overlaps;
    }
    void SetSceneEnabled(bool enabled) {
        if(!enabled||compoundRoot_)disconnectJoints();
        if(!enabled&&actorChange)actorChange(0);
        if(enabled) {
            if(!actor_->getScene() && !state_->scene->addActor(*actor_))
                throw std::runtime_error("Cannot add rigid body to scene.");
        } else if(auto* scene=actor_->getScene()) scene->removeActor(*actor_);
        if(enabled&&actorChange)actorChange(1);
    }
    void SetEditorPosition(glm::vec3 position) {
        if(!Finite(position)) return;
        auto pose=actor_->getGlobalPose(); pose.p={position.x,position.y,position.z};
        setActorPose(pose);
    }
    void EndEditorMove() noexcept {
        if(!editorMoving_) return;
        if(auto* body=actor_->is<physx::PxRigidDynamic>()) {
            body->setRigidBodyFlags(savedFlags_);
            if(!savedFlags_.isSet(physx::PxRigidBodyFlag::eKINEMATIC)) {
                body->setLinearVelocity(savedVelocity_); body->setAngularVelocity(savedAngularVelocity_);
                if(body->getScene())body->wakeUp();
            }
        }
        editorMoving_=false;
        ++poseRevision_;
    }

private:
    glm::vec3 continuousRotation(glm::quat orientation) const {
        if(displayRotationValid_) {
            const auto difference=orientation*(glm::dot(orientation,displayOrientation_)<0?-1.f:1.f)-displayOrientation_;
            if(glm::dot(difference,difference)<1e-12f)return displayRotation_;
        }
        const auto basis=glm::mat3_cast(orientation);
        const float cosine=std::hypot(basis[0].x,basis[0].y);
        const auto nearest=[&](glm::vec3 angles) {
            if(displayRotationValid_)for(int axis=0;axis<3;++axis)
                angles[axis]+=360.f*std::round((displayRotation_[axis]-angles[axis])/360.f);
            return angles;
        };
        glm::vec3 result;
        if(cosine<1e-6f) {
            const float sign=basis[0].z<0?1.f:-1.f;
            result=displayRotationValid_?displayRotation_:glm::vec3(0);
            const float coupled=glm::degrees(std::atan2(sign*basis[1].x,basis[1].y));
            const float correction=std::remainder(coupled-(result.x-sign*result.z),360.f);
            result.x+=correction*.5f;result.z-=sign*correction*.5f;
            result.y=nearest(glm::vec3(0,sign*90.f,0)).y;
        } else {
            const auto canonical=glm::degrees(glm::vec3(std::atan2(basis[1].z,basis[2].z),
                std::atan2(-basis[0].z,cosine),std::atan2(basis[0].y,basis[0].x)));
            result=nearest(canonical);
            if(displayRotationValid_) {
                const auto alternative=nearest(glm::vec3(canonical.x+180.f,180.f-canonical.y,canonical.z+180.f));
                if(glm::dot(alternative-displayRotation_,alternative-displayRotation_)<glm::dot(result-displayRotation_,result-displayRotation_))result=alternative;
            }
        }
        displayRotation_=result;displayOrientation_=orientation;displayRotationValid_=true;
        return result;
    }
    mutable glm::vec3 displayRotation_{0};
    mutable glm::quat displayOrientation_{1,0,0,0};
    mutable bool displayRotationValid_=false;
    ConvexDecomposition::Job collisionJob_;
    CollisionSettings requestedCollision_;
    std::string collisionError_;
    void applyCollision(CollisionSettings settings,ConvexDecomposition::Result hulls) {
        using namespace physx;
        auto desc=sourceDesc_;const auto current=GetProperties();
        desc.isStatic=current.isStatic;desc.position=current.position;
        const auto q=actor_->getGlobalPose().q;desc.rotation={q.w,q.x,q.y,q.z};
        desc.generation=settings;desc.collisionMaxVertices=static_cast<PxU16>(settings.maxVertices);desc.generatedHulls=std::move(hulls);
        desc.staticFriction=current.staticFriction;desc.dynamicFriction=current.dynamicFriction;desc.restitution=current.restitution;
        if(settings.mode==CollisionMode::Authored)desc.generatedHulls=desc.authoredHulls;
        replaceGeometry(std::move(desc));
    }
    void replaceGeometry(RigidBodyDesc desc,std::unique_ptr<RigidBody> prepared={}) {
        disconnectJoints();
        using namespace physx;
        auto* scene=actor_->is<PxRigidStatic>()?actor_->getScene():nullptr;
        const auto previousBounds=scene&&actor_->getNbShapes()?actor_->getWorldBounds(1.f):PxBounds3::empty();
        if(!prepared){prepared=std::unique_ptr<RigidBody>(new RigidBody(state_,desc));prepared->SetSceneEnabled(false);}
        auto* dynamic=actor_->is<PxRigidDynamic>();auto* newDynamic=prepared->actor_->is<PxRigidDynamic>();
        if(dynamic&&prepared->actor_->getNbShapes())prepared->SetMass(dynamic->getMass()*(desc.size.x*desc.size.y*desc.size.z)/(size_.x*size_.y*size_.z));
        std::vector<PxShape*> old(actor_->getNbShapes()),next(prepared->actor_->getNbShapes());
        actor_->getShapes(old.data(),static_cast<PxU32>(old.size()));prepared->actor_->getShapes(next.data(),static_cast<PxU32>(next.size()));
        for(auto* shape:next){shape->acquireReference();prepared->actor_->detachShape(*shape);}
        std::size_t attached=0;
        for(;attached<next.size();++attached)if(!actor_->attachShape(*next[attached]))break;
        if(attached!=next.size()) {
            for(std::size_t i=0;i<attached;++i)actor_->detachShape(*next[i]);
            for(auto* shape:next)shape->release();
            throw std::runtime_error("Cannot replace collision shapes.");
        }
        for(auto* shape:old)actor_->detachShape(*shape);
        for(auto* shape:next)shape->release();
        if(dynamic && !next.empty()) {
            dynamic->setMass(newDynamic->getMass());
            dynamic->setMassSpaceInertiaTensor(newDynamic->getMassSpaceInertiaTensor());
            dynamic->setCMassLocalPose(newDynamic->getCMassLocalPose());
            if(dynamic->getScene()&&!dynamic->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC))dynamic->wakeUp();
        }
        size_=desc.size;sourceDesc_=std::move(desc);
        if(scene){wakeDynamicOverlaps(scene,previousBounds);if(actor_->getNbShapes())wakeDynamicOverlaps(scene,actor_->getWorldBounds(1.f));}
    }
    void setActorPose(const physx::PxTransform& pose) {
        using namespace physx;
        if(compoundRoot_)disconnectJoints();
        const auto previous=actor_->getGlobalPose();
        const bool changed=previous.p!=pose.p||previous.q.x!=pose.q.x||previous.q.y!=pose.q.y||previous.q.z!=pose.q.z||previous.q.w!=pose.q.w;
        auto* scene=changed&&actor_->is<PxRigidStatic>()&&actor_->getNbShapes()?actor_->getScene():nullptr;
        const auto bounds=scene?actor_->getWorldBounds(1.f):PxBounds3::empty();
        actor_->setGlobalPose(pose);++poseRevision_;
        if(scene){wakeDynamicOverlaps(scene,bounds);wakeDynamicOverlaps(scene,actor_->getWorldBounds(1.f));}
    }
    static bool Finite(glm::vec3 v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }
    bool editorMoving_=false;
    physx::PxRigidBodyFlags savedFlags_;
    physx::PxVec3 savedVelocity_{0},savedAngularVelocity_{0};
    std::shared_ptr<physics_detail::WorldState> state_;
    glm::vec3 size_;
    RigidBodyDesc sourceDesc_;
    Properties dynamicMemory_{ };
    std::uint64_t poseRevision_=0;
    physics_detail::Owner<physx::PxRigidActor> actor_;
};
} // namespace engine
