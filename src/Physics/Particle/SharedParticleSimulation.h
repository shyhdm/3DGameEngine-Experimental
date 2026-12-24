#pragma once
#include <PxPhysicsAPI.h>
#include "Physics/PhysicsWorld/PhysicsDefaults.h"
#include <algorithm>
#include <array>
#include <vector>
#include <limits>
#include <stdexcept>
namespace engine::particles {


// One PBD actor per (phase, physical radius). Each generator owns a separate buffer.
// Owners must detach their buffers before releasing their shared reference.
class SharedParticleSimulation {
public:
    static constexpr float DefaultWaterRadius = .1f;
    static constexpr float DefaultSandRadius = 1.f / 6.f;
    struct Configuration {
        float spacing, adhesion = 0, adhesionScale = 1, adhesionRadius = 2;
    };
    SharedParticleSimulation(physx::PxPhysics& physics, physx::PxScene& scene, physx::PxCudaContextManager& cuda,
        bool solid, Configuration config) : physics_(physics), solid_(solid), config_(config) {
        system_ = physics.createPBDParticleSystem(cuda, 96);
        if (!system_) throw std::runtime_error("Cannot create shared GPU particle system");
        system_->setParticleFlag(physx::PxParticleFlag::eENABLE_SPECULATIVE_CCD,true);
        ApplyOffsets();
        scene.addActor(*system_);
    }
    ~SharedParticleSimulation() {
        if (system_) system_->release();
        if (material_) material_->release();
    }
    SharedParticleSimulation(const SharedParticleSimulation&) = delete;
    SharedParticleSimulation& operator=(const SharedParticleSimulation&) = delete;
    physx::PxPBDParticleSystem* System() const { return system_; }
    void AttachBuffer(physx::PxParticleBuffer* buffer) {
        buffers_.push_back(buffer);
        system_->addParticleBuffer(buffer);
        NotifyParticleCountChanged();
    }
    void DetachBuffer(physx::PxParticleBuffer* buffer) {
        system_->removeParticleBuffer(buffer);
        buffers_.erase(std::remove(buffers_.begin(), buffers_.end(), buffer), buffers_.end());
        // PhysX can move the last buffer into the removed slot. Its flat
        // phase indices must follow the new offsets even if its count is unchanged.
        NotifyParticleCountChanged();
    }
    // A count change shifts later buffers' offsets in PhysX's shared flat arrays.
    // Republish their unchanged user data; do not reorder, recreate, or reset particles.
    void NotifyParticleCountChanged() {
        for (auto* buffer : buffers_) {
            buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_POSITION);
            buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_VELOCITY);
            buffer->raiseFlags(physx::PxParticleBufferFlag::eUPDATE_PHASE);
        }
    }

    physx::PxPBDMaterial* Material() {
        if (!material_) {
            material_ = physics_.createPBDMaterial(solid_ ? .6f : .05f, .05f, 0, solid_ ? 0.f : 1.f, solid_ ? 0.f : .5f, 0, 0, 0, 0);
            if (!material_) throw std::runtime_error("Cannot create particle phase material");
            auto flags = physx::PxParticlePhaseFlags(physx::PxParticlePhaseFlag::eParticlePhaseSelfCollide);
            if (!solid_) flags |= physx::PxParticlePhaseFlag::eParticlePhaseFluid;
            phase_ = system_->createPhase(material_, flags);
        }
        return material_;
    }
    unsigned Phase() { Material(); return phase_; }
    // The GPU rigid contact limit in PhysX particleAdhesionImpulseBound
    // is proportional to adhesion / dt. For a fixed interval there are
    // also 1/dt solves. Convert the 60 Hz material input to the per-solve
    // bound, preserving the authored coefficient and the contact offsets.
    void SetFluidAdhesion(float value) {
        if(solid_)return;
        fluidAdhesion_=value;
        if(material_)material_->setAdhesion(value*adhesionTimeScale_);
    }
    void PrepareFluidStep(float dt) {
        if(solid_)return;
        const float ratio=dt/float(PhysicsDefaults::timeStep);
        const float scale=ratio*ratio;
        if(scale==adhesionTimeScale_)return;
        adhesionTimeScale_=scale;
        SetFluidAdhesion(fluidAdhesion_);
    }
    void Configure(Configuration config) {
        config_ = config;
        ApplyOffsets();
    }
private:
    void ApplyOffsets() {
        const float radius = config_.spacing * .5f;
        // Fluid density kernel support is independent of granular spacing.
        const float wallRest = solid_ ? radius : radius / .6f;
        const float solidRest = wallRest;
        const float fluidRest = solid_ ? radius * .6f : radius;
        const bool sticky = config_.adhesion > 0 && config_.adhesionScale > 0;
        const float wallContact = wallRest * std::max(1.06f, sticky ? config_.adhesionRadius : 0.f);
        const float particleContact = solid_ ? wallContact : wallRest * 1.06f;
        // This SDK initializes GPU mGridCellWidth when the actor enters the scene.
        // Updating particleContactOffset alone changes the kernel radius but not the
        // search grid. Reinsert the same actor between completed simulation steps;
        // buffers, phases, materials and particle state remain owned by this system.
        const float nextContact = std::max(particleContact, std::max(solidRest, fluidRest) * 1.06f);
        auto* scene = system_->getScene();
        const bool rebuildGrid = scene && system_->getParticleContactOffset() != nextContact;
        if (rebuildGrid) scene->removeActor(*system_);
        // Expand bounds before changing rest distances; shrink only after both phases are updated.
        const float nextWallContact = std::max(wallContact, std::max(solidRest, fluidRest) * 1.06f);
        system_->setContactOffset(std::max(system_->getContactOffset(), nextWallContact));
        system_->setParticleContactOffset(std::max(system_->getParticleContactOffset(), nextContact));
        system_->setRestOffset(wallRest);
        system_->setSolidRestOffset(solidRest);
        system_->setFluidRestOffset(fluidRest);
        system_->setContactOffset(nextWallContact);
        system_->setParticleContactOffset(nextContact);
        if (rebuildGrid) {
            scene->addActor(*system_);
            NotifyParticleCountChanged();
        }
    }
    physx::PxPhysics& physics_;
    physx::PxPBDParticleSystem* system_ = nullptr;
    bool solid_;
    float fluidAdhesion_=0,adhesionTimeScale_=1;
    Configuration config_;
    physx::PxPBDMaterial* material_=nullptr;
    unsigned phase_=0;
    std::vector<physx::PxParticleBuffer*> buffers_;
};

} // namespace engine::particles
