#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "SharedParticleSimulation.h"
#include "OpenGL.h"
#include <map>
#include <set>

namespace engine::particles {
class ParticleWorld {
    engine::PhysicsWorld& world_;
    std::weak_ptr<SharedParticleSimulation> shared_;
    SharedParticleSimulation::Configurations configs_=SharedParticleSimulation::Defaults();
    std::map<const void*, unsigned> counts_;
    std::set<const void*> active_[2];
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
    std::shared_ptr<SharedParticleSimulation> AcquireParticleSimulation(){
        auto s=shared_.lock();
        if(!s)shared_=s=std::make_shared<SharedParticleSimulation>(GetPhysics(),GetScene(),*GetCuda(),configs_);
        return s;
    }
    void Deactivate(const void* owner,bool sand){
        if(active_[sand].erase(owner)&&active_[sand].empty())
            if(auto s=shared_.lock())s->Deactivate(sand);
    }
    void ConfigureParticleSimulation(const void* owner,bool sand,float spacing,float adhesion,float scale,float radius,bool active){
        configs_[sand]={spacing,adhesion,scale,radius};
        if(!active){Deactivate(owner,sand);return;}
        active_[sand].insert(owner);
        if(auto s=shared_.lock())s->Configure(sand,spacing,adhesion,scale,radius,true);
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
