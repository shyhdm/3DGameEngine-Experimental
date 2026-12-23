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
public:
    explicit ParticleWorld(engine::PhysicsWorld& world):world_(world){
        if(!world.UsesGpu()||!GetCuda())throw std::runtime_error("水沙模拟需要启用 GPU 物理");
        GL::Load();
    }
    ~ParticleWorld(){if(material_)material_->release();}
    static constexpr unsigned ParticleLimit=1000000;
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
        if(!s)weak=s=std::make_shared<SharedParticleSimulation>(GetPhysics(),GetScene(),*GetCuda(),solid,
            SharedParticleSimulation::Configuration{2*radius,solid?0.f:.07f});
        return s;
    }
    void couple(const std::vector<PhaseCoupling::Batch>& batches,float dt){
        if(!coupling_)coupling_=std::make_unique<PhaseCoupling>(*GetCuda());
        coupling_->solve(batches,dt,GetScene().getGravity());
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
