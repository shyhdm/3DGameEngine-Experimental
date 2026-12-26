#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "SharedParticleSimulation.h"
#include "OpenGL.h"
#include <map>

#include "PhaseCoupling.h"

namespace engine::particles {
class ParticleWorld {
    engine::PhysicsWorld& world_;
    std::map<std::pair<bool,float>,std::weak_ptr<SharedParticleSimulation>> grids_;
    std::map<const void*, unsigned> counts_;
    std::unique_ptr<PhaseCoupling> coupling_;
    physx::PxMaterial* material_=nullptr;

    // One extra native scene, sharing the CUDA context, only for loaded
    // grain beds with fluid and static boundaries. Dynamic rigid reactions stay in one scene.
    std::unique_ptr<PhysicsWorld> grains_;

    struct Boundary {
        const physx::PxShape* source;
        physx::PxRigidStatic* copy;
        physx::PxShape* shape;
    };
    std::vector<Boundary> boundaries_;
    unsigned grainSpan_=1;
    bool split_=false;
    unsigned projectionBudget_=4;
    void clearBoundaries(size_t n=0){
        while(boundaries_.size()>n){
            boundaries_.back().copy->release();
            boundaries_.pop_back();
        }
    }
    static bool matches(const Boundary& b,const physx::PxShape& s){
        using namespace physx;
        const auto& copy=*b.shape;
        if(b.source!=&s||copy.getGeometry().getType()!=s.getGeometry().getType()
            ||copy.getRestOffset()!=s.getRestOffset()||copy.getContactOffset()!=s.getContactOffset()
            ||copy.getNbMaterials()!=s.getNbMaterials())return false;
        const auto x=s.getSimulationFilterData(),y=copy.getSimulationFilterData();
        if(x.word0!=y.word0||x.word1!=y.word1||x.word2!=y.word2||x.word3!=y.word3)return false;
        PxMaterial *left=nullptr,*right=nullptr;
        for(PxU32 i=0;i<s.getNbMaterials();++i){
            s.getMaterials(&left,1,i);copy.getMaterials(&right,1,i);
            if(left!=right)return false;
        }
        const PxGeometryHolder u(s.getGeometry()),v(copy.getGeometry());
        switch(u.getType()){
            case PxGeometryType::eBOX:return u.box().halfExtents==v.box().halfExtents;
            case PxGeometryType::eSPHERE:return u.sphere().radius==v.sphere().radius;
            case PxGeometryType::eCAPSULE:return u.capsule().radius==v.capsule().radius&&u.capsule().halfHeight==v.capsule().halfHeight;
            case PxGeometryType::ePLANE:return true;
            default:return false; // Recreate uncommon geometry instead of keeping stale mesh scales.
        }
    }
    void mirror(){
        using namespace physx;
        if(!grains_)grains_=std::make_unique<PhysicsWorld>(true,0,
            GetScene().getSolverType()==PxSolverType::ePGS?PhysicsSolver::PGS:PhysicsSolver::TGS);
        auto& dst=grains_->GetScene();
        if(dst.getGravity()!=GetScene().getGravity())dst.setGravity(GetScene().getGravity());
        size_t i=0;
        world_.ForEachRigidShape([&](const PxRigidActor& a,const PxShape& s){
            if(a.getActorFlags().isSet(PxActorFlag::eDISABLE_SIMULATION))return;
            const auto pose=a.getGlobalPose()*s.getLocalPose();
            if(i<boundaries_.size()&&!matches(boundaries_[i],s))clearBoundaries(i);
            if(i==boundaries_.size()){
                std::vector<PxMaterial*> materials(s.getNbMaterials());
                s.getMaterials(materials.data(),PxU32(materials.size()));
                auto* shape=GetPhysics().createShape(s.getGeometry(),materials.data(),PxU16(materials.size()),true);
                if(!shape)throw std::runtime_error("Cannot create granular boundary");
                shape->setSimulationFilterData(s.getSimulationFilterData());
                shape->setContactOffset(std::max(shape->getContactOffset(),s.getContactOffset()));
                shape->setRestOffset(s.getRestOffset());
                shape->setContactOffset(s.getContactOffset());
                auto* clone=GetPhysics().createRigidStatic(pose);
                if(!clone||!clone->attachShape(*shape)){
                    shape->release();if(clone)clone->release();
                    throw std::runtime_error("Cannot attach granular boundary");
                }
                boundaries_.push_back({&s,clone,shape});
                shape->release();
                dst.addActor(*clone);
                if(clone->getScene()!=&dst){clearBoundaries(i);throw std::runtime_error("Missing granular collider");}
            }
            auto* copy=boundaries_[i++].copy;
            if(copy->getGlobalPose()!=pose)copy->setGlobalPose(pose);
        });
        clearBoundaries(i);
    }
public:
    static constexpr float DefaultFluidAdhesion = .07f;
    explicit ParticleWorld(engine::PhysicsWorld& world):world_(world){
        if(!world.UsesGpu()||!GetCuda())throw std::runtime_error("水沙模拟需要启用 GPU 物理");
        GL::Load();
    }
    ~ParticleWorld(){clearBoundaries();if(material_)material_->release();}
    unsigned limit()const{return std::clamp(world_.particleLimit,1u,IndexCapacity);}
    unsigned remaining(unsigned replaced=0)const{
        unsigned used=TotalParticleCount()-replaced;
        return used<limit()?limit()-used:0;
    }
    physx::PxPhysics& GetPhysics(){return world_.GetPhysics();}
    physx::PxScene& GetScene(){return world_.GetScene();}
    physx::PxCudaContextManager* GetCuda(){return GetScene().getCudaContextManager();}
    physx::PxMaterial& GetMaterial(){
        if(!material_)material_=GetPhysics().createMaterial(.6f,.5f,.15f);
        if(!material_)throw std::runtime_error("Particle container material unavailable");
        return *material_;
    }
    void ClearAccumulator(){world_.ClearAccumulator();}
    auto GetSimulationRevision()const{return world_.SimulationRevision();}
    std::shared_ptr<SharedParticleSimulation> AcquireParticleSimulation(bool solid,float radius){
        if(!std::isfinite(radius)||radius<=0)throw std::runtime_error("Invalid emitter radius");
        std::erase_if(grids_,[](const auto& item){return item.second.expired();});
        auto& weak=grids_[{solid,radius}];
        auto s=weak.lock();
        if(!s)weak=s=std::make_shared<SharedParticleSimulation>(GetPhysics(),solid&&split_?grains_->GetScene():GetScene(),*GetCuda(),solid,
            SharedParticleSimulation::Configuration{2*radius,solid?0.f:DefaultFluidAdhesion});
        return s;
    }

    // PxgContext only clears mCachedPositionIterations on a rigid
    // topology change. Lowering the PBD actor count alone leaves the GPU
    // paying for the impact iterations indefinitely. Invalidate between
    // fetch and simulate. This shape-free actor never enters a solver step.
    void finishBoost(unsigned budget){
        const unsigned previous=projectionBudget_;
        projectionBudget_=budget;
        if(previous<=budget)return;
        auto* marker=GetPhysics().createRigidDynamic(physx::PxTransform(physx::PxIdentity));
        if(!marker)throw std::runtime_error("Cannot refresh GPU iteration budget");
        GetScene().addActor(*marker);
        marker->release();
    }
    bool staticOnly(){return !GetScene().getNbActors(physx::PxActorTypeFlag::eRIGID_DYNAMIC)
        && !GetScene().getNbArticulations();}
    // Only subcycle a loaded sand bed alongside water. A change in the
    // native fluid timestep would release accumulated PBD compression.
    void granularSteps(unsigned n){
        if(n==1&&!split_)return;
        if(n>1)mirror();
        auto& dst=n>1?grains_->GetScene():GetScene();
        for(auto& [key,weak]:grids_)if(key.first)if(auto g=weak.lock()){
            auto* ps=g->System();
            if(ps->getScene()==&dst)continue;
            if(auto* old=ps->getScene())old->removeActor(*ps);
            dst.addActor(*ps);
            if(ps->getScene()!=&dst)throw std::runtime_error("Particle scene migration failed");
            g->NotifyParticleCountChanged();
        }
        if(n==1){clearBoundaries();grains_.reset();}
        split_=n>1;
        grainSpan_=n;
    }
    bool split()const{return split_;}
    unsigned grainSpan()const{return grainSpan_;}
    void solveGrains(float dt){
        auto& scene=grains_->GetScene();
        physx::PxU32 error=0;
        if(!scene.simulate(dt)||!scene.fetchResults(true,&error)||error)
            throw std::runtime_error("PhysX granular substep failed");
        scene.fetchResultsParticleSystem();
    }
    void couple(const std::vector<PhaseCoupling::Batch>& batches,float dt){
        if(!coupling_)coupling_=std::make_unique<PhaseCoupling>(*GetCuda());
        coupling_->solve(batches,dt,GetScene().getGravity());
    }
    void releaseIdleStorage(){
        if(counts_.empty()){
            coupling_.reset();
            if(split_)granularSteps(1);
        }
    }
    unsigned TotalParticleCount()const{
        unsigned total=0;
        for(auto& [owner,n]:counts_)total+=n;
        return total;
    }
    void SetParticleCount(const void* owner,unsigned n){
        if(n)counts_[owner]=n;else counts_.erase(owner);
    }
};
}
