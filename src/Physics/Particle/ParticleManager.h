#pragma once
#include "Scene/SpecialObjectType.h"
#include "LiquidGpu.h"
#include "WallSweep.h"
#include "GasGrid.h"

namespace engine::particles {
// Value copy per batch. Only an explicit generator fill overlays authored values.
struct ParticlePreset {
    bool solid;
    float density;
    LiquidGpu::Parameters fluid{};
    LiquidGpu::SandSimulationParameters grains{};
    LiquidSurface::RenderParameters surface{};
    SandRenderer::Parameters sand{};
    float sandScale=LiquidGpu::DefaultSandRenderScale;
    int displayMode=0;

    explicit ParticlePreset(const MaterialType& type)
        :solid(type.solid),density(solid?LiquidGpu::SandDensity:LiquidGpu::WaterDensity){}
    void applyPhysics(LiquidGpu& gpu)const{
        gpu.SetDensity(density);
        if(solid)gpu.SetSandSimulationParameters(grains);
        else gpu.SetParameters(fluid);
    }
    void applyMaterial(LiquidGpu& gpu)const{
        if(solid){
            gpu.SetSandRenderScale(sandScale);
            gpu.SetSandRenderParameters(sand);
        }else gpu.SetRenderParameters(surface);
        gpu.SetDisplayMode(displayMode);
    }
};

struct Population final:ObjectRuntime {
    Source source{};
    std::uint64_t owner=0;
    Species species{};
    bool solid=false,originalSky=false,debugTank=false;
    std::shared_ptr<ParticleWorld> world;
    std::unique_ptr<LiquidGpu> gpu;
    std::unique_ptr<WallSweep> sweep,interval;
    std::string error;
    unsigned loadSteps=1,calm=0;
    std::uint64_t sampled=~std::uint64_t{0};
    WallSweep::StepSample pressure{};
    float generatedDepth=0; // Snapshot of the filled block, independent of pending editor changes.
};

// The world manages all populations. Generator batches end with their scene
// object, while launcher and code batches have independent lifetimes.
class ParticleManager {
    explicit ParticleManager(PhysicsWorld& physics):world(std::make_shared<ParticleWorld>(physics)){}
    static void release(Population& b){
        b.interval.reset();b.sweep.reset();b.gpu.reset();b.world.reset();
    }
public:
    std::shared_ptr<ParticleWorld> world;
    std::vector<std::shared_ptr<Population>> batches;
    std::unique_ptr<GasGrid> gasGrid;
    static ParticleManager& get(PhysicsWorld& physics){
        if(!physics.particleManager)physics.particleManager.reset(new ParticleManager(physics));
        return *physics.particleManager;
    }
    ~ParticleManager(){for(auto& p:batches)release(*p);}
    unsigned count()const{return world->TotalParticleCount();}
    unsigned remaining()const{return world->remaining();}
    void clear(Source source,std::uint64_t owner=0){
        std::erase_if(batches,[&](auto& b){
            if(b->source!=source||(owner&&b->owner!=owner))return false;
            release(*b);return true;
        });
        world->releaseIdleStorage();
    }
    std::shared_ptr<Population> acquire(Source source,std::uint64_t owner,Species species,float radius){
        auto* material=findMaterial(species);
        if(!material||!std::isfinite(radius)||radius<LiquidGpu::MinParticleRadius||radius>LiquidGpu::MaxParticleRadius)
            throw std::invalid_argument("Invalid particle species or radius");
        for(auto& b:batches)if(b->source==source&&b->owner==owner&&b->species==species&&
            (source==Source::Generator||b->gpu->ActiveParticleRadius()==radius))return b;
        auto b=std::make_shared<Population>();
        b->source=source;b->owner=owner;b->species=species;b->solid=material->solid;
        b->originalSky=material->originalSky;
        b->world=world;
        b->gpu=std::make_unique<LiquidGpu>(*world,false,b->solid);
        b->gpu->SetParticleRadius(radius);
        if(source!=Source::Generator){
            const ParticlePreset preset(*material);
            preset.applyPhysics(*b->gpu);
            preset.applyMaterial(*b->gpu);
        }
        batches.push_back(b);
        return b;
    }
    // Between physics steps only. Accept the prefix that fits the scene budget.
    unsigned append(Species species,float radius,std::span<const Seed> seeds,std::uint64_t owner=0){
        auto n=std::min<size_t>(seeds.size(),remaining());
        if(!n)return 0;
        for(auto& s:seeds.first(n))
            if(!std::isfinite(glm::dot(s.position,s.position))||!std::isfinite(glm::dot(s.velocity,s.velocity)))
                throw std::invalid_argument("Non-finite particle seed");
        auto b=acquire(Source::Code,owner,species,radius);
        return b->gpu->Emit({},glm::vec3(0,1,0),0,radius,unsigned(n),0,seeds.first(n));
    }
    unsigned append(Species species,float radius,const Seed& seed,std::uint64_t owner=0){
        return append(species,radius,std::span<const Seed>(&seed,1),owner);
    }
};
}
