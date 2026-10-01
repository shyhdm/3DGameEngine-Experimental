#pragma once
#include "Physics/PhysicsWorld.h"
#include "Physics/ConvexDecomposition.h"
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
    std::vector<glm::vec3> collisionVertices;
    std::vector<std::uint32_t> collisionIndices;
    CollisionSettings generation;
    ConvexDecomposition::Result generatedHulls;
    bool triangleCollision=false;
    bool primitiveCollision=false;
    std::uint64_t collisionFamily=0;
    bool excludeFamilyContacts=false;
    bool createCollisionShape=true; // Static joint anchors can omit geometry.
    physx::PxU16 collisionMaxVertices=64;
    bool collisionGPUData=true;
};

class RigidBody final {
public:
    RigidBody(PhysicsWorld& world,const RigidBodyDesc& desc)
        :RigidBody(world.state_,desc) {}
private:
    RigidBody(std::shared_ptr<physics_detail::WorldState> state,const RigidBodyDesc& desc)
        :state_(std::move(state)),size_(desc.size),sourceDesc_(desc) {
        using namespace physx;
        const auto finite=[](glm::vec3 v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); };
        const float qLength=glm::dot(desc.rotation,desc.rotation);
        if(!finite(desc.position) || !finite(size_) || glm::any(glm::lessThanEqual(size_,glm::vec3{0})) ||
           !std::isfinite(qLength) || qLength<1e-12f || !std::isfinite(desc.density) || desc.density<=0 ||
           !std::isfinite(desc.staticFriction) || desc.staticFriction<0 ||
           !std::isfinite(desc.dynamicFriction) || desc.dynamicFriction<0 ||
           !std::isfinite(desc.restitution) || desc.restitution<0 || desc.restitution>1 ||
           (static_cast<unsigned>(desc.shape)>static_cast<unsigned>(BodyShape::ConvexMesh)))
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
        if(desc.createCollisionShape && desc.generation.mode!=CollisionMode::None) {
            if(desc.generation.mode==CollisionMode::Authored) {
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
            else state_->collisions->Attach(*actor_,desc.shape,size_,*material,desc.collisionVertices,desc.collisionMaxVertices,desc.collisionGPUData);
        }
        if(desc.collisionFamily) {
            const PxFilterData filter(static_cast<PxU32>(desc.collisionFamily),static_cast<PxU32>(desc.collisionFamily>>32),desc.excludeFamilyContacts?1u:0u,0);
            for(PxU32 i=0;i<actor_->getNbShapes();++i){PxShape* shape=nullptr;actor_->getShapes(&shape,1,i);shape->setSimulationFilterData(filter);}
        }
        if(auto* dynamic=actor_->is<PxRigidDynamic>()) {
            if(actor_->getNbShapes())CollisionLibrary::UpdateMass(*dynamic,desc.density);
            else {dynamic->setMass(.001f);dynamic->setMassSpaceInertiaTensor({.001f,.001f,.001f});}
            dynamic->setAngularDamping(0.2f);
            dynamic->setRigidBodyFlag(PxRigidBodyFlag::eENABLE_CCD,true);
        }
        state_->scene->addActor(*actor_);
    }
public:
    RigidBody(const RigidBody&)=delete;
    RigidBody& operator=(const RigidBody&)=delete;
    RigidBody(RigidBody&&)=default;
    // Keep the old world's lifetime until its actor has been released.
    RigidBody& operator=(RigidBody&& other) noexcept {
        if(this!=&other) {
            actor_.reset();
            state_=std::move(other.state_); size_=other.size_;
            sourceDesc_=std::move(other.sourceDesc_);dynamicMemory_=other.dynamicMemory_;poseRevision_=other.poseRevision_;
            actor_=std::move(other.actor_);
            editorMoving_=other.editorMoving_; savedFlags_=other.savedFlags_;
            savedVelocity_=other.savedVelocity_; savedAngularVelocity_=other.savedAngularVelocity_;
        }
        return *this;
    }
    [[nodiscard]] const physx::PxRigidActor* GetActor() const noexcept { return actor_.get(); }
    [[nodiscard]] glm::vec3 GetPosition() const {
        const auto p=actor_->getGlobalPose().p;
        return {p.x,p.y,p.z};
    }
    [[nodiscard]] glm::mat4 GetMatrix() const {
        const auto pose=actor_->getGlobalPose();
        const glm::quat q{pose.q.w,pose.q.x,pose.q.y,pose.q.z};
        return glm::scale(glm::translate(glm::mat4{1},glm::vec3{pose.p.x,pose.p.y,pose.p.z})*glm::mat4_cast(q),size_);
    }
    struct Properties {
        glm::vec3 position{0},rotationDegrees{0},scale{1},velocity{0},angularVelocity{0};
        float mass=0,staticFriction=0,dynamicFriction=0,restitution=0,linearDamping=0,angularDamping=0;
        bool isStatic=true,sleeping=false;
    };
    [[nodiscard]] Properties GetProperties() const {
        Properties value;value.staticFriction=sourceDesc_.staticFriction;value.dynamicFriction=sourceDesc_.dynamicFriction;value.restitution=sourceDesc_.restitution;
        const auto pose=actor_->getGlobalPose();
        value.position={pose.p.x,pose.p.y,pose.p.z};
        value.rotationDegrees=glm::degrees(glm::eulerAngles(glm::quat{pose.q.w,pose.q.x,pose.q.y,pose.q.z}));
        value.scale=size_;
        if(const auto* dynamic=actor_->is<physx::PxRigidDynamic>()) {
            value.isStatic=false; value.sleeping=!dynamic->getScene()||dynamic->isSleeping(); value.mass=dynamic->getMass();
            const auto v=dynamic->getLinearVelocity(),w=dynamic->getAngularVelocity();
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
        auto desc=sourceDesc_;const auto p=GetProperties();
        desc.isStatic=isStatic;desc.position=p.position;
        desc.rotation=glm::quat(glm::radians(p.rotationDegrees));
        desc.staticFriction=p.staticFriction;desc.dynamicFriction=p.dynamicFriction;desc.restitution=p.restitution;
        desc.triangleCollision=sourceDesc_.triangleCollision&&isStatic;
        if(sourceDesc_.triangleCollision&&!isStatic)desc.shape=BodyShape::ConvexMesh;
        auto result=std::unique_ptr<RigidBody>(new RigidBody(state_,desc));
        result->sourceDesc_=sourceDesc_;result->poseRevision_=poseRevision_;
        result->dynamicMemory_=p.isStatic?dynamicMemory_:p;
        if(!isStatic) {
            const auto& saved=result->dynamicMemory_;
            if(saved.mass>0)result->SetMass(saved.mass);
            result->SetDamping(saved.linearDamping,saved.angularDamping);
            result->SetVelocity(saved.velocity);result->SetAngularVelocity(saved.angularVelocity);
        }
        if(!actor_->getScene())result->SetSceneEnabled(false);
        return result;
    }
    void SetStatic(bool value) {
        if(value==GetProperties().isStatic)return;
        auto next=replacement(value);*this=std::move(*next);
    }
    const CollisionSettings& collisionSettings() const {return sourceDesc_.generation;}
    std::uint64_t poseRevision() const noexcept {return poseRevision_;}
    void RememberDynamicProperties(const Properties& p) {dynamicMemory_=p;}
    void SetMass(float mass) {
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic || !std::isfinite(mass) || mass<=0) throw std::invalid_argument("Invalid dynamic body mass.");
        const auto inertia=dynamic->getMassSpaceInertiaTensor()*(mass/dynamic->getMass());
        dynamic->setMass(mass); dynamic->setMassSpaceInertiaTensor(inertia);
    }
    void SetVelocity(glm::vec3 velocity) {
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic || editorMoving_) throw std::logic_error("Cannot set velocity on a static body or during an editor move.");
        if(!std::isfinite(velocity.x)||!std::isfinite(velocity.y)||!std::isfinite(velocity.z))
            throw std::invalid_argument("Velocity must be finite.");
        dynamic->setLinearVelocity({velocity.x,velocity.y,velocity.z});
    }
    void SetPose(glm::vec3 position,glm::vec3 rotationDegrees) {
        if(!Finite(position)||!Finite(rotationDegrees)) throw std::invalid_argument("Invalid body pose.");
        const auto q=glm::normalize(glm::quat(glm::radians(rotationDegrees)));
        actor_->setGlobalPose(physx::PxTransform({position.x,position.y,position.z},{q.x,q.y,q.z,q.w}));++poseRevision_;
    }
    void SetAngularVelocity(glm::vec3 velocity) {
        auto* dynamic=actor_->is<physx::PxRigidDynamic>();
        if(!dynamic||!Finite(velocity)) throw std::invalid_argument("Invalid angular velocity.");
        dynamic->setAngularVelocity({velocity.x,velocity.y,velocity.z});
    }
    void SetDamping(float linear,float angular) {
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
        if(auto* dynamic=actor_->is<physx::PxRigidDynamic>();dynamic&&dynamic->getScene())dynamic->wakeUp();
    }

    // A direct editor move must not compete with gravity or a mouse spring joint.
    void BeginEditorMove() {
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
        if(enabled) {
            if(!actor_->getScene() && !state_->scene->addActor(*actor_))
                throw std::runtime_error("Cannot add rigid body to scene.");
        } else if(auto* scene=actor_->getScene()) scene->removeActor(*actor_);
    }
    void SetEditorPosition(glm::vec3 position) {
        if(!Finite(position)) return;
        auto pose=actor_->getGlobalPose(); pose.p={position.x,position.y,position.z};
        actor_->setGlobalPose(pose);++poseRevision_;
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
    }

private:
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
