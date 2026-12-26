#pragma once

#include "FlowContext.h"
#include "FlowExchange.h"
#include <span>
#include "FlowVoxelRenderer.h"
#include "FlowRigidColliders.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <stdexcept>
#include <memory>
#include <vector>
#include <limits>

namespace engine::gas {
class FlowSimulation
{
public:
    struct Settings
    {
        bool emitting = true;
        float position[3] = { 0.0f, 0.32f, 0.0f };
        float radius = 0.8f;
        float upwardVelocity = 2.0f; // Speed magnitude; keep the existing preset key.
        static constexpr float MaxVelocityCoupling=120.f;
        float coupleRateVelocity=30.f;
        NvFlowFloat3 emissionDirection{0.f,1.f,0.f};
        float temperature = 3.750f;
        float fuel = 1.660f;
        float smoke = 1.350f;
        float coolingRate = 1.5f;
        float ignitionTemperature = 0.000f;
        float burnRate = 3.950f;
        float temperatureBuoyancy = 1.080f;
        float vorticityStrength = 1.700f;
        float velocityDamping = 0.205f;
        float smokeDissipation = 5.0f;
        float smokePerBurn = 10.000f;
        float cellSize = 0.10f;
        float renderDensity = 3.200f;
        float fireBrightness = 14.750f;
        int raySteps = 128;
        int displayMode = 0;
        float smokeColorDensity = 2.0f;
        float smokeOpacity = 1.0f;
        std::array<std::array<float, 3>, 3> smokeColors{ {
            {{.96f,.97f,1.f}}, {{.69f,.70f,.72f}}, {{.48f,.49f,.52f}}
        } };
        // Flow temperature is relative, not Kelvin. A warm emissive ramp
        // spans soot, dull red, amber and the small hottest regions.
        NvFlowFloat3 sunDirection{.1846f,.8572f,.4808f};
        NvFlowFloat3 sunColor{1,1,1};
        float shadowStrength=1.f;
        float detail=.72f;
        float spill=1.f;
        float colormapMaxTemperature = 2.35f;
        std::array<float, 6> colormapPositions{0.f,.09f,.19f,.38f,.7f,1.f};
        std::array<std::array<float, 4>, 6> colormapColors{ {
            {{.25f,.27f,.31f,.15f}},
            {{.20f,.14f,.11f,.38f}},
            {{1.f,.028f,.002f,.45f}},
            {{1.f,.135f,.006f,.65f}},
            {{1.f,.31f,.022f,.85f}},
            {{1.f,.47f,.105f,.94f}}
        } };
        std::array<float, 6> colormapIntensities{.32f,.38f,.7f,4.1f,13.f,26.f};
    };

    struct Readback
    {
        const NvFlowUint8* temperature = nullptr;
        NvFlowUint64 temperatureSize = 0u;
        const NvFlowUint8* smoke = nullptr;
        NvFlowUint64 smokeSize = 0u;
        NvFlowUint64 frame = 0u;
        NvFlowUint64 generation = 0u;
        std::shared_ptr<const std::vector<NvFlowUint8>> temperatureOwner;
        std::shared_ptr<const std::vector<NvFlowUint8>> smokeOwner;

        bool IsValid() const
        {
            return temperature && temperatureSize > 0u &&
                smoke && smokeSize > 0u;
        }
    };

    // Per-scene native sparse allocator, solver, clock and collider snapshot.
    // Layers own parameters only. Removing any one emitter leaves the others running.
    struct SharedGrid {
        FlowContext& flowContext_;
        FlowExchange exchange;
        FlowRigidColliders colliders_;
        NvFlowGrid* grid_=nullptr;
        NvFlowGridParams* gridParams_=nullptr;
        NvFlowUint64 version_=1,offscreenVersion=0,lastSubmittedFrame_=0;
        double absoluteSimTime_=0;
        int nextLayer=0;
        bool forceClearNextFrame_=true;
        std::array<std::vector<NvFlowUint8*>,4> channels;
        explicit SharedGrid(FlowContext& ctx):flowContext_(ctx),exchange(ctx){}
        ~SharedGrid(){Shutdown();}
        SharedGrid(const SharedGrid&)=delete;
        SharedGrid& operator=(const SharedGrid&)=delete;
        void Initialize()
        {
            auto& loader = flowContext_.Loader();
            NvFlowContext* context = flowContext_.Context();
            if (!context)
            {
                throw std::runtime_error("NVIDIA Flow context is unavailable.");
            }

            NvFlowGridDesc gridDesc = NvFlowGridDesc_default;
            gridDesc.maxLocations = 8192u;

            grid_ = loader.gridInterface.createGrid(
                &flowContext_.Interface(),
                context,
                loader.opList_orig,
                loader.extOpList_orig,
                &gridDesc
            );
            if (!grid_)
            {
                throw std::runtime_error("NVIDIA Flow failed to create a simulation grid.");
            }

            gridParams_ = loader.gridParamsInterface.createGridParams();
            if (!gridParams_)
            {
                Shutdown();
                throw std::runtime_error("NVIDIA Flow failed to create grid parameters.");
            }

        }
        void Shutdown() noexcept
        {
            if (!grid_ && !gridParams_) return;
            auto& loader = flowContext_.Loader();
            if (flowContext_.DeviceQueue() && loader.deviceInterface.waitIdle)
            {
                loader.deviceInterface.waitIdle(flowContext_.DeviceQueue());
            }

            if (grid_ && loader.gridInterface.destroyGrid)
            {
                loader.gridInterface.destroyGrid(flowContext_.Context(), grid_);
                grid_ = nullptr;
            }

            if (gridParams_ && loader.gridParamsInterface.destroyGridParams)
            {
                loader.gridParamsInterface.destroyGridParams(gridParams_);
                gridParams_ = nullptr;
            }
            flowContext_.CollectUnusedResources();
        }

    };
    explicit FlowSimulation(FlowContext& flowContext,std::shared_ptr<SharedGrid> shared={})
        : flowContext_(flowContext),voxelRenderer_(flowContext),
          domain_(shared?std::move(shared):std::make_shared<SharedGrid>(flowContext))
    {
        if(domain_->nextLayer>=0x1000000)throw std::runtime_error("Flow layer id space exhausted");
        const int layer=domain_->nextLayer++;
        simulateParams_.layer=emitterParams_.layer=renderParams_.layer=offscreenParams_.layer=layer;
        simulateParams_.luid=emitterParams_.luid=renderParams_.luid=offscreenParams_.luid=NvFlowUint64(layer)+1;
    }

    FlowSimulation(const FlowSimulation&) = delete;
    FlowSimulation& operator=(const FlowSimulation&) = delete;

    Settings& GetSettings()
    {
        return settings_;
    }

    const Settings& GetSettings() const
    {
        return settings_;
    }

    bool IsSmoke() const { return smokeMode_; }
    Settings DefaultSettings() const { return Defaults(smokeMode_); }
    static Settings Defaults(bool smokeMode_)
    {
        Settings value;
        if (smokeMode_)
        {
            value.radius = 1.6f;
            value.temperature = value.fuel = value.burnRate = value.smokePerBurn = 0.0f;
            value.upwardVelocity = 4.0f;
            value.smoke = 4.0f;
            value.smokeDissipation = 0.55f;
            value.velocityDamping = 0.05f;
            value.renderDensity = 6.0f;
            value.fireBrightness = 0.8f;
            value.colormapPositions = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f };
            for (auto& color : value.colormapColors) color = { 0.5f, 0.5f, 0.5f, 1.0f };
            value.colormapIntensities.fill(1.0f);
        }
        return value;
    }
    void SetSmoke(bool smoke)
    {
        if (smokeMode_ == smoke) return;
        const int displayMode = settings_.displayMode;
        if (smokeMode_) { smokeSettings_ = settings_; smokeSettingsSaved_ = true; }
        else fireSettings_ = settings_;
        smokeMode_ = smoke;
        settings_ = smoke ? (smokeSettingsSaved_ ? smokeSettings_ : DefaultSettings()) : fireSettings_;
        settings_.displayMode = displayMode;
        Reset();
    }

    void SetSceneActive(bool active)
    {
        if (sceneActive_ == active)
        {
            return;
        }
        sceneActive_ = active;
        Reset();
    }

    bool IsSceneActive() const
    {
        return sceneActive_;
    }

    void Reset()
    {
        // Clear only this emitter, not the other plumes in the scene.
        simulateParams_.forceClear=NV_FLOW_TRUE;
        if(sceneActive_&&!domain_->grid_)domain_->Initialize();
        latestReadback_ = {};
        latestReadback_.generation = ++generation_;
        minimumReadbackFrame_ = std::numeric_limits<NvFlowUint64>::max();
    }

    void SyncRigidBodies(physx::PxScene& scene,const std::vector<physx::PxRigidActor*>& proxies={},float cellSize=0){
        domain_->colliders_.Update(scene,cellSize>0?cellSize:settings_.cellSize,proxies);
    }
    void Update(float dt,bool=false){
        FlowSimulation* single=this;
        UpdateLayers(dt,{&single,1});
    }
    void UpdateLayers(float deltaTime,std::span<FlowSimulation*> layers)
    {
        if(layers.empty()||!domain_->grid_||!domain_->gridParams_)return;
        auto& g=*domain_;
        const float safeDeltaTime = std::clamp(
            std::isfinite(deltaTime) ? deltaTime : 0.0f,
            0.0f,
            1.0f / 15.0f
        );
        if(safeDeltaTime<=0&&!g.forceClearNextFrame_)return;
        auto& channels=g.channels;
        for(auto& v:channels)v.clear();
        for(auto* layer:layers){
            if(layer->domain_!=domain_)throw std::logic_error("Incompatible Flow layer");
            layer->ApplySettings();
            channels[0].push_back(reinterpret_cast<NvFlowUint8*>(&layer->simulateParams_));
            channels[1].push_back(reinterpret_cast<NvFlowUint8*>(&layer->emitterParams_));
            channels[2].push_back(reinterpret_cast<NvFlowUint8*>(&layer->renderParams_));
            channels[3].push_back(reinterpret_cast<NvFlowUint8*>(&layer->offscreenParams_));
        }
        g.absoluteSimTime_+=safeDeltaTime;
        ++g.version_;
        const auto count=NvFlowUint64(layers.size());
        typeSnapshots_ = { {
            {g.version_, &NvFlowGridSimulateLayerParams_NvFlowReflectDataType, channels[0].data(), count},
            {g.version_, &NvFlowGridEmitterSphereParams_NvFlowReflectDataType, channels[1].data(), count},
            {g.version_, &NvFlowGridRenderLayerParams_NvFlowReflectDataType, channels[2].data(), count},
            {g.version_, &NvFlowGridOffscreenLayerParams_NvFlowReflectDataType, channels[3].data(), count},
            {g.version_, &NvFlowGridEmitterBoxParams_NvFlowReflectDataType, g.colliders_.Data(), g.colliders_.Count()}
        } };

        NvFlowDatabaseSnapshot databaseSnapshot =
        {
            g.version_,
            typeSnapshots_.data(),
            5u
        };

        NvFlowGridParamsDescSnapshot commitSnapshot =
        {
            databaseSnapshot,
            g.absoluteSimTime_,
            safeDeltaTime,
            static_cast<NvFlowBool32>(g.forceClearNextFrame_ ? NV_FLOW_TRUE : NV_FLOW_FALSE),
            nullptr,
            0u
        };

        auto& loader = flowContext_.Loader();
        loader.gridParamsInterface.commitParams(g.gridParams_, &commitSnapshot);

        NvFlowGridParamsSnapshot* paramsSnapshot =
            loader.gridParamsInterface.getParamsSnapshot(
                g.gridParams_,
                g.absoluteSimTime_,
                0u
            );

        NvFlowGridParamsDesc paramsDesc{};
        if (paramsSnapshot &&
            loader.gridParamsInterface.mapParamsDesc(
                g.gridParams_,
                paramsSnapshot,
                &paramsDesc
            ))
        {
            loader.gridInterface.simulate(
                flowContext_.Context(),
                g.grid_,
                &paramsDesc,
                g.forceClearNextFrame_ ? NV_FLOW_TRUE : NV_FLOW_FALSE
            );

            loader.gridParamsInterface.unmapParamsDesc(
                g.gridParams_,
                paramsSnapshot
            );
        }

        else
        {
            throw std::runtime_error("NVIDIA Flow could not map the simulation parameters.");
        }

        for(auto* layer:layers)layer->simulateParams_.forceClear=NV_FLOW_FALSE;
        if((layers.size()>1||g.exchange.rigid.active()||g.exchange.mesh.tracking())&&safeDeltaTime>0){
            NvFlowGridRenderData data{};
            loader.gridInterface.getRenderData(flowContext_.Context(),g.grid_,&data);
            g.exchange.run(data);
        }
        g.forceClearNextFrame_ = false;

        NvFlowUint64 flushedFrame = 0u;
        const int deviceReset = loader.deviceInterface.flush(
            flowContext_.DeviceQueue(),
            &flushedFrame,
            nullptr,
            nullptr
        );
        if (deviceReset)
        {
            throw std::runtime_error("NVIDIA Flow Vulkan device was reset.");
        }
        g.lastSubmittedFrame_ = flushedFrame;

    }
    NvFlowUint64 LastSubmittedFrame() const
    {
        return domain_->lastSubmittedFrame_;
    }

    const Readback& LatestReadback() const
    {
        return latestReadback_;
    }

    int LayerId()const{return simulateParams_.layer;}
    NvFlowTextureTransient* RenderNative(const NvFlowFloat4x4& view, const NvFlowFloat4x4& projection,
        NvFlowUint width, NvFlowUint height, NvFlowTextureTransient* depth, NvFlowTextureTransient* color,
        std::span<FlowSimulation*> layers={})
    {
        if(!sceneActive_||!domain_->grid_||domain_->absoluteSimTime_<=0.)return color;
        FlowSimulation* single=this;
        if(layers.empty())layers={&single,1};
        bool volume=false;
        for(auto* layer:layers){
            if(layer->domain_!=domain_)throw std::logic_error("Mixed Flow domains");
            layer->ApplySettings();
            volume|=layer->settings_.displayMode==0;
        }
        auto& loader=flowContext_.Loader();
        if(volume&&domain_->offscreenVersion!=domain_->version_){
            auto* snapshot=loader.gridParamsInterface.getParamsSnapshot(domain_->gridParams_,domain_->absoluteSimTime_,0u);
            NvFlowGridParamsDesc params{};
            if(!snapshot||!loader.gridParamsInterface.mapParamsDesc(domain_->gridParams_,snapshot,&params))
                throw std::runtime_error("Flow native render parameters unavailable");
            loader.gridInterface.offscreen(flowContext_.Context(),domain_->grid_,&params);
            loader.gridParamsInterface.unmapParamsDesc(domain_->gridParams_,snapshot);
            domain_->offscreenVersion=domain_->version_;
        }
        NvFlowGridRenderData data{};
        loader.gridInterface.getRenderData(flowContext_.Context(),domain_->grid_,&data);
        voxelRenderer_.Begin();
        for(auto* layer:layers)layer->AppendLayer(voxelRenderer_,data);
        return voxelRenderer_.Draw(data,view,projection,width,height,depth,color,volume);
    }
private:
    void AppendLayer(FlowVoxelRenderer& renderer,const NvFlowGridRenderData& data){
        FlowVoxelRenderer::Volume volume{};
        volume.sunTime={settings_.sunDirection.x,settings_.sunDirection.y,settings_.sunDirection.z,float(domain_->absoluteSimTime_)};
        for(size_t i=0;i<6;++i){
            volume.ramp[i]=colormapRgba_[i];
            volume.knots[i/4][i%4]=settings_.colormapPositions[i]*settings_.colormapMaxTemperature;
        }
        volume.knots[1][2]=settings_.detail;
        volume.sunColor={settings_.sunColor.x,settings_.sunColor.y,settings_.sunColor.z,settings_.shadowStrength};
        const auto& s=settings_;
        const auto axis=s.emissionDirection;
        const float offset=s.radius*.6f;
        volume.source={s.position[0]+axis.x*offset,s.position[1]+axis.y*offset,s.position[2]+axis.z*offset,s.radius};
        volume.knots[1][3]=!smokeMode_&&s.emitting&&s.displayMode==0?
            std::clamp(s.temperature*s.fuel*s.burnRate*.04f,0.f,1.f)*s.spill*s.fireBrightness/14.75f:0.f;
        renderer.Append(data,smokeMode_,s.displayMode==0,s.smokeColors,s.smokeColorDensity,
            s.smokeOpacity,s.renderDensity,s.fireBrightness,s.raySteps,volume,LayerId());
    }

    void ApplySettings()
    {
        settings_.radius = std::clamp(settings_.radius, 0.1f, 5.0f);
        settings_.upwardVelocity = std::clamp(settings_.upwardVelocity, 0.0f, 30.0f);
        settings_.temperature = std::clamp(settings_.temperature, 0.0f, 10.0f);
        settings_.fuel = std::clamp(settings_.fuel, 0.0f, 5.0f);
        settings_.smoke = std::clamp(settings_.smoke, 0.0f, 5.0f);
        settings_.cellSize = std::clamp(settings_.cellSize, 0.08f, 1.0f);
        settings_.renderDensity = std::clamp(settings_.renderDensity, 0.1f, 10.0f);
        settings_.fireBrightness = std::clamp(settings_.fireBrightness, 0.0f, 20.0f);
        settings_.raySteps = std::clamp(settings_.raySteps, 32, 256);

        settings_.coolingRate = std::isfinite(settings_.coolingRate) ?
            std::clamp(settings_.coolingRate, 0.0f, 10.0f) : Settings{}.coolingRate;
        simulateParams_.advection.coolingRate = settings_.coolingRate;
        settings_.ignitionTemperature = std::isfinite(settings_.ignitionTemperature) ?
            std::clamp(settings_.ignitionTemperature, 0.0f, 5.0f) : Settings{}.ignitionTemperature;
        simulateParams_.advection.ignitionTemp = settings_.ignitionTemperature;
        settings_.burnRate = std::isfinite(settings_.burnRate) ?
            std::clamp(settings_.burnRate, 0.0f, 20.0f) : Settings{}.burnRate;
        simulateParams_.advection.burnPerTemp = smokeMode_ ? 0.0f : settings_.burnRate;
        settings_.temperatureBuoyancy = std::isfinite(settings_.temperatureBuoyancy) ?
            std::clamp(settings_.temperatureBuoyancy, 0.0f, 10.0f) : Settings{}.temperatureBuoyancy;
        simulateParams_.advection.buoyancyPerTemp = settings_.temperatureBuoyancy;
        simulateParams_.advection.buoyancyPerSmoke = smokeMode_ ? 0.15f : 0.0f;
        settings_.vorticityStrength = std::isfinite(settings_.vorticityStrength) ?
            std::clamp(settings_.vorticityStrength, 0.0f, 5.0f) : Settings{}.vorticityStrength;
        simulateParams_.vorticity.forceScale = settings_.vorticityStrength;
        settings_.velocityDamping = std::isfinite(settings_.velocityDamping) ?
            std::clamp(settings_.velocityDamping, 0.0f, 0.99f) : Settings{}.velocityDamping;
        simulateParams_.advection.velocity.damping = settings_.velocityDamping;
        settings_.smokeDissipation = std::isfinite(settings_.smokeDissipation) ?
            std::clamp(settings_.smokeDissipation, 0.0f, 5.0f) : Settings{}.smokeDissipation;
        simulateParams_.advection.smoke.fade = settings_.smokeDissipation;
        simulateParams_.advection.smoke.damping = smokeMode_ ? 0.08f : 0.30f;
        settings_.smokePerBurn = std::isfinite(settings_.smokePerBurn) ?
            std::clamp(settings_.smokePerBurn, 0.0f, 10.0f) : Settings{}.smokePerBurn;
        simulateParams_.advection.smokePerBurn = settings_.smokePerBurn;

        renderParams_.rayMarch.colorScale = settings_.fireBrightness / 3.0f;
        renderParams_.rayMarch.attenuation = 0.29f * settings_.renderDensity;
        renderParams_.rayMarch.stepSizeScale = 0.75f * 128.0f / float(settings_.raySteps);
        settings_.colormapMaxTemperature = std::isfinite(settings_.colormapMaxTemperature) ?
            std::clamp(settings_.colormapMaxTemperature, 0.01f, 10.0f) : 1.0f;
        for (size_t i = 0; i < settings_.colormapPositions.size(); ++i)
        {
            const float minimum = i ? settings_.colormapPositions[i - 1] + 0.001f : 0.0f;
            const float maximum = 1.0f - float(5 - i) * 0.001f;
            auto& position = settings_.colormapPositions[i];
            position = std::clamp(std::isfinite(position) ? position : minimum, minimum, maximum);
            auto& intensity = settings_.colormapIntensities[i];
            intensity = std::isfinite(intensity) ? std::clamp(intensity, 0.0f, 100.0f) : 1.0f;
            auto& color = settings_.colormapColors[i];
            for (auto& component : color)
                component = std::isfinite(component) ? std::clamp(component, 0.0f, 1.0f) : 0.0f;
            colormapRgba_[i] = { color[0] * intensity, color[1] * intensity, color[2] * intensity, color[3] };
        }
        renderParams_.rayMarch.colormapXMin = 0.0f;
        renderParams_.rayMarch.colormapXMax = settings_.colormapMaxTemperature;
        offscreenParams_.colormap.xPoints = settings_.colormapPositions.data();
        offscreenParams_.colormap.xPointCount = settings_.colormapPositions.size();
        offscreenParams_.colormap.rgbaPoints = colormapRgba_.data();
        offscreenParams_.colormap.rgbaPointCount = colormapRgba_.size();
        offscreenParams_.colormap.colorScale = smokeMode_ ? 2.5f : 0.2f;
        offscreenParams_.debugVolume = NvFlowDebugVolumeParams_default;
        if (smokeMode_)
        {
            auto safe = [](float v, float fallback, float low, float high) {return std::clamp(std::isfinite(v) ? v : fallback, low, high); };
            settings_.smokeColorDensity = safe(settings_.smokeColorDensity, 2.0f, .01f, 10.0f);
            settings_.smokeOpacity = safe(settings_.smokeOpacity, 1.0f, 0.0f, 5.0f);
            for (auto& color : settings_.smokeColors) for (auto& v : color) v = safe(v, .5f, 0.0f, 1.0f);
            for (size_t i = 0; i < 6; ++i)
            {
                float t = float(i) / 5.0f;
                smokeColorPositions_[i] = t;
                float blend = t < .5f ? t * 2.0f : (t - .5f) * 2.0f;
                size_t a = t < .5f ? 0 : 1;
                const auto& lo = settings_.smokeColors[a]; const auto& hi = settings_.smokeColors[a + 1];
                colormapRgba_[i] = { lo[0] + (hi[0] - lo[0]) * blend,lo[1] + (hi[1] - lo[1]) * blend,lo[2] + (hi[2] - lo[2]) * blend,1 };
            }
            offscreenParams_.colormap.xPoints = smokeColorPositions_.data();
            offscreenParams_.colormap.colorScale = 1.0f;
            renderParams_.rayMarch.colormapXMax = settings_.smokeColorDensity;
            renderParams_.rayMarch.colorScale = settings_.fireBrightness;
            renderParams_.rayMarch.attenuation = .2f * settings_.renderDensity * settings_.smokeOpacity;
            offscreenParams_.debugVolume.enabled = NV_FLOW_TRUE;
            offscreenParams_.debugVolume.applyPreShadow = NV_FLOW_TRUE;
            offscreenParams_.debugVolume.outputTemperatureScale = 0.0f;
            offscreenParams_.debugVolume.outputTemperatureOffset = 1.0f;
            offscreenParams_.debugVolume.outputScaleBySmoke = NV_FLOW_TRUE;
        }

        // Match light-space extinction to the view volume. Flow stores a
        // coarse propagated shadow plus a short fine march in density.z.
        auto& shadow=offscreenParams_.shadow;
        shadow.lightDirection=settings_.sunDirection;
        shadow.colormapXMin=0.f;
        shadow.colormapXMax=renderParams_.rayMarch.colormapXMax;
        shadow.numSteps=24;
        shadow.minIntensity=smokeMode_?.055f:.30f;
        shadow.attenuation=renderParams_.rayMarch.attenuation * settings_.shadowStrength;


        simulateParams_.physicsCollisionEnabled = NV_FLOW_TRUE;
        simulateParams_.advection.gravity = { 0.0f, -50.0f, 0.0f };
        simulateParams_.densityCellSize = settings_.cellSize;
        simulateParams_.nanoVdbExport.enabled=NV_FLOW_FALSE;
        simulateParams_.nanoVdbExport.readbackEnabled=NV_FLOW_FALSE;
        simulateParams_.simulateWhenPaused=NV_FLOW_FALSE;
        emitterParams_.enabled = settings_.emitting ? NV_FLOW_TRUE : NV_FLOW_FALSE;
        emitterParams_.position =
        {
            settings_.position[0],
            settings_.position[1],
            settings_.position[2]
        };
        emitterParams_.radius = settings_.radius;
        emitterParams_.radiusIsWorldSpace = NV_FLOW_TRUE;
        const auto& axis=settings_.emissionDirection;
        const float speed=settings_.upwardVelocity;
        emitterParams_.velocity = { axis.x*speed,axis.y*speed,axis.z*speed };
        emitterParams_.velocityIsWorldSpace = NV_FLOW_TRUE;
        emitterParams_.temperature = smokeMode_ ? 0.0f : settings_.temperature;
        emitterParams_.fuel = smokeMode_ ? 0.0f : settings_.fuel;
        emitterParams_.burn = 0.0f;
        emitterParams_.smoke = settings_.smoke;
        // The source rate is independent of orientation and target speed.
        emitterParams_.coupleRateVelocity = std::isfinite(settings_.coupleRateVelocity)
            ? std::clamp(settings_.coupleRateVelocity,0.f,Settings::MaxVelocityCoupling)
            : Settings{}.coupleRateVelocity;
        emitterParams_.coupleRateTemperature = 2.0f;
        emitterParams_.coupleRateFuel = 2.0f;
        emitterParams_.coupleRateSmoke = 2.0f;
    }

    FlowContext& flowContext_;
    FlowVoxelRenderer voxelRenderer_;
    std::array<float, 6> smokeColorPositions_{};
    bool smokeMode_ = false, smokeSettingsSaved_ = false;
    Settings fireSettings_, smokeSettings_;
    std::shared_ptr<SharedGrid> domain_;
    Settings settings_{};
    std::array<NvFlowFloat4, 6> colormapRgba_{};
    std::array<NvFlowDatabaseTypeSnapshot, 5> typeSnapshots_{};
    NvFlowGridOffscreenLayerParams offscreenParams_ = NvFlowGridOffscreenLayerParams_default;
    NvFlowGridRenderLayerParams renderParams_ = NvFlowGridRenderLayerParams_default;
    NvFlowGridSimulateLayerParams simulateParams_ = NvFlowGridSimulateLayerParams_default;
    NvFlowGridEmitterSphereParams emitterParams_ = NvFlowEmitterSphereParams_default;
    Readback latestReadback_{};
    NvFlowUint64 generation_ = 0u;
    NvFlowUint64 minimumReadbackFrame_ = 0u;
    bool sceneActive_ = false;
};
} // namespace engine::gas
