#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Physics/SoftBody/SoftGpuBuffer.h"
#include <cudamanager/PxCudaContext.h>
#include <extensions/PxCudaHelpersExt.h>
#include <extensions/PxDeformableVolumeExt.h>
#include <PxDeformableAttachment.h>
#include <extensions/PxD6Joint.h>
#include <array>
#include <map>
#include <glm/gtc/quaternion.hpp>

namespace engine {
// PhysX GPU volume simulation, with a shared engine mesh for all render passes.
class SoftBody final {
public:
    struct Snapshot {
        std::vector<physx::PxVec4> simulation,velocity,collision,rest;
        glm::vec3 rotation{0};float scale=1,mass=1,stiffness=.2f,poisson=.35f;
    };
    SoftBody(PhysicsWorld& world,ModelType type,glm::vec3 position,glm::vec3 velocity,float scale,float mass,unsigned resolution=4)
        :state_(world.state_),type_(type),scale_(scale),mass_(mass) {
        using namespace physx;
        if(!world.UsesGpu())throw std::runtime_error("Soft bodies require GPU physics.");
        if(!finite(position)||!finite(velocity)||!std::isfinite(scale)||scale<.001f||scale>1000||!std::isfinite(mass)||mass<0)
            throw std::invalid_argument("Invalid soft-body position, velocity, scale or mass.");
        cuda_=state_->context->gpuContext();
        try {
            auto* cooked=state_->softMeshes->Get(type,resolution,scale);
            material_=state_->acquireSoftMaterial();material_->setYoungsModulus(20000.f*scale);
            actor_.reset(physics_detail::Require(world.GetPhysics().createDeformableVolume(*cuda_)));
            auto* material=material_;
            physics_detail::Owner<PxShape> shape(physics_detail::Require(world.GetPhysics().createShape(
                PxTetrahedronMeshGeometry(cooked->getCollisionMesh()),&material,1,true,PxShapeFlag::eSIMULATION_SHAPE|PxShapeFlag::eVISUALIZATION)));
            if(!actor_->attachShape(*shape)||!actor_->attachSimulationMesh(*cooked->getSimulationMesh(),*cooked->getDeformableVolumeAuxData()))
                throw std::runtime_error("Cannot attach PhysX soft-body meshes.");
            actor_->setMaxLinearVelocity(std::max(20.f,glm::length(velocity)*1.25f));actor_->setMaxDepenetrationVelocity(10.f);
            PxDeformableVolumeExt::allocateAndInitializeHostMirror(*actor_,cuda_,simulation_,velocity_,collision_,rest_);
            if(!simulation_||!velocity_||!collision_||!rest_)throw std::runtime_error("Cannot allocate soft-body host mirrors.");
            PxDeformableVolumeExt::transform(*actor_,PxTransform(PxVec3(position.x,position.y,position.z)),1,simulation_,velocity_,collision_,rest_);
            if(mass>0)PxDeformableVolumeExt::setMass(*actor_,mass,50,simulation_);
            else {
                PxDeformableVolumeExt::updateMass(*actor_,100.0f,50.0f,simulation_);
                mass_=0;for(PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)if(simulation_[i].w>0)mass_+=1.0f/simulation_[i].w;
            }
            for(PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)velocity_[i]=PxVec4(velocity.x,velocity.y,velocity.z,0);
            upload();SetSimulationSettings(8,false);BuildSurface();UpdateSurface();
            mesh_=std::make_unique<Mesh>(vertices_,indices_);
            gpu_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,indices_);
            mesh_->setGeometryRefresh([this]{RefreshCpuGeometry();},[this]{Sync();});
            world.GetScene().addActor(*actor_);birthRevision_=simulationRevision_=state_->revision;cpuRevision_=gpuRevision_=renderRevision_;
            UpdateBounds();
            const auto [low,high]=GetBounds();flowCenterOffset_=(low+high)*.5f-position;
            releaseEditMirrors();
        }catch(...){release();throw;}
    }
    ~SoftBody(){release();}
    SoftBody(const SoftBody&)=delete;SoftBody& operator=(const SoftBody&)=delete;
    const Mesh& GetMesh()const{return *mesh_;}
    ModelType GetModelType()const{return type_;}
    // Preserve the source's lazy Flow collision proxy, separate from the FEM actor.
    physx::PxRigidActor* GetFlowCollider(){
        using namespace physx;
        const auto [low,high]=GetBounds();const auto p=(low+high)*.5f-flowCenterOffset_;
        if(!flowCollider_){
            physics_detail::Owner<PxRigidStatic> proxy(physics_detail::Require(state_->context->physics->createRigidStatic(PxTransform(PxVec3(p.x,p.y,p.z)))));
            flowMaterial_.reset(physics_detail::Require(state_->context->physics->createMaterial(.6f,.5f,.15f)));
            const BodyShape shapes[]={BodyShape::Box,BodyShape::Plane,BodyShape::Sphere,BodyShape::Cylinder,BodyShape::Cone,BodyShape::Capsule,BodyShape::Torus,BodyShape::TriangularPrism};
            state_->collisions->Attach(*proxy,shapes[static_cast<unsigned>(type_)],glm::vec3(scale_),*flowMaterial_);
            flowCollider_=std::move(proxy);
        }
        flowCollider_->setGlobalPose(PxTransform(PxVec3(p.x,p.y,p.z)));return flowCollider_.get();
    }
    const std::vector<Vertex>& GetVertices()const{const_cast<SoftBody*>(this)->RefreshCpuGeometry();return vertices_;}
    const std::vector<std::uint32_t>& GetIndices()const{return indices_;}
    glm::vec3 GetPosition()const{
        if(state_->revision==birthRevision_)return center_;
        const auto p=actor_->getWorldBounds().getCenter();return {p.x,p.y,p.z};
    }
    std::pair<glm::vec3,glm::vec3> GetBounds()const{
        if(state_->revision==birthRevision_||boundsOverride_)return {cpuLow_,cpuHigh_};
        const auto bounds=actor_->getWorldBounds(1.f);return {{bounds.minimum.x,bounds.minimum.y,bounds.minimum.z},{bounds.maximum.x,bounds.maximum.y,bounds.maximum.z}};
    }
    physx::PxCudaContextManager& GetCuda()const{return *cuda_;}
    physx::PxVec4* GetGpuRenderPositions()const{return actor_->getPositionInvMassBufferD();}
    const std::vector<Vertex>& GetRenderVertices()const{return vertices_;}
    const std::vector<std::uint32_t>& GetRenderIndices()const{return indices_;}
    std::uint64_t RenderRevision(){PrepareFrame();return renderRevision_;}
    static std::uint64_t GlobalRenderRevision()noexcept{return globalRenderRevision_;}
    struct ReadbackStats{std::uint64_t calls=0,bytes=0;};
    static ReadbackStats readbackStats(){return readbacks_;}
    static void resetReadbackStats(){readbacks_={};}
    std::size_t editMirrorBytes()const noexcept{
        return (std::size_t(simulation_!=nullptr)+std::size_t(velocity_!=nullptr))*actor_->getSimulationMesh()->getNbVertices()*sizeof(physx::PxVec4)+std::size_t(rest_!=nullptr)*actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4);
    }
    glm::vec3 GetRotation()const{return rotation_;}
    float GetScale()const{return scale_;}
    float GetMass()const{return mass_;}
    float GetBaseStiffness()const{return baseStiffness_;}
    physx::PxDeformableVolumeMaterial& GetPhysicalMaterial()const{return *material_;}
    std::size_t GetSimulationTetrahedronCount()const{return actor_->getSimulationMesh()->getNbTetrahedrons();}
    void SetMaterial(float stiffness,float poisson){
        if(!std::isfinite(stiffness)||!std::isfinite(poisson))return;
        baseStiffness_=std::clamp(stiffness,.001f,10.f);material_->setYoungsModulus(baseStiffness_*100000.f*scale_);material_->setPoissons(std::clamp(poisson,0.f,.49f));actor_->setWakeCounter(.4f);
    }
    physx::PxDeformableVolume& GetActor()const{return *actor_;}
    void SetSceneEnabled(bool enabled){
        if(!enabled){StopDrag();if(actor_->getScene())actor_->getScene()->removeActor(*actor_);gpu_.reset();mesh_.reset();return;}
        if(!mesh_){
            RefreshCpuGeometry();mesh_=std::make_unique<Mesh>(vertices_,indices_);gpu_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,indices_);
            mesh_->setGeometryRefresh([this]{RefreshCpuGeometry();},[this]{Sync();});gpuRevision_=renderRevision_;UpdateBounds();
        }
        if(!actor_->getScene())state_->scene->addActor(*actor_);
    }
    void SetSimulationSettings(unsigned iterations,bool selfCollision){
        iterations=std::clamp(iterations,4u,16u);
        actor_->setSolverIterationCounts(iterations);
        actor_->setDeformableBodyFlag(physx::PxDeformableBodyFlag::eDISABLE_SELF_COLLISION,!selfCollision);
        actor_->setWakeCounter(.4f);iterations_=iterations;selfCollision_=selfCollision;
    }
    // Simulation updates bounds/revisions only. GPU copies happen in batched
    // rendering or on demand for a selected/individually rendered body.
    void PrepareFrame(){
        const bool advanced=simulationRevision_!=state_->revision;
        if(!advanced&&!edited_)return;
        if(advanced)boundsOverride_=false;
        simulationRevision_=state_->revision;edited_=false;++renderRevision_;++globalRenderRevision_;UpdateBounds();
    }
    void Sync(){SoftBody* body=this;SyncBatch(std::span<SoftBody*>(&body,1));}
    static void SyncBatch(std::span<SoftBody*> bodies){
        std::vector<SoftGpuBuffer::Update> updates;std::vector<SoftBody*> changed;
        for(auto* body:bodies){body->PrepareFrame();if(!body->gpu_||body->gpuRevision_==body->renderRevision_)continue;
            updates.push_back({body->gpu_.get(),{{body->GetGpuRenderPositions(),0,body->vertices_.size()*sizeof(physx::PxVec4)}}});changed.push_back(body);}
        SoftGpuBuffer::UpdateBatch(updates);for(auto* body:changed)body->gpuRevision_=body->renderRevision_;
    }
    void RefreshCpuGeometry(){
        PrepareFrame();if(cpuRevision_==renderRevision_)return;
        const auto bytes=actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4);
        {physx::PxScopedCudaLock lock(*cuda_);if(cuda_->getCudaContext()->memcpyDtoH(collision_,reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),bytes))throw std::runtime_error("Soft-body selection geometry readback failed.");}
        ++readbacks_.calls;readbacks_.bytes+=bytes;UpdateSurface();if(mesh_)mesh_->updateCpuVertices(vertices_);cpuRevision_=renderRevision_;
    }
    Snapshot capture(){
        EditMirrors edit(*this);download();const auto n=actor_->getSimulationMesh()->getNbVertices(),c=actor_->getCollisionMesh()->getNbVertices();
        return {{simulation_,simulation_+n},{velocity_,velocity_+n},{collision_,collision_+c},{rest_,rest_+c},rotation_,scale_,mass_,baseStiffness_,material_->getPoissons()};
    }
    void restore(const Snapshot& value){
        EditMirrors edit(*this);StopDrag();std::copy(value.simulation.begin(),value.simulation.end(),simulation_);std::copy(value.velocity.begin(),value.velocity.end(),velocity_);
        std::copy(value.collision.begin(),value.collision.end(),collision_);std::copy(value.rest.begin(),value.rest.end(),rest_);
        rotation_=value.rotation;scale_=value.scale;mass_=value.mass;SetMaterial(value.stiffness,value.poisson);upload();actor_->setWakeCounter(.4f);
    }
    void SetTransform(glm::vec3 position,glm::vec3 rotation,glm::vec3 scale){
        if(!finite(position)||!finite(rotation)||!finite(scale)||scale.x<=0||std::abs(scale.x-scale.y)>1e-5f||std::abs(scale.x-scale.z)>1e-5f)
            throw std::invalid_argument("Soft bodies require a positive uniform scale.");
        EditMirrors edit(*this);download();UpdateSurface();
        const auto q=glm::normalize(glm::quat(glm::radians(rotation))*glm::inverse(glm::quat(glm::radians(rotation_))));
        const float ratio=scale.x/scale_;
        const auto offset=position-q*(GetPosition()*ratio);
        physx::PxDeformableVolumeExt::transform(*actor_,physx::PxTransform({offset.x,offset.y,offset.z},{q.x,q.y,q.z,q.w}),ratio,simulation_,velocity_,collision_,rest_);
        rotation_=rotation;scale_=scale.x;material_->setYoungsModulus(baseStiffness_*100000.f*scale_);physx::PxDeformableVolumeExt::setMass(*actor_,mass_,50,simulation_);upload();actor_->setWakeCounter(.4f);
    }
    void SetVelocity(glm::vec3 value){
        if(!finite(value))throw std::invalid_argument("Invalid soft-body velocity.");
        EditMirrors edit(*this);download();for(physx::PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)velocity_[i]={value.x,value.y,value.z,0};
        actor_->setMaxLinearVelocity(std::max(20.f,glm::length(value)*1.25f));upload();actor_->setWakeCounter(.4f);
    }
    void SetMass(float value){
        if(!std::isfinite(value)||value<=0)throw std::invalid_argument("Invalid soft-body mass.");
        EditMirrors edit(*this);download();physx::PxDeformableVolumeExt::setMass(*actor_,value,50,simulation_);mass_=value;upload();actor_->setWakeCounter(.4f);
    }
    void BeginDrag(glm::vec3 origin, glm::vec3 direction, float distance)
    {
        using namespace physx;
        StopDrag();
        const PxU32 count = actor_->getSimulationMesh()->getNbVertices();
        if (!dragPositions) dragPositions = PX_EXT_PINNED_MEMORY_ALLOC(PxVec4, *cuda_, count);
        if (!dragPositions) throw std::runtime_error("Cannot allocate soft picking buffer.");
        {
            PxScopedCudaLock lock(*cuda_);
            ++readbacks_.calls; readbacks_.bytes += count * sizeof(PxVec4);
            if (cuda_->getCudaContext()->memcpyDtoH(dragPositions, reinterpret_cast<CUdeviceptr>(actor_->getSimPositionInvMassBufferD()), count * sizeof(PxVec4)) != 0)
                throw std::runtime_error("Cannot read soft drag patch.");
        }
        dragDistance = distance;
        dragTarget = dragDesired = origin + direction * distance;
        dragMass = 0;
        std::vector<std::pair<float, PxU32>> nearest;
        for (PxU32 i = 0; i < count; ++i)
        {
            auto& p = dragPositions[i];
            if (p.w <= 0) continue;
            // The acceleration drive must pull the whole soft body at every mesh resolution.
            dragMass += 1.0f / p.w;
            auto delta = glm::vec3(p.x, p.y, p.z) - dragTarget;
            nearest.push_back({ glm::dot(delta,delta),i });
        }
        if (nearest.empty()) return;
        std::sort(nearest.begin(), nearest.end());
        std::vector<PxU32> ids;
        std::vector<PxVec4> offsets;
        float patchRadiusSquared = 0.0001f;
        const std::size_t pointCount = std::min<std::size_t>(16, nearest.size());
        for (std::size_t i = 0; i < pointCount; ++i)
        {
            auto& candidate = nearest[i];
            auto& p = dragPositions[candidate.second];
            auto offset = glm::vec3(p.x, p.y, p.z) - dragTarget;
            ids.push_back(candidate.second);
            offsets.emplace_back(offset.x, offset.y, offset.z, 0.0f);
            patchRadiusSquared = std::max(patchRadiusSquared, candidate.first);
        }
        try
        {
            PxTransform pose(PxVec3(dragTarget.x, dragTarget.y, dragTarget.z));
            dragAnchor = (*state_->context->physics).createRigidDynamic(pose);
            if (!dragAnchor) throw std::runtime_error("Cannot create soft drag anchor.");
            float mass = std::max(dragMass, 0.001f);
            dragAnchor->setMass(mass);
            dragAnchor->setMassSpaceInertiaTensor(PxVec3(std::max(0.4f * mass * patchRadiusSquared, 0.00001f)));
            dragAnchor->setActorFlag(PxActorFlag::eDISABLE_GRAVITY, true);
            dragAnchor->setMaxLinearVelocity(100.0f);
            dragAnchor->setMaxAngularVelocity(20.0f);
            (*state_->scene).addActor(*dragAnchor);
            dragJoint = PxD6JointCreate((*state_->context->physics), nullptr, pose, dragAnchor, PxTransform(PxIdentity));
            if (!dragJoint) throw std::runtime_error("Cannot create soft drag joint.");
            for (int axis = 0; axis < 6; ++axis) dragJoint->setMotion(static_cast<PxD6Axis::Enum>(axis), PxD6Motion::eFREE);
            PxDeformableAttachmentData desc;
            desc.actor[0] = actor_.get();
            desc.type[0] = PxDeformableAttachmentTargetType::eVERTEX;
            desc.indices[0].data = ids.data();
            desc.indices[0].count = static_cast<PxU32>(ids.size());
            desc.actor[1] = dragAnchor;
            desc.type[1] = PxDeformableAttachmentTargetType::eRIGID;
            desc.coords[1].data = offsets.data();
            desc.coords[1].count = static_cast<PxU32>(offsets.size());
            dragAttachment = (*state_->context->physics).createDeformableAttachment(desc);
            if (!dragAttachment) throw std::runtime_error("Cannot attach soft drag region.");
            UpdateDrag(1.0f / 60.0f);
        }
        catch (...) { StopDrag(); throw; }
        actor_->setWakeCounter(0.4f);
    }

    void MoveDrag(glm::vec3 origin, glm::vec3 direction)
    {
        auto target = origin + direction * dragDistance;
        if (std::isfinite(target.x) && std::isfinite(target.y) && std::isfinite(target.z)) dragDesired = target;
    }

    void UpdateDrag(float deltaTime)
    {
        if (!IsDragging() || !std::isfinite(deltaTime) || deltaTime <= 0) return;
        dragTarget = dragDesired;
        physx::PxD6JointDrive drive(120.0f, 22.0f, PX_MAX_F32, true);
        dragJoint->setDrive(physx::PxD6Drive::eX, drive);
        dragJoint->setDrive(physx::PxD6Drive::eY, drive);
        dragJoint->setDrive(physx::PxD6Drive::eZ, drive);
        dragJoint->setLocalPose(physx::PxJointActorIndex::eACTOR0, physx::PxTransform(physx::PxVec3(dragTarget.x, dragTarget.y, dragTarget.z)));
        dragAnchor->wakeUp();
        actor_->setWakeCounter(0.4f);
    }

    void StopDrag()
    {
        if (dragAttachment) { dragAttachment->release(); dragAttachment = nullptr; }
        if (dragJoint) { dragJoint->release(); dragJoint = nullptr; }
        if (dragAnchor) { dragAnchor->release(); dragAnchor = nullptr; }
        if (actor_) actor_->setWakeCounter(0.4f);
    }

    bool IsDragging() const { return dragAttachment && dragJoint; }

    bool Raycast(glm::vec3 origin, glm::vec3 direction, float& distance) const
    {
        const_cast<SoftBody*>(this)->RefreshCpuGeometry();
        bool found = false;
        for (std::size_t i = 0; i < indices_.size(); i += 3)
        {
            auto point = [&](unsigned int n) {auto& v = vertices_[n]; return v.position; };
            auto a = point(indices_[i]), e1 = point(indices_[i + 1]) - a, e2 = point(indices_[i + 2]) - a;
            auto p = glm::cross(direction, e2); float determinant = glm::dot(e1, p);
            if (std::abs(determinant) < 1e-7f) continue;
            float inverse = 1 / determinant;
            auto t = origin - a; float u = glm::dot(t, p) * inverse;
            if (u < 0 || u>1) continue;
            auto q = glm::cross(t, e1); float v = glm::dot(direction, q) * inverse;
            if (v < 0 || u + v>1) continue;
            float d = glm::dot(e2, q) * inverse;
            if (d >= 0 && d < distance) { distance = d; found = true; }
        }
        return found;
    }
    // Compatibility adapters for engine tools that already have a world-space target.
    void BeginDrag(glm::vec3 target) { BeginDrag(target, glm::vec3(0), 0); }
    void MoveDrag(glm::vec3 target) { MoveDrag(target, glm::vec3(0)); }

private:
    std::shared_ptr<physics_detail::WorldState> state_;
    ModelType type_;float scale_,mass_,baseStiffness_=.2f;glm::vec3 center_{0},rotation_{0};
    physx::PxCudaContextManager* cuda_=nullptr;
    physx::PxDeformableVolumeMaterial* material_=nullptr;
    physics_detail::Owner<physx::PxDeformableVolume> actor_;
    physics_detail::Owner<physx::PxMaterial> flowMaterial_;
    physics_detail::Owner<physx::PxRigidStatic> flowCollider_;
    glm::vec3 flowCenterOffset_{0};
    physx::PxVec4* dragPositions = nullptr;
    physx::PxRigidDynamic* dragAnchor = nullptr;
    physx::PxD6Joint* dragJoint = nullptr;
    physx::PxDeformableAttachment* dragAttachment = nullptr;
    glm::vec3 dragTarget{0}, dragDesired{0};
    float dragDistance = 0, dragMass = 0;
    physx::PxVec4 *simulation_=nullptr,*velocity_=nullptr,*collision_=nullptr,*rest_=nullptr;
    std::vector<Vertex> vertices_;std::vector<std::uint32_t> indices_;std::unique_ptr<Mesh> mesh_;
    std::unique_ptr<SoftGpuBuffer> gpu_;
    std::uint64_t simulationRevision_=0,birthRevision_=0,renderRevision_=1,gpuRevision_=0,cpuRevision_=0;
    unsigned iterations_=0;bool selfCollision_=false,edited_=false,boundsOverride_=false;
    glm::vec3 cpuLow_{0},cpuHigh_{0};inline static ReadbackStats readbacks_{0,0};
    inline static std::uint64_t globalRenderRevision_=0;
    void UpdateBounds(){if(mesh_){const auto [low,high]=GetBounds();mesh_->markGpuGeometry(low,high);}}
    void GeometryEdited(){
        UpdateSurface();if(mesh_)mesh_->updateCpuVertices(vertices_);simulationRevision_=state_->revision;edited_=true;boundsOverride_=true;PrepareFrame();cpuRevision_=renderRevision_;
    }
    static bool finite(glm::vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
    void releaseEditMirrors()noexcept{
        for(auto* buffer:{simulation_,velocity_,rest_})if(buffer)PX_EXT_PINNED_MEMORY_FREE(*cuda_,buffer);
        simulation_=velocity_=rest_=nullptr;
    }
    // Editing/undo needs full state, normal simulation and picking do not.
    struct EditMirrors {
        SoftBody& body;
        explicit EditMirrors(SoftBody& value):body(value){
            try {
                const auto n=body.actor_->getSimulationMesh()->getNbVertices(),c=body.actor_->getCollisionMesh()->getNbVertices();
                body.simulation_=PX_EXT_PINNED_MEMORY_ALLOC(physx::PxVec4,*body.cuda_,n);
                body.velocity_=PX_EXT_PINNED_MEMORY_ALLOC(physx::PxVec4,*body.cuda_,n);
                body.rest_=PX_EXT_PINNED_MEMORY_ALLOC(physx::PxVec4,*body.cuda_,c);
                if(!body.simulation_||!body.velocity_||!body.rest_)throw std::runtime_error("Cannot allocate soft edit buffers.");
            }catch(...){body.releaseEditMirrors();throw;}
        }
        ~EditMirrors(){body.releaseEditMirrors();}
        EditMirrors(const EditMirrors&)=delete;
        EditMirrors& operator=(const EditMirrors&)=delete;
    };
    void release()noexcept{
        StopDrag();flowCollider_.reset();flowMaterial_.reset();gpu_.reset();mesh_.reset();actor_.reset();
        if(dragPositions)PX_EXT_PINNED_MEMORY_FREE(*cuda_,dragPositions);dragPositions=nullptr;
        for(auto* p:{simulation_,velocity_,collision_,rest_})if(p)PX_EXT_PINNED_MEMORY_FREE(*cuda_,p);
        simulation_=velocity_=collision_=rest_=nullptr;state_->returnSoftMaterial(material_);material_=nullptr;
    }
    void upload(){
        physx::PxDeformableVolumeExt::copyToDevice(*actor_,physx::PxDeformableVolumeDataFlag::eALL,simulation_,velocity_,collision_,rest_);
        {physx::PxScopedCudaLock lock(*cuda_);if(cuda_->getCudaContext()->streamSynchronize(nullptr)!=0)throw std::runtime_error("Soft-body GPU upload failed.");}
        if(!vertices_.empty())GeometryEdited();
    }
    void download(){
        physx::PxScopedCudaLock lock(*cuda_);auto* context=cuda_->getCudaContext();
        const auto n=actor_->getSimulationMesh()->getNbVertices()*sizeof(physx::PxVec4),c=actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4);
        readbacks_.calls+=4;readbacks_.bytes+=2*n+2*c;
        if(context->memcpyDtoH(simulation_,reinterpret_cast<CUdeviceptr>(actor_->getSimPositionInvMassBufferD()),n)||
           context->memcpyDtoH(velocity_,reinterpret_cast<CUdeviceptr>(actor_->getSimVelocityBufferD()),n)||
           context->memcpyDtoH(collision_,reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),c)||
           context->memcpyDtoH(rest_,reinterpret_cast<CUdeviceptr>(actor_->getRestPositionBufferD()),c))throw std::runtime_error("Soft-body GPU readback failed.");
    }
    void BuildSurface(){
        using namespace physx;const auto* mesh=actor_->getCollisionMesh();const auto* raw=mesh->getTetrahedrons();const auto* points=mesh->getVertices();
        const bool shortIndices=mesh->getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
        const auto read=[&](PxU32 i){return shortIndices?PxU32(static_cast<const PxU16*>(raw)[i]):static_cast<const PxU32*>(raw)[i];};
        struct Face{std::array<PxU32,3> oriented{};unsigned count=0;};std::map<std::array<PxU32,3>,Face> faces;
        for(PxU32 t=0;t<mesh->getNbTetrahedrons();++t){const PxU32 v[]={read(t*4),read(t*4+1),read(t*4+2),read(t*4+3)};
            for(int opposite=0;opposite<4;++opposite){std::array<PxU32,3> face{};int k=0;for(int j=0;j<4;++j)if(j!=opposite)face[k++]=v[j];
                if((points[face[1]]-points[face[0]]).cross(points[face[2]]-points[face[0]]).dot(points[v[opposite]]-points[face[0]])>0)std::swap(face[1],face[2]);
                auto key=face;std::sort(key.begin(),key.end());auto& entry=faces[key];entry.oriented=face;++entry.count;}}
        for(const auto& [key,face]:faces)if(face.count==1)indices_.insert(indices_.end(),face.oriented.begin(),face.oriented.end());
        if(indices_.empty())throw std::runtime_error("Soft body has no surface.");
        vertices_.resize(mesh->getNbVertices());for(std::size_t i=0;i<vertices_.size();++i)vertices_[i].texCoord={points[i].x+.5f,points[i].z+.5f};
    }
    void UpdateSurface(){
        center_=glm::vec3(0);for(std::size_t i=0;i<vertices_.size();++i){const auto p=collision_[i];vertices_[i].position={p.x,p.y,p.z};vertices_[i].normal=glm::vec3(0);center_+=vertices_[i].position;}
        center_/=static_cast<float>(vertices_.size());
        cpuLow_=glm::vec3(std::numeric_limits<float>::max());cpuHigh_=-cpuLow_;for(const auto& v:vertices_){cpuLow_=glm::min(cpuLow_,v.position);cpuHigh_=glm::max(cpuHigh_,v.position);}
        for(std::size_t i=0;i<indices_.size();i+=3){const auto a=indices_[i],b=indices_[i+1],c=indices_[i+2];auto normal=glm::cross(vertices_[b].position-vertices_[a].position,vertices_[c].position-vertices_[a].position);
            for(auto index:{a,b,c})vertices_[index].normal+=normal;}
        for(auto& v:vertices_)v.normal=glm::dot(v.normal,v.normal)>1e-16f?glm::normalize(v.normal):glm::vec3(0,1,0);
    }
};
}
