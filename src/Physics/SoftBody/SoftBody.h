#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Physics/SoftBody/SoftGpuBuffer.h"
#include "Physics/RigidBody/RigidBody.h"

#include "Physics/SoftBody/SoftTransform.h"
#include <cudamanager/PxCudaContext.h>
#include <extensions/PxCudaHelpersExt.h>
#include <extensions/PxDeformableVolumeExt.h>
#include <PxDeformableAttachment.h>
#include <PxDeformableElementFilter.h>
#include <set>
#include <extensions/PxD6Joint.h>
#include <array>
#include <atomic>
#include <map>
#include <limits>
#include <glm/gtc/quaternion.hpp>

namespace engine {
// PhysX GPU volume simulation, with a shared engine mesh for all render passes.
class SoftBody final {
    friend class SceneArchiveCodec;
    unsigned archiveResolution_=4;
    float archiveScale_=1;
public:
    struct CenterAnchor {physx::PxU32 tetrahedron;physx::PxVec4 target;};
    struct Snapshot {
        std::vector<physx::PxVec4> simulation,velocity,collision,rest;
        glm::vec3 rotation{0},scale{1};float mass=1,stiffness=.2f,poisson=.35f,linearDamping=.05f,dynamicFriction=.2f,elasticityDamping=.05f;bool isStatic=false;std::vector<CenterAnchor> centerAnchors;
        std::vector<std::optional<physx::PxTransform>> hingeFrames;
        std::vector<std::vector<physx::PxVec4>> rigidCoords;
        std::vector<physx::PxTransform> rigidFrames;
        std::vector<std::pair<float,float>> hingeLimits;
        bool fitPose=false;
    };
    SoftBody(PhysicsWorld& world,ModelType type,glm::vec3 position,glm::vec3 velocity,float scale,float mass,unsigned resolution=4,std::shared_ptr<const ModelData> imported={})
        :state_(world.state_),type_(type),scale_(scale),mass_(mass),imported_(std::move(imported)) {
        archiveResolution_=resolution;archiveScale_=scale;
        using namespace physx;
        if(!world.UsesGpu())throw std::runtime_error("Soft bodies require GPU physics.");
        if(!finite(position)||!finite(velocity)||!std::isfinite(scale)||scale<.001f||scale>1000||!std::isfinite(mass)||mass<0)
            throw std::invalid_argument("Invalid soft-body position, velocity, scale or mass.");
        cuda_=state_->context->gpuContext();
        try {
            cookedMesh_.reset(imported_?ImportedSoftMesh::cook(world.GetPhysics(),*imported_,resolution):state_->softMeshes->CreateInstance(type,resolution,scale));auto* cooked=cookedMesh_.get();
            material_=state_->acquireSoftMaterial();material_->setYoungsModulus(20000.f);
            actor_.reset(physics_detail::Require(world.GetPhysics().createDeformableVolume(*cuda_)));
            auto* material=material_;
            physics_detail::Owner<PxShape> shape(physics_detail::Require(world.GetPhysics().createShape(
                PxTetrahedronMeshGeometry(cooked->getCollisionMesh()),&material,1,true,PxShapeFlag::eSIMULATION_SHAPE|PxShapeFlag::eVISUALIZATION)));
            if(!actor_->attachShape(*shape)||!actor_->attachSimulationMesh(*cooked->getSimulationMesh(),*cooked->getDeformableVolumeAuxData()))
                throw std::runtime_error("Cannot attach PhysX soft-body meshes.");
            actor_->setDeformableBodyFlag(PxDeformableBodyFlag::eENABLE_SPECULATIVE_CCD,true);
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
            gpu_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,indices_,bindings_,actor_->getCollisionMesh()->getNbVertices());
            mesh_->setGeometryRefresh([this]{RefreshCpuGeometry();},[this]{Sync();});
            world.GetScene().addActor(*actor_);birthRevision_=simulationRevision_=state_->revision;cpuRevision_=gpuRevision_=renderRevision_;
            UpdateBounds();
            const auto [low,high]=GetBounds();flowCenterOffset_=(low+high)*.5f-position;
            referenceCenter_=(center_-position)/scale_;poseRevision_=state_->revision;
            releaseEditMirrors();
        }catch(...){release();throw;}
    }
    ~SoftBody(){release();}
    SoftBody(const SoftBody&)=delete;SoftBody& operator=(const SoftBody&)=delete;
    const Mesh& GetMesh()const{return *mesh_;}
    bool IsImported()const noexcept{return bool(imported_);}
    const Mesh& GetPartMesh(std::size_t index){
        Sync();if(partMeshes_.empty()){
            std::uint32_t offset=0;
            for(const auto& part:imported_->parts){std::vector<std::uint32_t> indices;for(auto i:part.mesh->indices)indices.push_back(i+offset);auto view=std::make_unique<Mesh>();view->setGpuIndexView(*mesh_,indices);partMeshes_.push_back(std::move(view));offset+=static_cast<std::uint32_t>(part.mesh->vertices.size());}
        }
        const auto bounds=GetBounds();partMeshes_.at(index)->markGpuGeometry(bounds.first,bounds.second);return *partMeshes_[index];
    }
    struct AssemblyHinge {std::size_t child;physx::PxTransform parentFrame,childFrame;float lower,upper;};
    std::vector<physx::PxD6Joint*> AssemblyHinges()const;
    std::optional<std::pair<float,float>> AssemblyHingeLimits()const;
    void SetAssemblyHingeLimits(float lower,float upper);
    static void ConnectAssembly(std::span<SoftBody*> bodies,std::span<const std::pair<std::size_t,std::size_t>> authored={},std::span<const AssemblyHinge> hinges={},std::optional<std::size_t> rigidAnchor=std::nullopt);
    std::size_t AssemblyBondCount()const;
    bool HasFixedAssemblyBond(const SoftBody& other)const;
    void SetRigidReplacement(RigidBody* body,bool retainBindings=false);
    float AssemblyError(); // Explicit diagnostic readback, never used by rendering.
    bool SharesAssembly(const SoftBody& other)const{return assemblyToken_&&assemblyToken_==other.assemblyToken_;}
    bool IgnoresContactsWith(const SoftBody& other)const {
        const auto a=actor_->getShape()->getSimulationFilterData(),b=other.actor_->getShape()->getSimulationFilterData();
        return (a.word0||a.word1)&&a.word0==b.word0&&a.word1==b.word1&&(a.word2||b.word2);
    }
    void SetCollisionFamily(std::uint64_t family){auto f=actor_->getShape()->getSimulationFilterData();f.word0=static_cast<physx::PxU32>(family);f.word1=static_cast<physx::PxU32>(family>>32);f.word2=1;setRecoveryFilter(f);}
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
        const auto pivot=center_-glm::quat(glm::radians(rotation_))*(scale_*referenceCenter_);
        if(!actor_->getScene()||state_->revision==birthRevision_||boundsOverride_)return pivot;
        const auto p=actor_->getWorldBounds().getCenter();return pivot+glm::vec3(p.x,p.y,p.z)-(cpuLow_+cpuHigh_)*.5f;
    }
    std::pair<glm::vec3,glm::vec3> GetBounds()const{
        if(!actor_->getScene()||state_->revision==birthRevision_||boundsOverride_)return {cpuLow_,cpuHigh_};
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
    void RefreshRigidPose(){BeginEditorMove(4);GeometryEdited();EndEditorMove(4);}
    float GetScale()const{return referenceExtent_*std::max({scale_.x,scale_.y,scale_.z});}
    glm::vec3 GetScaleXYZ()const{return scale_;}
    float GetMass()const{return mass_;}
    float GetBaseStiffness()const{return baseStiffness_;}
    physx::PxDeformableVolumeMaterial& GetPhysicalMaterial()const{return *material_;}
    std::size_t GetSimulationTetrahedronCount()const{return actor_->getSimulationMesh()->getNbTetrahedrons();}
    void SetMaterial(float stiffness,float poisson){
        if(!std::isfinite(stiffness)||!std::isfinite(poisson))return;
        baseStiffness_=std::clamp(stiffness,.001f,10.f);material_->setYoungsModulus(baseStiffness_*100000.f);material_->setPoissons(std::clamp(poisson,0.f,.49f));actor_->setWakeCounter(.4f);
    }
    void SetLinearDamping(float value){
        if(!std::isfinite(value)||value<0)throw std::invalid_argument("Invalid soft-body linear damping.");
        actor_->setLinearDamping(value);actor_->setWakeCounter(.4f);
    }
    void SetDynamicFriction(float value){
        if(!std::isfinite(value)||value<0)throw std::invalid_argument("Invalid soft-body dynamic friction.");
        material_->setDynamicFriction(value);actor_->setWakeCounter(.4f);
    }
    void SetElasticityDamping(float value){
        if(!std::isfinite(value)||value<0)throw std::invalid_argument("Invalid soft-body elasticity damping.");
        material_->setElasticityDamping(value);actor_->setWakeCounter(.4f);
    }
    bool IsStatic()const noexcept{return static_;}
    void SetStatic(bool value){
        if(value==static_)return;
        ClearContactRecovery();
        StopDrag();EditMirrors edit(*this);download();
        if(value){
            physx::PxDeformableVolumeExt::setMass(*actor_,mass_,50,simulation_);selectCenterAnchors();for(physx::PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)velocity_[i]={0,0,0,simulation_[i].w};configureStatic(true);upload();
        }else {
            configureStatic(false);centerAnchors_.clear();physx::PxDeformableVolumeExt::setMass(*actor_,mass_,50,simulation_);
            for(physx::PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)velocity_[i]={0,0,0,simulation_[i].w};
            upload();
        }
        actor_->setWakeCounter(.4f);
    }
    physx::PxDeformableVolume& GetActor()const{return *actor_;}
    // Independent owners let viewport and property controls safely overlap.
    void BeginEditorMove(unsigned owner=1){
        if(editorOwners_&owner)return;
        ClearContactRecovery();
        if(!editorOwners_){
            StopDrag();EditMirrors edit(*this);download();UpdateSurface();boundsOverride_=true;
            clearCenterAttachment();editorScene_=actor_->getScene();if(editorScene_)editorScene_->removeActor(*actor_);
            adoptEditorRotation();
        }
        editorOwners_|=owner;
    }
    void EndEditorMove(unsigned owner=1){
        if(!(editorOwners_&owner))return;
        editorOwners_&=~owner;if(editorOwners_)return;
        auto* scene=editorScene_;editorScene_=nullptr;
        if(scene&&!actor_->getScene()){scene->addActor(*actor_);rebuildCenterAttachment();actor_->setWakeCounter(.4f);}
    }
    bool IsEditorMoving()const noexcept{return editorOwners_!=0;}
    void SetSceneEnabled(bool enabled){
        if(!enabled){ClearContactRecovery();clearCenterAttachment();editorOwners_=0;editorScene_=nullptr;StopDrag();if(actor_->getScene())actor_->getScene()->removeActor(*actor_);partMeshes_.clear();gpu_.reset();mesh_.reset();return;}
        if(!mesh_){
            RefreshCpuGeometry();mesh_=std::make_unique<Mesh>(vertices_,indices_);gpu_=std::make_unique<SoftGpuBuffer>(*cuda_,*mesh_,vertices_,indices_,bindings_,actor_->getCollisionMesh()->getNbVertices());
            mesh_->setGeometryRefresh([this]{RefreshCpuGeometry();},[this]{Sync();});gpuRevision_=renderRevision_;UpdateBounds();
        }
        if(!actor_->getScene()&&!editorOwners_)state_->scene->addActor(*actor_);rebuildCenterAttachment();
    }
    void SetSimulationSettings(unsigned iterations,bool selfCollision){
        iterations=std::clamp(iterations,4u,64u);
        actor_->setSolverIterationCounts(iterations);
        actor_->setDeformableBodyFlag(physx::PxDeformableBodyFlag::eDISABLE_SELF_COLLISION,!selfCollision);
        actor_->setWakeCounter(.4f);iterations_=iterations;selfCollision_=selfCollision;
    }
    // Simulation updates bounds/revisions only. GPU copies happen in batched
    // rendering or on demand for a selected/individually rendered body.
    void PrepareFrame(){
        const bool advanced=!editorOwners_&&simulationRevision_!=state_->revision;
        if(!advanced&&!edited_)return;
        if(advanced)boundsOverride_=false;
        simulationRevision_=state_->revision;edited_=false;++renderRevision_;++globalRenderRevision_;UpdateBounds();
    }
    void Sync(){SoftBody* body=this;SyncBatch(std::span<SoftBody*>(&body,1));}
    static void SyncBatch(std::span<SoftBody*> bodies){
        SoftGpuBuffer::SyncScope sync(!bodies.empty());
        std::vector<SoftGpuBuffer::Update> updates;std::vector<SoftBody*> changed;
        for(auto* body:bodies){body->PrepareFrame();if(!body->gpu_||body->gpuRevision_==body->renderRevision_)continue;
            updates.push_back({body->gpu_.get(),{{body->GetGpuRenderPositions(),0,body->actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4)}}});changed.push_back(body);}
        SoftGpuBuffer::UpdateBatch(updates);for(auto* body:changed)body->gpuRevision_=body->renderRevision_;
    }
    void RefreshCpuGeometry(){
        PrepareFrame();if(cpuRevision_==renderRevision_)return;
        const auto bytes=actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4);
        {physx::PxScopedCudaLock lock(*cuda_);if(cuda_->getCudaContext()->memcpyDtoH(collision_,reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),bytes))throw std::runtime_error("Soft-body selection geometry readback failed.");}
        ++readbacks_.calls;readbacks_.bytes+=bytes;UpdateSurface();if(mesh_)mesh_->updateCpuVertices(vertices_);cpuRevision_=renderRevision_;
    }
    // Only collision positions are needed to reject a deep AABB overlap.
    // Read both actors under a single fence and defer FEM state until a hit.
    static void contactPair(SoftBody& a,SoftBody& b,Snapshot& x,Snapshot& y,bool full){
        if(a.cuda_!=b.cuda_||&a==&b)throw std::invalid_argument("Invalid recovery pair");
        std::optional<EditMirrors> first,second;
        if(full){first.emplace(a);second.emplace(b);}
        physx::PxScopedCudaLock lock(*a.cuda_);
        auto* ctx=a.cuda_->getCudaContext();
        bool failed=false;
        auto copy=[&](auto* dst,auto* src,size_t count){
            const size_t bytes=count*sizeof(physx::PxVec4);
            failed|=ctx->memcpyDtoHAsync(dst,reinterpret_cast<CUdeviceptr>(src),bytes,nullptr)!=0;
            ++readbacks_.calls;readbacks_.bytes+=bytes;
        };
        for(auto* body:{&a,&b}){
            auto& actor=*body->actor_;
            const auto n=actor.getSimulationMesh()->getNbVertices(),c=actor.getCollisionMesh()->getNbVertices();
            if(!full)copy(body->collision_,actor.getPositionInvMassBufferD(),c);
            else{
                copy(body->simulation_,actor.getSimPositionInvMassBufferD(),n);
                copy(body->velocity_,actor.getSimVelocityBufferD(),n);
                copy(body->rest_,actor.getRestPositionBufferD(),c);
            }
        }
        if(ctx->streamSynchronize(nullptr)||failed)throw std::runtime_error("Contact recovery transfer failed");
        auto save=[&](SoftBody& body,Snapshot& state){
            const auto n=body.actor_->getSimulationMesh()->getNbVertices(),c=body.actor_->getCollisionMesh()->getNbVertices();
            if(!full)state.collision.assign(body.collision_,body.collision_+c);
            else{
                state.simulation.assign(body.simulation_,body.simulation_+n);
                state.velocity.assign(body.velocity_,body.velocity_+n);
                state.rest.assign(body.rest_,body.rest_+c);
                state.isStatic=body.static_;state.centerAnchors=body.centerAnchors_;
            }
        };
        save(a,x);save(b,y);
    }
    Snapshot capture(){
        EditMirrors edit(*this);download();const auto n=actor_->getSimulationMesh()->getNbVertices(),c=actor_->getCollisionMesh()->getNbVertices();
        Snapshot result{{simulation_,simulation_+n},{velocity_,velocity_+n},{collision_,collision_+c},{rest_,rest_+c},rotation_,scale_,mass_,baseStiffness_,material_->getPoissons(),actor_->getLinearDamping(),material_->getDynamicFriction(),material_->getElasticityDamping(),static_,centerAnchors_};
        result.fitPose=poseRevision_!=state_->revision;
        for(const auto& link:assemblyLinks_){const int side=link->body[0]==this?0:1;
            result.hingeLimits.emplace_back(link->hingeLower,link->hingeUpper);
            result.rigidCoords.push_back(link->rigidCoords[side]);result.rigidFrames.push_back(link->rigidHingeFrame[side]);
            result.hingeFrames.push_back(link->hingeActors[side]?std::optional(link->hingeActors[side]->getGlobalPose()):std::nullopt);}
        return result;
    }
    void restore(const Snapshot& value){
        ClearContactRecovery();
        EditMirrors edit(*this);StopDrag();download();
        clearCenterAttachment();auto* scene=actor_->getScene();if(scene)scene->removeActor(*actor_);
        for(std::size_t i=0;i<assemblyLinks_.size();++i){auto& link=assemblyLinks_[i];const int side=link->body[0]==this?0:1;
            link->restoredHingePose[side]=i<value.hingeFrames.size()?value.hingeFrames[i]:std::nullopt;
            if(i<value.hingeLimits.size()){link->hingeLower=value.hingeLimits[i].first;link->hingeUpper=value.hingeLimits[i].second;}
            if(i<value.rigidCoords.size()){link->rigidCoords[side]=value.rigidCoords[i];link->rigidHingeFrame[side]=value.rigidFrames[i];}}
        // Restore the solver's rest matrices as well as the four vertex buffers.
        const auto linear=scaleLinear(value.rotation,value.scale);
        const auto ratio=value.scale/scale_;
        soft_detail::transform(*actor_,pxMatrix(linear),physx::PxVec3(0),{ratio.x,ratio.y,ratio.z},simulation_,velocity_,collision_,rest_);
        std::copy(value.simulation.begin(),value.simulation.end(),simulation_);std::copy(value.velocity.begin(),value.velocity.end(),velocity_);
        std::copy(value.collision.begin(),value.collision.end(),collision_);std::copy(value.rest.begin(),value.rest.end(),rest_);
        poseRevision_=value.fitPose?std::numeric_limits<std::uint64_t>::max():state_->revision;rotation_=value.rotation;scale_=value.scale;mass_=value.mass;SetMaterial(value.stiffness,value.poisson);SetLinearDamping(value.linearDamping);SetDynamicFriction(value.dynamicFriction);SetElasticityDamping(value.elasticityDamping);centerAnchors_=value.centerAnchors;configureStatic(value.isStatic);upload();if(scene)scene->addActor(*actor_);rebuildCenterAttachment();actor_->setWakeCounter(.4f);flowCollider_.reset();
    }
    void SetTransform(glm::vec3 position,glm::vec3 rotation,glm::vec3 scale){
        if(!finite(position)||!finite(rotation)||!finite(scale)||glm::any(glm::lessThan(scale,glm::vec3(.001f)))||glm::any(glm::greaterThan(scale,glm::vec3(10000.f))))
            throw std::invalid_argument("Soft-body scale must be between 0.001 and 10000 on every axis.");
        ClearContactRecovery();
        const auto ratio=scale/scale_;
        const double scaledMass=double(mass_)*double(scale.x)/scale_.x*double(scale.y)/scale_.y*double(scale.z)/scale_.z;
        if(!std::isfinite(scaledMass)||scaledMass>std::numeric_limits<float>::max()||static_cast<float>(scaledMass)<=0)
            throw std::invalid_argument("Soft-body scale produces an invalid mass.");
        EditMirrors edit(*this);download();UpdateSurface();
        const auto linear=scaleLinear(rotation,scale);
        const auto pivot=center_-glm::quat(glm::radians(rotation_))*(scale_*referenceCenter_);
        const auto offset=position-linear*pivot;
        StopDrag();clearCenterAttachment();auto* scene=actor_->getScene();if(scene)scene->removeActor(*actor_);
        for(auto& link:assemblyLinks_)link->restoredHingePose[link->body[0]==this?0:1].reset();
        soft_detail::transform(*actor_,pxMatrix(linear),{offset.x,offset.y,offset.z},{ratio.x,ratio.y,ratio.z},simulation_,velocity_,collision_,rest_);
        // Preserve material stiffness and density; mass follows the rest-volume ratio.
        poseRevision_=state_->revision;rotation_=rotation;scale_=scale;mass_=static_cast<float>(scaledMass);material_->setYoungsModulus(baseStiffness_*100000.f);
        physx::PxDeformableVolumeExt::setMass(*actor_,mass_,50,simulation_);if(static_)selectCenterAnchors();upload();if(scene)scene->addActor(*actor_);rebuildCenterAttachment();actor_->setWakeCounter(.4f);flowCollider_.reset();
    }

    void SetVelocity(glm::vec3 value){
        if(!finite(value))throw std::invalid_argument("Invalid soft-body velocity.");
        EditMirrors edit(*this);download();for(physx::PxU32 i=0;i<actor_->getSimulationMesh()->getNbVertices();++i)velocity_[i]={value.x,value.y,value.z,0};
        actor_->setMaxLinearVelocity(std::max(20.f,glm::length(value)*1.25f));upload();actor_->setWakeCounter(.4f);
    }
    struct ContactRecoveryMask {physx::PxU32 tag;bool active=true;};
    bool HasContactRecovery()const noexcept{return contactRecoveryMask_&&contactRecoveryMask_->active;}
    void ClearContactRecovery(){
        if(!contactRecoveryMask_)return;
        contactRecoveryMask_->active=false;contactRecoveryMask_.reset();
        setRecoveryFilter(contactRecoveryOriginalFilter_);
    }
    void ClearInactiveContactRecovery(){if(contactRecoveryMask_&&!contactRecoveryMask_->active)ClearContactRecovery();}
    std::shared_ptr<ContactRecoveryMask> BeginContactRecovery(SoftBody& other){
        ClearInactiveContactRecovery();other.ClearInactiveContactRecovery();
        if(contactRecoveryMask_||other.contactRecoveryMask_)return {};
        static physx::PxU32 tag=0x80000000u;if(++tag==0)tag=0x80000001u;
        auto mask=std::make_shared<ContactRecoveryMask>();mask->tag=tag;
        for(auto* body:{this,&other}){body->contactRecoveryOriginalFilter_=body->actor_->getShape()->getSimulationFilterData();body->contactRecoveryMask_=mask;auto filter=body->contactRecoveryOriginalFilter_;filter.word3=tag;body->setRecoveryFilter(filter);}
        return mask;
    }
    void ApplyContactState(const Snapshot& value){
        if(editorOwners_||IsDragging())return;
        const auto count=actor_->getSimulationMesh()->getNbVertices(),collisionCount=actor_->getCollisionMesh()->getNbVertices();
        if(value.simulation.size()!=count||value.velocity.size()!=count||value.collision.size()!=collisionCount||value.rest.size()!=collisionCount)
            throw std::invalid_argument("Invalid soft-body contact state.");
        for(const auto& p:value.simulation)if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))throw std::invalid_argument("Non-finite soft-body contact position.");
        for(const auto& v:value.velocity)if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))throw std::invalid_argument("Non-finite soft-body contact velocity.");
        EditMirrors edit(*this);
        std::copy(value.simulation.begin(),value.simulation.end(),simulation_);std::copy(value.velocity.begin(),value.velocity.end(),velocity_);
        std::copy(value.collision.begin(),value.collision.end(),collision_);std::copy(value.rest.begin(),value.rest.end(),rest_);
        // copyToDevice re-embeds collision vertices from the corrected FEM nodes.
        // Material/rest matrices, center attachments, scale and mass stay intact.
        clearCenterAttachment();auto* scene=actor_->getScene();if(scene)scene->removeActor(*actor_);
        upload();if(scene)scene->addActor(*actor_);rebuildCenterAttachment();actor_->setWakeCounter(.4f);
    }
    void SetMass(float value){
        if(!std::isfinite(value)||value<=0)throw std::invalid_argument("Invalid soft-body mass.");
        EditMirrors edit(*this);download();physx::PxDeformableVolumeExt::setMass(*actor_,value,50,simulation_);mass_=value;upload();actor_->setWakeCounter(.4f);
    }
    void BeginDrag(glm::vec3 origin, glm::vec3 direction, float distance, std::span<const physx::PxVec4> capturedPositions={})
    {
        using namespace physx;
        ClearContactRecovery();
        StopDrag();
        const PxU32 count = actor_->getSimulationMesh()->getNbVertices();
        if (!dragPositions) dragPositions = PX_EXT_PINNED_MEMORY_ALLOC(PxVec4, *cuda_, count);
        if (!dragPositions) throw std::runtime_error("Cannot allocate soft picking buffer.");
        if(capturedPositions.size()==count)std::copy(capturedPositions.begin(),capturedPositions.end(),dragPositions);
        else {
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

    bool Raycast(glm::vec3 origin, glm::vec3 direction, float& distance,glm::vec3* hitNormal=nullptr) const
    {
        if(mesh_){
            glm::vec3 normal;
            if(!mesh_->raycast(glm::mat4(1),origin,direction,distance,normal))return false;
            if(hitNormal)*hitNormal=normal;
            return true;
        }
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
            if (d >= 0 && d < distance) { distance = d; found = true; if(hitNormal)*hitNormal=glm::normalize(glm::cross(e1,e2)); }
        }
        return found;
    }
    // Compatibility adapters for engine tools that already have a world-space target.
    void BeginDrag(glm::vec3 target) { BeginDrag(target, glm::vec3(0), 0); }
    void MoveDrag(glm::vec3 target) { MoveDrag(target, glm::vec3(0)); }

private:
    struct AssemblyLink {
        SoftBody* body[2]{};
        std::vector<physx::PxU32> indices[2];
        std::vector<physx::PxVec4> weights[2];
        physx::PxDeformableAttachment* attachment=nullptr;
        std::optional<physx::PxTransform> restoredHingePose[2];
        int hingeChild=-1;float hingeLower=0,hingeUpper=0;
        std::vector<physx::PxVec4> hingeCoords[2];
        physx::PxRigidDynamic* hingeActors[2]{};
        physx::PxDeformableAttachment* hingeAttachments[2]{};
        physx::PxD6Joint* hingeJoint=nullptr;
        physx::PxD6Joint* rigidJoint=nullptr;
        std::vector<physx::PxVec4> rigidCoords[2];
        physx::PxTransform rigidHingeFrame[2]{physx::PxTransform(physx::PxIdentity),physx::PxTransform(physx::PxIdentity)};
        physx::PxRigidActor* endpoint(int side) const;
        void rebuildHinge();
        ~AssemblyLink(){clear();}
        void clear();void rebuild();
    };
    RigidBody* rigidReplacement_=nullptr;
    std::vector<std::shared_ptr<AssemblyLink>> assemblyLinks_;
    std::shared_ptr<std::uint64_t> assemblyToken_;
    std::shared_ptr<physics_detail::WorldState> state_;
    ModelType type_;glm::vec3 scale_{1};float mass_,baseStiffness_=.2f;glm::vec3 center_{0},rotation_{0};
    physx::PxCudaContextManager* cuda_=nullptr;
    physx::PxDeformableVolumeMaterial* material_=nullptr;
    physics_detail::Owner<physx::PxDeformableVolumeMesh> cookedMesh_;
    physics_detail::Owner<physx::PxDeformableVolume> actor_;
    physics_detail::Owner<physx::PxMaterial> flowMaterial_;
    physics_detail::Owner<physx::PxRigidStatic> flowCollider_;
    glm::vec3 flowCenterOffset_{0},referenceCenter_{0};
    std::uint64_t poseRevision_=0;
    physx::PxVec4* dragPositions = nullptr;
    physx::PxRigidDynamic* dragAnchor = nullptr;
    physx::PxD6Joint* dragJoint = nullptr;
    physx::PxDeformableAttachment* dragAttachment = nullptr;
    glm::vec3 dragTarget{0}, dragDesired{0};
    float dragDistance = 0, dragMass = 0;
    physx::PxVec4 *simulation_=nullptr,*velocity_=nullptr,*collision_=nullptr,*rest_=nullptr;
    std::vector<Vertex> vertices_;std::vector<std::uint32_t> indices_;std::unique_ptr<Mesh> mesh_;
    std::unique_ptr<SoftGpuBuffer> gpu_;
    std::shared_ptr<const ModelData> imported_;float referenceExtent_=1;
    std::vector<SoftVertexBinding> bindings_;std::vector<std::unique_ptr<Mesh>> partMeshes_;
    std::uint64_t simulationRevision_=0,birthRevision_=0,renderRevision_=1,gpuRevision_=0,cpuRevision_=0;
    bool static_=false;std::vector<CenterAnchor> centerAnchors_;physx::PxDeformableAttachment* centerAttachment_=nullptr;physics_detail::Owner<physx::PxRigidStatic> centerAnchor_;
    unsigned editorOwners_=0;physx::PxScene* editorScene_=nullptr;
    unsigned iterations_=0;bool selfCollision_=false,edited_=false,boundsOverride_=false;
    glm::vec3 cpuLow_{0},cpuHigh_{0};inline static ReadbackStats readbacks_{0,0};
    inline static std::uint64_t globalRenderRevision_=0;
    void UpdateBounds(){if(mesh_){const auto [low,high]=GetBounds();mesh_->markGpuGeometry(low,high);}}
    void GeometryEdited(){
        UpdateSurface();if(mesh_)mesh_->updateCpuVertices(vertices_);simulationRevision_=state_->revision;edited_=true;boundsOverride_=true;PrepareFrame();cpuRevision_=renderRevision_;
    }
    void adoptEditorRotation(){
        if(poseRevision_==state_->revision)return;
        // A soft body has no actor rotation: simulation can rotate all its vertices
        // while the last edited Euler angles stay unchanged. Fit the current rigid
        // frame only when editing begins; ordinary frames need no CPU readback.
        const auto* mesh=actor_->getSimulationMesh();const auto count=mesh->getNbVertices();
        glm::dvec3 restCenter(0),center(0);
        for(physx::PxU32 i=0;i<count;++i){const auto r=mesh->getVertices()[i];const auto p=simulation_[i];restCenter+=glm::dvec3(r.x,r.y,r.z);center+=glm::dvec3(p.x,p.y,p.z);}
        restCenter/=double(count);center/=double(count);
        glm::dmat3 covariance(0),reference(0);
        for(physx::PxU32 i=0;i<count;++i){
            const auto r=mesh->getVertices()[i];const auto p=simulation_[i];
            const auto x=glm::dvec3(r.x,r.y,r.z)-restCenter,y=glm::dvec3(p.x,p.y,p.z)-center;
            covariance+=glm::outerProduct(y,x);reference+=glm::outerProduct(x,x);
        }
        if(glm::determinant(reference)<=0)return;
        auto rotation=covariance*glm::inverse(reference);const double determinant=glm::determinant(rotation);
        if(!std::isfinite(determinant)||determinant<=1e-12)return;
        rotation/=std::cbrt(determinant);
        for(int iteration=0;iteration<40;++iteration){
            const auto next=(rotation+glm::transpose(glm::inverse(rotation)))*.5;
            double error=0;for(int c=0;c<3;++c)error=std::max(error,glm::length(next[c]-rotation[c]));
            rotation=next;if(error<1e-10)break;
        }
        for(int c=0;c<3;++c)for(int r=0;r<3;++r)if(!std::isfinite(rotation[c][r]))return;
        const auto orientation=glm::normalize(glm::quat_cast(glm::mat3(rotation)));
        const auto correction=glm::mat3_cast(orientation)*glm::transpose(glm::mat3_cast(glm::quat(glm::radians(rotation_))));
        soft_detail::rotateRestFrame(*actor_,pxMatrix(correction));
        rotation_=glm::degrees(glm::eulerAngles(orientation));poseRevision_=state_->revision;
    }
    glm::mat3 scaleLinear(glm::vec3 rotation,glm::vec3 scale)const {
        const auto ratio=scale/scale_;
        const auto diagonal=glm::mat3(glm::scale(glm::mat4(1),ratio));
        return glm::mat3_cast(glm::quat(glm::radians(rotation)))*diagonal*glm::transpose(glm::mat3_cast(glm::quat(glm::radians(rotation_))));
    }
    static physx::PxMat33 pxMatrix(const glm::mat3& m){return {{m[0].x,m[0].y,m[0].z},{m[1].x,m[1].y,m[1].z},{m[2].x,m[2].y,m[2].z}};}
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
    void selectCenterAnchors(){
        const auto* mesh=actor_->getSimulationMesh();const auto count=mesh->getNbVertices();
        // Use material coordinates so rotation and temporary deformation do not
        // move the sampling grid. Scale determines the physical sample spacing.
        const auto point=[&](physx::PxU32 i){const auto p=mesh->getVertices()[i];return glm::vec3(p.x,p.y,p.z)*scale_;};
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());
        for(physx::PxU32 i=0;i<count;++i){low=glm::min(low,point(i));high=glm::max(high,point(i));}
        const auto* raw=mesh->getTetrahedrons();
        const bool shortIndices=mesh->getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES);
        const auto index=[&](physx::PxU32 i){return shortIndices?physx::PxU32(static_cast<const physx::PxU16*>(raw)[i]):static_cast<const physx::PxU32*>(raw)[i];};
        struct Tet {std::array<physx::PxU32,4> ids;glm::vec3 center;float volume;physx::PxU32 index;};
        std::vector<Tet> tets;float meshSpan=0;
        for(physx::PxU32 t=0;t<mesh->getNbTetrahedrons();++t){
            const std::array<physx::PxU32,4> ids{index(t*4),index(t*4+1),index(t*4+2),index(t*4+3)};
            const auto a=point(ids[0]),b=point(ids[1]),c=point(ids[2]),d=point(ids[3]);
            const float volume=std::abs(glm::determinant(glm::mat3(b-a,c-a,d-a)))/6.f;if(volume<=1e-15f)continue;
            const auto span=glm::max(glm::max(a,b),glm::max(c,d))-glm::min(glm::min(a,b),glm::min(c,d));
            meshSpan=std::max(meshSpan,std::max({span.x,span.y,span.z}));tets.push_back({ids,(a+b+c+d)*.25f,volume,t});
        }
        if(tets.empty())throw std::runtime_error("Cannot find soft-body support volumes.");
        const auto extent=high-low;
        const float spacing=std::max(std::min({extent.x,extent.y,extent.z})*.5f,meshSpan*1.05f);
        const auto divisions=glm::clamp(glm::ivec3(glm::ceil(extent/spacing)),glm::ivec3(1),glm::ivec3(8));
        struct Region {std::vector<std::size_t> tets;glm::vec3 sum{0};float volume=0;};
        std::map<std::array<int,3>,Region> regions;
        for(std::size_t i=0;i<tets.size();++i){
            const auto& tet=tets[i];const auto cell=glm::clamp(glm::ivec3((tet.center-low)/extent*glm::vec3(divisions)),glm::ivec3(0),divisions-glm::ivec3(1));
            auto& region=regions[{cell.x,cell.y,cell.z}];region.tets.push_back(i);region.sum+=tet.center*tet.volume;region.volume+=tet.volume;
        }
        centerAnchors_.clear();
        for(auto& [cell,region]:regions){
            const auto localCenter=region.sum/region.volume;std::size_t selected=region.tets.front();float best=std::numeric_limits<float>::max();
            for(auto i:region.tets){const auto delta=tets[i].center-localCenter;const float distance=glm::dot(delta,delta);if(distance<best){best=distance;selected=i;}}
            physx::PxVec4 target(0.f);for(auto id:tets[selected].ids)target+=simulation_[id]*.25f;target.w=0;
            centerAnchors_.push_back({tets[selected].index,target});
        }
    }
    void clearCenterAttachment(){for(auto& link:assemblyLinks_)link->clear();if(centerAttachment_){centerAttachment_->release();centerAttachment_=nullptr;}centerAnchor_.reset();}
    void rebuildCenterAttachment(){
        clearCenterAttachment();for(auto& link:assemblyLinks_)link->rebuild();if(!static_||centerAnchors_.empty()||!actor_->getScene()||editorOwners_)return;
        using namespace physx;std::vector<PxU32> indices;std::vector<PxVec4> centers,targets;
        for(const auto& anchor:centerAnchors_){indices.push_back(anchor.tetrahedron);centers.emplace_back(.25f);targets.push_back(anchor.target);}
        PxDeformableAttachmentData desc;desc.actor[0]=actor_.get();desc.type[0]=PxDeformableAttachmentTargetType::eTETRAHEDRON;
        desc.indices[0].data=indices.data();desc.indices[0].count=static_cast<PxU32>(indices.size());
        desc.coords[0].data=centers.data();desc.coords[0].count=static_cast<PxU32>(centers.size());
        centerAnchor_.reset(physics_detail::Require(state_->context->physics->createRigidStatic(PxTransform(PxIdentity))));
        actor_->getScene()->addActor(*centerAnchor_);desc.actor[1]=centerAnchor_.get();desc.type[1]=PxDeformableAttachmentTargetType::eRIGID;
        desc.coords[1].data=targets.data();desc.coords[1].count=static_cast<PxU32>(targets.size());
        centerAttachment_=state_->context->physics->createDeformableAttachment(desc);
        if(!centerAttachment_)throw std::runtime_error("Cannot constrain soft-body centers.");
    }
    void configureStatic(bool value){
        clearCenterAttachment();actor_->setKinematicTargetBufferD(nullptr);
        actor_->setActorFlag(physx::PxActorFlag::eDISABLE_GRAVITY,value);
        actor_->setDeformableBodyFlag(physx::PxDeformableBodyFlag::eKINEMATIC,false);
        actor_->setDeformableVolumeFlag(physx::PxDeformableVolumeFlag::ePARTIALLY_KINEMATIC,false);static_=value;
    }
    std::shared_ptr<ContactRecoveryMask> contactRecoveryMask_;
    physx::PxFilterData contactRecoveryOriginalFilter_;
    void setRecoveryFilter(physx::PxFilterData filter){
        clearCenterAttachment();auto* scene=actor_->getScene();if(scene)scene->removeActor(*actor_);
        actor_->getShape()->setSimulationFilterData(filter);
        if(scene)scene->addActor(*actor_);rebuildCenterAttachment();
    }
    void release()noexcept{
        if(rigidReplacement_)rigidReplacement_->actorChange={};rigidReplacement_=nullptr;
        if(contactRecoveryMask_)contactRecoveryMask_->active=false;contactRecoveryMask_.reset();
        clearCenterAttachment();for(auto& link:assemblyLinks_)for(auto& endpoint:link->body)if(endpoint==this)endpoint=nullptr;assemblyLinks_.clear();StopDrag();flowCollider_.reset();flowMaterial_.reset();partMeshes_.clear();gpu_.reset();mesh_.reset();actor_.reset();cookedMesh_.reset();
        if(dragPositions)PX_EXT_PINNED_MEMORY_FREE(*cuda_,dragPositions);dragPositions=nullptr;
        for(auto* p:{simulation_,velocity_,collision_,rest_})if(p)PX_EXT_PINNED_MEMORY_FREE(*cuda_,p);
        simulation_=velocity_=collision_=rest_=nullptr;state_->returnSoftMaterial(material_);material_=nullptr;
    }
    void upload(){
        physx::PxDeformableVolumeExt::copyToDevice(*actor_,physx::PxDeformableVolumeDataFlag::eALL,simulation_,velocity_,collision_,rest_);
        {physx::PxScopedCudaLock lock(*cuda_);if(cuda_->getCudaContext()->streamSynchronize(nullptr)!=0)throw std::runtime_error("Soft-body GPU upload failed.");}
        if(!vertices_.empty())GeometryEdited();rebuildCenterAttachment();
    }
    void download(){
        physx::PxScopedCudaLock lock(*cuda_);auto* context=cuda_->getCudaContext();
        const auto n=actor_->getSimulationMesh()->getNbVertices()*sizeof(physx::PxVec4),c=actor_->getCollisionMesh()->getNbVertices()*sizeof(physx::PxVec4);
        readbacks_.calls+=4;readbacks_.bytes+=2*n+2*c;
        // Pinned mirrors let all four copies queue before a single completion wait.
        const auto error=context->memcpyDtoHAsync(simulation_,reinterpret_cast<CUdeviceptr>(actor_->getSimPositionInvMassBufferD()),n,nullptr)||
           context->memcpyDtoHAsync(velocity_,reinterpret_cast<CUdeviceptr>(actor_->getSimVelocityBufferD()),n,nullptr)||
           context->memcpyDtoHAsync(collision_,reinterpret_cast<CUdeviceptr>(actor_->getPositionInvMassBufferD()),c,nullptr)||
           context->memcpyDtoHAsync(rest_,reinterpret_cast<CUdeviceptr>(actor_->getRestPositionBufferD()),c,nullptr);
        const auto completion=context->streamSynchronize(nullptr); // Also drain partial submission on failure.
        if(error||completion)throw std::runtime_error("Soft-body GPU readback failed.");
    }
    void BuildSurface(){
        if(imported_){glm::vec3 low(FLT_MAX),high(-FLT_MAX);for(const auto& v:imported_->vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);}const auto size=high-low;referenceExtent_=std::max({size.x,size.y,size.z});vertices_=imported_->vertices;indices_=imported_->indices;bindings_=ImportedSoftMesh::bind(*imported_,*actor_->getCollisionMesh());return;}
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
        glm::dvec3 surfaceCenter(0);for(std::size_t i=0;i<vertices_.size();++i){auto p=collision_[i<actor_->getCollisionMesh()->getNbVertices()?i:0];
            if(!bindings_.empty()){const auto& b=bindings_[i];p=collision_[b.indices.x]*b.weights.x+collision_[b.indices.y]*b.weights.y+collision_[b.indices.z]*b.weights.z+collision_[b.indices.w]*b.weights.w;}
            vertices_[i].position={p.x,p.y,p.z};vertices_[i].normal=glm::vec3(0);surfaceCenter+=glm::dvec3(vertices_[i].position);}
        center_=glm::vec3(surfaceCenter/double(vertices_.size()));
        cpuLow_=glm::vec3(std::numeric_limits<float>::max());cpuHigh_=-cpuLow_;for(const auto& v:vertices_){cpuLow_=glm::min(cpuLow_,v.position);cpuHigh_=glm::max(cpuHigh_,v.position);}
        if(!bindings_.empty()){
            for(std::size_t i=0;i<vertices_.size();++i){const auto& b=bindings_[i];
                const auto point=[&](unsigned index){const auto p=collision_[index];return glm::vec3(p.x,p.y,p.z);};
                const auto o=point(b.indices.w);const glm::mat3 basis(point(b.indices.x)-o,point(b.indices.y)-o,point(b.indices.z)-o);
                const float sign=glm::determinant(basis)<0?-1.f:1.f;
                const auto n=sign*(glm::mat3(glm::cross(basis[1],basis[2]),glm::cross(basis[2],basis[0]),glm::cross(basis[0],basis[1]))*glm::vec3(b.normal));
                vertices_[i].normal=glm::dot(n,n)>1e-30f?glm::normalize(n):glm::vec3(0,1,0);
                const auto t=basis*glm::vec3(b.tangent);vertices_[i].tangent=glm::vec4(glm::dot(t,t)>1e-30f?glm::normalize(t):glm::vec3(0),b.tangent.w*sign);
            }return;
        }
        for(std::size_t i=0;i<indices_.size();i+=3){const auto a=indices_[i],b=indices_[i+1],c=indices_[i+2];auto normal=glm::cross(vertices_[b].position-vertices_[a].position,vertices_[c].position-vertices_[a].position);
            for(auto index:{a,b,c})vertices_[index].normal+=normal;}
        for(auto& v:vertices_)v.normal=glm::dot(v.normal,v.normal)>1e-16f?glm::normalize(v.normal):glm::vec3(0,1,0);
    }
};
#include "Physics/SoftBody/SoftAssembly.inl"
}
