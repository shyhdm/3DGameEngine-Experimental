#pragma once
#include <execution>
#include <exception>
#include "Rendering/Mesh.h"
#include "Rendering/RayTracing/RaySoftGeometry.h"
#include "Rendering/RayTracing/RayProbeUpdates.h"
#include "Rendering/RayTracing/RayTextureBudget.h"
#include "Rendering/RayTracing/RayTextureImage.h"
#include "Diagnostics/RayTracingDiagnostics.h"
#include "Rendering/RayTracing/RayGeometrySlots.h"
#include "Rendering/RayTracing/RayContactBounds.h"
#include "Rendering/RayTracing/HdrTransmissionGeometry.h"
#include "Rendering/RayTracing/RayTerrainRevision.h"
#include "Rendering/RayTracing/RayTerrainWeightImage.h"
#include "Rendering/Graphics/RenderCommon.h"
#include "Rendering/MaterialLibrary.h"
#include "Rendering/TerrainSurfaceGpu.h"
#include "Rendering/Lights/PunctualLight.h"
#include <fstream>
#include <glm/gtc/packing.hpp>
#include <functional>
#include <cfloat>
#include <bit>
#include <iostream>
#include <numeric>
#include <memory>
#include <span>
#include <map>
#include <unordered_map>
#include <set>
#if defined(ENGINE_VULKAN_RT)
#include "Rendering/RayTracing/HardwareRayTracing.h"
#endif
namespace engine {
class RayReflections final {
    struct State;
public:
    struct Entry {const Mesh* mesh;glm::mat4 matrix;glm::vec3 color;float metallic,roughness;const MaterialSettings* settings;const Texture* baseTexture;std::array<const Texture*,materialMapCount> maps{};glm::vec2 classicSurface{.25f,32};std::uint64_t owner=0;};
    // Under the existing shadow policy, untextured unit transmission is an
    // exact identity (max(transmission, 1-opacity) == 1), not an approximation.
    static bool unitShadowTransmission(const Entry& e){
        return e.settings&&e.settings->alphaMode==0&&e.settings->transmission==1.f&&
            !e.maps[16]&&!e.settings->images[16]&&e.settings->extraTextures[10].empty();
    }
    static auto materialMaps(const MaterialSettings& m,MaterialTextures& cache){std::array<const Texture*,materialMapCount> result{};const std::array<const std::filesystem::path*,6> paths{&m.texture,&m.normalTexture,&m.metallicTexture,&m.roughnessTexture,&m.aoTexture,&m.emissiveTexture};for(std::size_t i=0;i<materialMapCount;++i){const auto& path=i<6?*paths[i]:m.extraTextures[i-6];if(m.images[i])result[i]=&cache.get(m.images[i]);else if(!path.empty())result[i]=&cache.get(path);}return result;}
    explicit RayReflections(const std::filesystem::path& path):path_(path),denoise_(path/"RayTracing"/"Denoise"/"RayDenoise.glsl",{"Temporal","Filter","TemporalOpaque","FilterOpaque"}){
        gl::GenBuffers(5,buffers_.data());glGenTextures(5,bufferTextures_.data());gl::GenFramebuffers(1,&framebuffer_);glGenTextures(1,&depth_);gl::GenVertexArrays(1,&vao_);
#if defined(ENGINE_VULKAN_RT)
        hardware_=HardwareRayTracing::Create(path);
#endif
    }
    ~RayReflections(){gl::DeleteBuffers(5,buffers_.data());glDeleteTextures(5,bufferTextures_.data());glDeleteTextures(1,&softwareImage_);glDeleteTextures(1,&depth_);glDeleteTextures(7,reflectionTargets_.data());glDeleteTextures(2,historyImages_.data());glDeleteTextures(2,filterImages_.data());glDeleteTextures(2,shadowHistory_.data());glDeleteTextures(2,shadowFilter_.data());gl::DeleteFramebuffers(1,&framebuffer_);gl::DeleteVertexArrays(1,&vao_);}
    void setEnvironment(const std::array<std::vector<glm::vec4>,3>& maps,std::uint64_t revision){
        if(environmentRevision_==revision)return;updateEnvironment();
        const std::array<int,3> offsets{int(texels_[0].y),int(texels_[0].z),int(texels_[1].x)};
        for(int i=0;i<3;++i){if(maps[i].empty()||std::size_t(offsets[i]+1)+maps[i].size()>texels_.size())throw std::runtime_error("Invalid sky environment payload");for(std::size_t j=0;j<maps[i].size();++j)texels_[offsets[i]+1+j]=glm::floatBitsToUint(maps[i][j]);}
        // Decide history compatibility in render(), together with the sun change.
        // A sky rebake alone must not erase every NRD frame during a sun drag.
        environmentRevision_=revision;environmentDirty_=true;
    }
    void setDiagnosticsEnabled(bool value){diagnostics_.setEnabled(value);
#if defined(ENGINE_VULKAN_RT)
        if(hardware_)hardware_->SetTimingEnabled(value);
#endif
    }
    void resetDiagnostics(){diagnostics_.reset();
#if defined(ENGINE_VULKAN_RT)
        if(hardware_)hardware_->ResetTimings();
#endif
    }
    std::vector<double> debugCpuSamples()const{return diagnostics_.cpuSamples();}
    std::string debugText()const{
        auto text=diagnostics_.text(hardwareSelected_,transmissionActive_,softShadows_,rayParameters_.denoise,width_,height_,instances_.size()/10,std::accumulate(ranges_.begin(),ranges_.end(),std::size_t(0),[](std::size_t total,const auto& range){return total+range.second.second;}));
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_)text+=hardware_->TimingText();
#endif
        {std::size_t count=0,isolated=0;for(std::size_t i=0;i<instances_.size()/10;++i){const auto geometry=instances_[i*10+4];if(geometry.y<4)continue;++count;const auto facet=std::size_t(geometry.z+geometry.y);if(geometry.x<0&&facet<texels_.size()&&glm::uintBitsToFloat(texels_[facet]).x>=0)++isolated;}text+="\nTransmission exit: "+std::string(sampleHdr_?"HDR":"scene tracing")+" | convex eligible "+std::to_string(count)+" instances | isolated accelerated "+std::to_string(isolated);}
        text+=std::string("\nRay texture sampling: ")+(sampledTexturesActive_?"GPU textures":"packed buffer");
        text+="\nRay texture table: "+std::to_string(textureOffsets_.size())+" textures | max "+std::to_string(textureMaximumSize_)+" px | "+std::to_string(texels_.size())+" / "+std::to_string(textureTableLimit_)+" records";
        if(!nrdError_.empty())text+="\nNRD unavailable: "+nrdError_;
        if(nrdSpecularActive_)text+=temporalReset_?"\nNRD history: reset":"\nNRD history: continue";
        if(rayParameters_.denoise){
            if(nrdSpecularActive_){text+=nrdDiffuseActive_?(rayParameters_.radianceCascades?"\nDenoise: RC direct | fallback: NRD REBLUR_DIFFUSE | reflection: NRD REBLUR_SPECULAR":"\nDenoise: NRD REBLUR_DIFFUSE + REBLUR_SPECULAR"):"\nDenoise: world GI direct | reflection: NRD REBLUR_SPECULAR";text+=nrdTransmissionActive_?" | transmission: NRD REBLUR_SPECULAR":transmissionActive_?" | transmission: temporal + spatial":"";}
            else text+=rayParameters_.radianceCascades?"\nDenoise: world-probe results direct, traced fallback filtered":"\nDenoise: temporal moments + spatial filter";
        }
        if(ready_&&hardwareSelected_&&glm::uintBitsToFloat(texels_[95]).x>0.f)text+="\nSampling: STBN 128x128x64";
        if(neeGiActive_)text+=std::string(rayParameters_.radianceCascades?"\nWorld probe fallback paths ":"\nGI NEE + MIS | New paths ")+std::to_string(rayParameters_.giSamples);
        text+="\nTerrain ray bindings: "+std::to_string(terrainSurfaces_.size());
        int diagnosticCount=0;
        for(const auto& [key,surface]:terrainSurfaces_){
            if(diagnosticCount++>=12)break;
            int layers=0;for(int id=0;id<16;++id)if(surface.records[2+id*2].x>=0)++layers;
            text+=" ["+std::to_string(key)+":"+std::to_string(surface.data->surfaceMask)+",L"+std::to_string(layers)+",O"+std::to_string(surface.offset)+"]";
        }
        int bound=0,unbound=0;for(const auto& m:materials_)if(m.terrain>=0)++bound;else ++unbound;
        text+=" materials "+std::to_string(bound)+"/"+std::to_string(unbound);
        return text+std::string("\nRough reflection GI reuse: ")+(rayParameters_.roughReflectionReuse?"ON":"OFF")+(rayParameters_.radianceCascades?(rayParameters_.bounces>=2?"\nGI: sparse world radiance cascades, two diffuse bounces":"\nGI: sparse world radiance cascades, single bounce"):"\nGI: per-pixel NEE + MIS");
    }
    void setCameraMatrices(const glm::mat4& view,const glm::mat4& projection,glm::vec2 jitter={0,0}){nrdView_=view;nrdProjection_=projection;nrdJitter_=jitter;nrdCameraValid_=true;}
    void setMotionTransforms(GLuint texture,int count,std::span<const glm::vec4> records={}){motionTexture_=texture;motionCount_=count;motionRecords_=records;}
    void resetHistory(){historyValid_=false;denoiseHistoryValid_=false;lightingRefreshFrames_=0;nrdLightingFrames_=0;historyFrames_=0;++worldEpoch_;}
    void releaseDenoiseTargets(){
        if(historyImages_[0]||filterImages_[0]||shadowHistory_[0]||shadowFilter_[0]){
            // Deleting a texture leaves references in unbound framebuffers.
            // Detach our targets so disabling ray tracing really releases storage.
            GLint draw=0,read=0;glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);
            gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
            for(int i=0;i<7;++i)gl::FramebufferTextureLayer(gl::Framebuffer,0x8CE0+i,0,0,0);
            gl::BindFramebuffer(0x8CA9,GLuint(draw));gl::BindFramebuffer(0x8CA8,GLuint(read));
        }
        if(historyImages_[0]||filterImages_[0]){
            glDeleteTextures(2,historyImages_.data());glDeleteTextures(2,filterImages_.data());
            historyImages_.fill(0);filterImages_.fill(0);
        }
        denoiseSignals_=denoiseWidth_=denoiseHeight_=0;denoiseHistoryValid_=false;
        if(shadowHistory_[0]||shadowFilter_[0])releaseShadowTargets();
    }
    bool accumulating()const{return (ready_&&historyFrames_<48)
#if defined(ENGINE_VULKAN_RT)
        ||(hardwareSelected_&&hardware_&&hardware_->preparing())
#endif
        ;}
    int motionLayer()const noexcept{
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_)return hardware_->MotionLayer();
#endif
        return softShadows_?15:13;
    }
    bool preparing()const noexcept{
#if defined(ENGINE_VULKAN_RT)
        return hardwareSelected_&&hardware_&&hardware_->preparing();
#else
        return false;
#endif
    }
    // Scene activation is a bounded retry point. Keep healthy pipelines warm.
    void resetScene() {
        glFinish();softGeometry_.clear();
#if defined(ENGINE_VULKAN_RT)
        if(hardware_)hardware_->ResetScene();
#endif
        releaseDenoiseTargets();resetHistory();ready_=false;noGeometry_=false;probeUpdates_.clear();resetDiagnostics();resetMaterialCache();
        for(auto buffer:buffers_){gl::BindBuffer(0x8C2A,buffer);gl::BufferData(0x8C2A,0,nullptr,0x88E8);}
        gl::BindBuffer(0x8C2A,0);
#if defined(ENGINE_VULKAN_RT)
        if(!hardware_) {
            hardware_=HardwareRayTracing::Create(path_);
            if(hardware_) {
                hardwareTexturesDirty_=hardwareGeometryDirty_=true;
                hardwareChangedRoots_.clear();
                for(const auto& [root,range]:ranges_)hardwareChangedRoots_.push_back(root);
                hardwareError_.clear();
            }
        }
#endif
    }
    const std::string& hardwareError()const noexcept{return hardwareError_;}
    bool hardwareSupported()const noexcept{
#if defined(ENGINE_VULKAN_RT)
        return hardware_&&hardware_->Dedicated();
#else
        return false;
#endif
    }
    bool active()const noexcept{return ready_;}
    bool noGeometry()const noexcept{return noGeometry_;}
    bool hardwareActive()const noexcept{return ready_
#if defined(ENGINE_VULKAN_RT)
        &&hardwareSelected_&&hardware_&&hardware_->Dedicated()
#else
        &&false
#endif
        ;}
    bool render(const std::vector<Entry>& entries,int width,int height,const glm::mat4& vp,glm::vec3 eye,glm::vec3 sun,glm::vec3 radiance,const std::function<void()>& drawInputs,DrawCalls::Stage stage=DrawCalls::Stage::Scene,const std::vector<PunctualLightData>& lights={},float environmentStrength=.6f,bool classic=false,float angularDiameter=0.f,const RayTracingSettings& parameters={},float photonSunBlend=0.f,float photonMaxDistance=1.5f){
        nrdDiffuseActive_=nrdSpecularActive_=nrdTransmissionActive_=false;temporalReset_=true;
        RayTracingDiagnostics::CpuScope cpu{&diagnostics_};
        const auto prepareBegin=diagnostics_.enabled?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        sampleHdr_=parameters.sampleHDR;
        auto next=parameters;next.cascadeCount=std::clamp(next.cascadeCount,1,7);next.gatherCascade=std::clamp(next.gatherCascade,0,next.cascadeCount-1);next.cascadeDistanceMultiplier=std::isfinite(next.cascadeDistanceMultiplier)?std::clamp(next.cascadeDistanceMultiplier,.05f,4.f):1.f;next.probeStepMultiplier=std::isfinite(next.probeStepMultiplier)?std::clamp(next.probeStepMultiplier,.25f,4.f):1.f;next.probeLodPixels=64.f*next.probeStepMultiplier;next.probeLodPixels=std::isfinite(next.probeLodPixels)?std::clamp(next.probeLodPixels,16.f,256.f):64.f;next.resolution=std::isfinite(next.resolution)?std::clamp(next.resolution,.25f,1.f):1.f;next.samples=std::clamp(next.samples,1,32);next.giSamples=std::clamp(next.giSamples,1,32);next.bounces=std::clamp(next.bounces,1,4);next.radianceCascades=next.radianceCascades&&next.hardware&&!classic&&hardwareSupported()&&width*next.resolution>=96&&height*next.resolution>=96;auto lightingNext=next,lightingPrevious=rayParameters_;lightingNext.showProbes=lightingPrevious.showProbes=false;if(lightingNext!=lightingPrevious){resetHistory();resetDiagnostics();}rayParameters_=next;displaySize_=glm::vec2(width,height);width=std::max(1,int(std::round(width*next.resolution)));height=std::max(1,int(std::round(height*next.resolution)));texels_[68]=glm::floatBitsToUint(glm::vec4(next.samples,next.bounces,float(next.reuse),float(next.denoise)));
        const bool selected=next.hardware&&hardwareSupported();
        if(selected!=hardwareSelected_){resetHistory();reflectionAllocated_=false;diagnostics_.reset();}
        hardwareSelected_=selected;
        photonSunBlend=std::clamp(photonSunBlend,0.f,1.f);photonMaxDistance=std::clamp(photonMaxDistance,.1f,10.f);
        if(photonSunBlend!=photonSunBlend_||photonMaxDistance!=photonMaxDistance_){shadowValid_=false;photonSunBlend_=photonSunBlend;photonMaxDistance_=photonMaxDistance;}
        ready_=false;noGeometry_=entries.empty();if(noGeometry_)return false;State restore;currentBank_=frameIndex_&1;const bool traceTransmission=!classic&&std::any_of(entries.begin(),entries.end(),[](const Entry& e){return e.settings&&e.settings->transmission>0.0f&&!e.settings->unlit;});
        if(classicActive_!=classic){classicActive_=classic;resetHistory();diagnostics_.reset();}
        if(transmissionActive_!=traceTransmission){transmissionActive_=traceTransmission;resetHistory();}
        const bool basicScene=classic||std::all_of(entries.begin(),entries.end(),[this](const Entry& e){return !e.settings||(hardwareSelected_?basicRayMaterial(*e.settings):!e.settings->advanced());});
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_){
            hardware_->SetSampleHdr(sampleHdr_);
            const bool soft=angularDiameter>0||std::any_of(lights.begin(),lights.end(),[](const auto& light){return light.radius>0;});
            try{if(!hardware_->Prepare(basicScene,traceTransmission,classic,soft,next.radianceCascades,next.bounces>=2,next.spatialProbeLod)){resetHistory();return false;}}
            catch(const std::exception& e){if(dynamic_cast<const HardwareRayTracing::DeviceLostError*>(&e)){hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;ready_=false;reflectionAllocated_=false;image_=0;throw;}std::cerr<<"Ray shader fallback: "<<e.what()<<'\n';hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;reflectionAllocated_=false;image_=0;}
        }
#endif
        neeGiActive_=!classic;
        const auto oldMaterials=materials_.size();
        denoiseHistoryValid_=false;if(lightingRefreshFrames_>0)--lightingRefreshFrames_;if(nrdLightingFrames_>0)--nrdLightingFrames_;
        updateEnvironment();prepareTerrainSurfaces(entries);pruneMaterialCache(entries);updateLights(lights,environmentStrength,angularDiameter);

        std::size_t pose=0;bool animatedMaterial=false;for(const auto& entry:entries){const auto combine=[&](std::size_t value){pose^=value+0x9e3779b9+(pose<<6)+(pose>>2);};if(classic){combine(std::hash<float>{}(entry.classicSurface.x));combine(std::hash<float>{}(entry.classicSurface.y));}combine(entry.mesh->geometryRevision());combine(entry.mesh->poseRevision());combine(reinterpret_cast<std::size_t>(entry.mesh));for(int column=0;column<4;++column)for(int row=0;row<4;++row)combine(std::hash<float>{}(entry.matrix[column][row]));if(entry.settings)for(const auto& mapping:entry.settings->mappings)animatedMaterial|=bool(mapping.animation);}sceneChanged_=pose!=previousPose_||animatedMaterial;previousPose_=pose;
        const auto geometryBegin=diagnostics_.enabled?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        update(entries);
        diagnostics_.geometryPrepared(geometryBegin);
        if(neeGiActive_)updateLightSampling();
        bool lodChanged=false;
        if(next.radianceCascades){
            Bounds bounds;for(const auto& instance:instanceCache_)bounds.add(instance.world);
            // Rigid motion must not shift the world's quantization origin/scale.
            // Refit the grid only for a new geometry layout, not falling bodies.
            if(!cascadeGridValid_||geometryDirty_){cascadeGridLow_=bounds.low;cascadeGridExtent_=glm::max(bounds.high-bounds.low,glm::vec3(.01f));cascadeGridValid_=true;}
            const auto extent=cascadeGridExtent_;
            const float target=std::isfinite(next.probeLodPixels)?std::clamp(next.probeLodPixels,16.f,256.f):64.f;
            const float focal=glm::length(glm::vec3(vp[0][1],vp[1][1],vp[2][1]))*displaySize_.y*.5f;
            texels_[93]=glm::floatBitsToUint(glm::vec4(cascadeGridLow_,next.spatialProbeLod?focal:0.f));
            texels_[94]=glm::floatBitsToUint(glm::vec4(extent,target));
            lodChanged=vp!=previousVP_;
        }
        const bool cascadeLightingRefresh=geometryDirty_||gpuPoseChanged_||materialDirty_||texturesDirty_||environmentDirty_||!historyValid_||previousSun_!=sun||previousRadiance_!=radiance||previousEnvironmentStrength_!=environmentStrength;
        // A receiver can stay still while the light's shadow footprint moves.
        // Reject packed visibility history independently of compatible NRD GI.
        // Otherwise 8-bit rounding can pin an obsolete 1/255 or 2/255 visibility.
        if(previousSun_!=sun||previousRadiance_!=radiance)shadowValid_=false;
        if(previousRadiance_!=radiance||previousEnvironmentStrength_!=environmentStrength
            ||(environmentDirty_&&(previousSun_==sun||!hardwareSelected_||classic)))resetHistory();
        else if(oldMaterials!=materials_.size())resetLightingHistory(true);
        else if(previousSun_!=sun){resetLightingHistory(glm::distance(previousSun_,sun)<=.1f);nrdLightingFrames_=8;}
        previousSun_=sun;previousRadiance_=radiance;previousEnvironmentStrength_=environmentStrength;
        // Preserve compatible probes for bounded rigid edits; other edits reset.
        const bool localUpdate=probeUpdates_.update(entries,frameIndex_,sceneChanged_);
        const bool cascadeHardRefresh=cascadeLightingRefresh||!localUpdate||animatedMaterial;
        lodChanged|=!probeUpdates_.regions().empty();
        if(!localUpdate||geometryDirty_||gpuPoseChanged_||animatedMaterial)++worldEpoch_;
        shadowSceneCompatible_=probeUpdates_.shadowHistoryCompatible()&&!geometryDirty_&&!gpuPoseChanged_&&!animatedMaterial&&!materialDirty_;
        texels_[70]=glm::floatBitsToUint(glm::vec4(float(probeUpdates_.regions().size()),float(probeUpdates_.fastRefresh(frameIndex_)),next.cascadeDistanceMultiplier,0));texels_[70].w=glm::packHalf2x16(glm::vec2(photonSunBlend,photonMaxDistance));
        for(std::size_t i=0;i<probeUpdates_.regions().size();++i){
            const auto& region=probeUpdates_.regions()[i];
            texels_[71+i*2]=glm::floatBitsToUint(glm::vec4(region.low,0));
            texels_[72+i*2]=glm::floatBitsToUint(glm::vec4(region.high,0));
        }
        texels_[95]=glm::floatBitsToUint(glm::vec4(hardwareSelected_&&!classic?float(stbnOffset_):0.f,float(worldEpoch_),float(next.roughReflectionReuse),float(next.giSamples)));
        // The fast visibility query is valid only when every submitted material
        // blocks light without alpha testing or transmission. Re-evaluate each
        // frame so editing/spawning glass or foliage immediately restores the
        // material-aware path, including secondary-ray shadow queries.
        const bool opaqueShadowScene=std::all_of(entries.begin(),entries.end(),[](const Entry& entry){
            return !entry.settings||(entry.settings->alphaMode==0&&entry.settings->transmission<=0.f);
        });
        const bool opaqueExceptUnitGlass=std::all_of(entries.begin(),entries.end(),[](const Entry& e){
            return !e.settings||(e.settings->alphaMode==0&&e.settings->transmission<=0.f)||unitShadowTransmission(e);
        });
        // 2 permits an opaque query with identity-transmission instances masked
        // out. Photon sunlight ownership still requires the material-aware path.
        texels_[69]=glm::floatBitsToUint(glm::vec4(opaqueShadowScene?1.f:opaqueExceptUnitGlass?2.f:0.f,float(terrainPomActive_),float(softShadows_?15:13),float(next.reuse)));
#if defined(ENGINE_VULKAN_RT)
        hardwareTexturesDirty_|=texturesDirty_;
        if(geometryDirty_)for(int root:changedRoots_)if(std::find(hardwareChangedRoots_.begin(),hardwareChangedRoots_.end(),root)==hardwareChangedRoots_.end())hardwareChangedRoots_.push_back(root);
        hardwareGeometryDirty_|=geometryDirty_;
#endif
        if(texturesDirty_){uploadTextures();texturesDirty_=false;}
        else {gl::BindBuffer(0x8C2A,buffers_[4]);gl::BufferSubData(0x8C2A,0,(environmentDirty_?environmentTexels_:96)*sizeof(glm::uvec4),texels_.data());if(samplingTableDirty_||samplingEnvironmentDirty_)gl::BufferSubData(0x8C2A,samplingOffset_*sizeof(glm::uvec4),(samplingTableDirty_?samplingCapacity_:1536)*sizeof(glm::uvec4),texels_.data()+samplingOffset_);}
        if(!materialUpdates_.empty()){
            gl::BindBuffer(0x8C2A,buffers_[4]);
            for(auto [offset,count]:materialUpdates_)gl::BufferSubData(0x8C2A,offset*sizeof(glm::uvec4),count*sizeof(glm::uvec4),texels_.data()+offset);
        }
        GLuint image=0;
        const auto hardwareBegin=diagnostics_.enabled?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_)try{
            if(hardwareTexturesDirty_){hardware_->SetTextures(texels_);hardwareTexturesDirty_=false;}
            else {hardware_->SetTextureHeader(texels_.data(),96);if(environmentDirty_)hardware_->SetTextureRange(0,texels_.data(),environmentTexels_);if(samplingTableDirty_||samplingEnvironmentDirty_)hardware_->SetTextureRange(samplingOffset_,texels_.data()+samplingOffset_,samplingTableDirty_?samplingCapacity_:1536);}
            if(sampledTexturesDirty_){hardware_->SetSampledTextures(sampledTextures_);for(auto& sampledImage:sampledTextures_)sampledImage.mips.clear();sampledTexturesDirty_=false;}
            for(auto [offset,count]:materialUpdates_)hardware_->SetTextureRange(offset,texels_.data()+offset,count);
            if(hardwareGeometryDirty_){std::map<int,uint64_t> terrainIdentities;for(const auto& [key,g]:geometry_)if(g.gpuTerrain)terrainIdentities.emplace(g.root,g.terrainIdentity);hardware_->SetGeometry(triangles_,ranges_,hardwareChangedRoots_,terrainIdentities);hardwareGeometryDirty_=false;hardwareChangedRoots_.clear();}
            std::vector<HardwareRayTracing::SkinEntry> skins;
            for(const auto& [key,g]:geometry_){const auto* mesh=reinterpret_cast<const Mesh*>(key.first);if(!mesh->jointPalette().empty())skins.push_back({g.root,g.revision,mesh->poseRevision(),mesh->vertices(),mesh->indices(),g.triangleOrder,mesh->jointPalette()});}
            hardware_->SetSkinning(skins);
            std::vector<HardwareRayTracing::SoftEntry> soft;
            for(const auto& [key,g]:geometry_)if(g.gpuSoft){const auto* mesh=reinterpret_cast<const Mesh*>(key.first);soft.push_back({g.root,g.revision,mesh->geometryRevision(),mesh->gpuPositions(),uint32_t(mesh->vertexCount()),mesh->gpuFrame(),mesh->indices(),g.triangleOrder});}
            hardware_->SetSoftBodies(soft);
            std::vector<HardwareRayTracing::TerrainEntry> terrain;
            for(const auto& [key,g]:geometry_)if(g.gpuTerrain){const auto* mesh=reinterpret_cast<const Mesh*>(key.first);terrain.push_back({g.root,g.terrainIdentity,g.revision,rayTerrainPoseRevision(*mesh),mesh->terrainDraw(),mesh->indices(),g.triangleOrder,glm::vec4(g.material.tiling*g.material.mappings[0].scale,g.material.mappings[0].offset),glm::vec2(std::cos(g.material.mappings[0].rotation),std::sin(g.material.mappings[0].rotation))});}
            hardware_->SetTerrains(terrain);
            hardware_->SetEmitterSampling(neeGiActive_&&gpuEmitters_,texels_[1].z,texels_[1].w);
            // Inputs may retire the shared texture when the GI layout changes.
            if(hardware_->InputsChanged(width,height,softShadows_,next.radianceCascades,next.cascadeCount,next.bounces>=2,traceTransmission))restore.forgetTexture(image_);
            image=hardware_->Inputs(width,height,softShadows_,next.radianceCascades,next.cascadeCount,next.bounces>=2,traceTransmission);
        }catch(const std::exception& e){if(dynamic_cast<const HardwareRayTracing::DeviceLostError*>(&e)){hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;ready_=false;reflectionAllocated_=false;image_=0;throw;}std::cerr<<"Ray query fallback: "<<e.what()<<'\n';hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;reflectionAllocated_=false;image_=0;pruneMaterialCache(entries);updateLights(lights,environmentStrength,angularDiameter);update(entries);if(neeGiActive_)updateLightSampling();uploadTextures();texturesDirty_=false;}
#endif
        materialUpdates_.clear();materialDirty_=false;
        diagnostics_.hardwarePrepared(hardwareBegin);
        environmentDirty_=samplingEnvironmentDirty_=samplingTableDirty_=false;if(geometryDirty_)++softUploadEpoch_;geometryDirty_=false;diagnostics_.prepared(prepareBegin);
        if(!image){ensureSoftwareGeometry();updateSoftwareInstances();
            std::vector<int> softRoots;for(const auto& [key,g]:geometry_)if(g.gpuSoft){softRoots.push_back(g.root);const auto* mesh=reinterpret_cast<const Mesh*>(key.first);softGeometry_.update(path_,g.root,*mesh,g.triangleOrder,g.nodes,ranges_.at(g.root).first,buffers_[1],buffers_[0],softUploadEpoch_);}softGeometry_.retain(softRoots);
            if(neeGiActive_&&gpuEmitters_)softGeometry_.emitters(path_,texels_[1].z,texels_[1].w,buffers_[1],buffers_[2],buffers_[4]);
            if(!softwareImage_)glGenTextures(1,&softwareImage_);image=softwareImage_;gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image);
            if(width!=width_||height!=height_||!softwareAllocated_||softwareLayers_!=(softShadows_?15:13)){softwareLayers_=softShadows_?15:13;gl::TexImage3D(0x8C1A,0,0x8814,width,height,softwareLayers_,0,GL_RGBA,GL_FLOAT,nullptr);softwareAllocated_=true;}
            glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);}
        image_=image;gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::ActiveTexture(gl::Texture0+31);glBindTexture(GL_TEXTURE_2D,depth_);
        if(width!=width_||height!=height_){glTexImage2D(GL_TEXTURE_2D,0,gl::DepthComponent24,width,height,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);}
        if(!reflectionTargets_[0])glGenTextures(7,reflectionTargets_.data());
        if(width!=width_||height!=height_||!reflectionAllocated_){
            resetDiagnostics();
            bool allocateSoftwareTargets=true;
#if defined(ENGINE_VULKAN_RT)
            allocateSoftwareTargets=!hardwareSelected_;
#endif
            if(allocateSoftwareTargets)for(auto target:reflectionTargets_){glBindTexture(GL_TEXTURE_2D,target);glTexImage2D(GL_TEXTURE_2D,0,0x8814,width,height,0,GL_RGBA,GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);}
            resetHistory();reflectionAllocated_=true;
        }
        ensureDenoiseTargets(width,height,next.denoise,restore);
        width_=width;height_=height;
        gl::FramebufferTexture2D(gl::Framebuffer,gl::DepthAttachment,GL_TEXTURE_2D,depth_,0);
        const GLenum outputs[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3,0x8CE4,0x8CE5,0x8CE6};
        for(int attachment=3;attachment<7;++attachment)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[attachment],0,0,0);
        gl::FramebufferTextureLayer(gl::Framebuffer,outputs[0],image,0,currentBank_*6+2);gl::FramebufferTextureLayer(gl::Framebuffer,outputs[1],image,0,currentBank_*6);gl::FramebufferTextureLayer(gl::Framebuffer,outputs[2],image,0,currentBank_*6+1);const bool deformMotion=hardwareSelected_;
        if(deformMotion)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[3],image,0,motionLayer());gl::DrawBuffers(deformMotion?4:3,outputs);
        if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete)throw std::runtime_error("Ray reflection input framebuffer is incomplete");
        glViewport(0,0,width,height);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        {RayGpuTimer::Scope timing(diagnostics_.timer(RayTracingDiagnostics::Inputs));drawInputs();}
        gl::BindFramebuffer(gl::Framebuffer,restore.drawFramebuffer);
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_)try{
            HardwareRayTracing::Parameters params{};params.previousVP=previousVP_;params.viewProjection=vp;params.eye=glm::vec4(eye,float(softShadows_));params.sun=glm::vec4(sun,next.cascadeCount);params.previousEye=glm::vec4(radiance,next.gatherCascade);params.dimensions={width,height,traceTransmission?1:0,basicScene?1:0};params.timing.x=frameIndex_++;params.timing.y=historyValid_;params.timing.z=currentBank_;params.timing.w=classic;params.material.x=next.radianceCascades?2.f:0.f;params.material.y=next.radianceCascades?float(next.bounces>=2):float(next.bounces);params.material.z=next.radianceCascades?(cascadeHardRefresh?2.f:float(lodChanged)):0.f;params.material.w=float(diagnostics_.enabled);
#if defined(ENGINE_NRD)
            RayNrdDenoiser::Frame nrdFrame{nrdView_,nrdProjection_,uint32_t(width),uint32_t(height),uint32_t(currentBank_),!(historyValid_||denoiseHistoryValid_)};
            temporalReset_=nrdFrame.reset;nrdFrame.motionCount=uint32_t(motionCount_);nrdFrame.motionLayer=uint32_t(motionLayer());
            nrdFrame.jitterPixels=nrdJitter_*glm::vec2(width,height)/displaySize_;
            nrdFrame.lightingMoving=nrdLightingFrames_>0;nrdFrame.geometryMoving=sceneChanged_||gpuPoseChanged_||animatedMaterial||vp!=previousVP_;nrdFrame.diffuseFallbackOnly=next.radianceCascades;
            hardware_->SetNrdFrame(next.denoise&&!classic&&nrdCameraValid_,nrdFrame,motionRecords_);
#endif
            {RayGpuTimer::Scope timing(diagnostics_.timer(RayTracingDiagnostics::Hardware));hardware_->SetTimingEnabled(diagnostics_.enabled);hardware_->ReleaseToVulkan();hardware_->Draw(instances_,params,next.radianceCascades&&next.spatialProbeLod);}
#if defined(ENGINE_NRD)
            nrdDiffuseActive_=hardware_->NrdActive();nrdSpecularActive_=hardware_->NrdSpecularActive();nrdTransmissionActive_=hardware_->NrdTransmissionActive();nrdError_=hardware_->NrdError();
#endif
#if defined(ENGINE_VALIDATE_TERRAIN_RT)
            if(frameIndex_%20==0)validateTerrainGeometry();
#endif
            resolve(vp,stage);ready_=true;return true;
        }catch(const std::exception& e){if(dynamic_cast<const HardwareRayTracing::DeviceLostError*>(&e)){hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;ready_=false;reflectionAllocated_=false;image_=0;throw;}std::cerr<<"Ray query frame failed: "<<e.what()<<'\n';hardwareError_=e.what();restore.forgetTexture(image_);hardware_.reset();hardwareSelected_=false;reflectionAllocated_=false;image_=0;return false;}
#endif
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        for(int i=0;i<7;++i)gl::FramebufferTexture2D(gl::Framebuffer,outputs[i],GL_TEXTURE_2D,reflectionTargets_[i],0);gl::DrawBuffers(5,outputs);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
        auto& activeShader=classic?classicShader_:basicScene?basicShader_:shader_;
        if(!activeShader){
            if(classic)activeShader=std::make_unique<Shader>(path_/"RayTracing"/"Tracing"/"RayReflections.glsl",std::initializer_list<std::string>{"ReflectionClassic"});
            else if(basicScene)activeShader=std::make_unique<Shader>(path_/"RayTracing"/"Tracing"/"RayReflections.glsl",std::initializer_list<std::string>{"ReflectionBasic"});
            else activeShader=std::make_unique<Shader>(path_/"RayTracing"/"Tracing"/"RayReflections.glsl",std::initializer_list<std::string>{"Reflection","Transmission"});
        }
        if(sampleHdr_&&traceTransmission&&!hdrShader_)hdrShader_=loadHdrShader();
        auto& indirectShader=classic?classicIndirectShader_:basicScene?basicIndirectShader_:indirectShader_;
        if(!indirectShader)indirectShader=loadGIShader({classic?"IndirectClassic":basicScene?"IndirectBasic":"Indirect"});
        const std::array<const char*,3> passes=classic?std::array<const char*,3>{"ReflectionClassic","IndirectClassic",""}:basicScene?std::array<const char*,3>{"ReflectionBasic","IndirectBasic",""}:std::array<const char*,3>{"Reflection","Indirect","Transmission"};const int frame=frameIndex_++;
        std::unique_ptr<RayGpuTimer::Scope> indirectTiming;
        for(int iteration=0;iteration<(traceTransmission?3:2);++iteration){
        const int pass=iteration;
        const char* passName=pass==2&&sampleHdr_?"Transmission":passes[pass];
        auto* passShader=pass==2&&sampleHdr_?hdrShader_.get():pass==1?indirectShader.get():activeShader.get();
        std::unique_ptr<RayGpuTimer::Scope> passTiming;
        if(pass==1){if(!indirectTiming)indirectTiming=std::make_unique<RayGpuTimer::Scope>(diagnostics_.timer(RayTracingDiagnostics::Indirect));}
        else passTiming=std::make_unique<RayGpuTimer::Scope>(diagnostics_.timer(pass==0?RayTracingDiagnostics::Reflection:RayTracingDiagnostics::Transmission));
        passShader->usePass(passName);passShader->setInt("nodes",0);passShader->setInt("triangles",1);passShader->setInt("instances",2);passShader->setInt("topNodes",3);passShader->setInt("surfaceTexels",4);passShader->setInt("surfaces",5);
        passShader->setMatrix4("previousVP",previousVP_);passShader->setBool("reuseValid",historyValid_);passShader->setMatrix4("viewProjection",vp);passShader->setVector4("eye",glm::vec4(eye,0));passShader->setVector4("sun",glm::vec4(sun,0));passShader->setVector4("previousEye",glm::vec4(radiance,0));passShader->setVector2("viewport",glm::vec2(width,height));passShader->setInt("frameIndex",frame);passShader->setInt("guideBank",currentBank_);passShader->setBool("classicLighting",classic);
        for(int i=0;i<5;++i){gl::ActiveTexture(gl::Texture0+i);glBindTexture(0x8C2A,bufferTextures_[i]);gl::BindSampler(i,0);}
        gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,image);gl::BindSampler(5,0);
            gl::DrawBuffers(5,outputs);
            glViewport(0,0,width,height);
            gl::BindVertexArray(vao_);{DrawCalls::Scope scope(stage,passName,"World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
            gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image);
            const auto copy=[&](int attachment,int layer){glReadBuffer(outputs[attachment]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,layer,0,0,width,height);};
            if(pass==0){copy(0,3);copy(1,4);copy(2,5);}
            else if(pass==1){copy(1,4);copy(3,currentBank_*2+9);copy(4,currentBank_*2+10);}
            else copy(2,5);
        }
        if(softShadows_){
            glViewport(0,0,width,height);
            RayGpuTimer::Scope timing(diagnostics_.timer(RayTracingDiagnostics::Shadows));
            if(!shadowTrace_)shadowTrace_=std::make_unique<Shader>(path_/"RayTracing"/"Tracing"/"RayReflections.glsl",std::initializer_list<std::string>{"SoftShadows"});
            auto& s=*shadowTrace_;s.usePass("SoftShadows");s.setInt("nodes",0);s.setInt("triangles",1);s.setInt("instances",2);s.setInt("topNodes",3);s.setInt("surfaceTexels",4);s.setInt("surfaces",5);s.setVector2("viewport",glm::vec2(width,height));s.setVector4("sun",glm::vec4(sun,0));s.setInt("frameIndex",frame);s.setInt("guideBank",currentBank_);s.setBool("classicLighting",classic);
            gl::DrawBuffers(2,outputs);gl::BindVertexArray(vao_);{DrawCalls::Scope scope(stage,"RaySoftShadows","World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
            gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image);glReadBuffer(outputs[0]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,13,0,0,width,height);glReadBuffer(outputs[1]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,14,0,0,width,height);
        }
        resolve(vp,stage);
        ready_=true;return true;
    }
    void bindCausticScene(Shader& shader){
        syncSoftwareSkinning();updateSoftwareInstances();shader.setInt("nodes",0);shader.setInt("triangles",1);shader.setInt("instances",2);shader.setInt("topNodes",3);shader.setInt("surfaceTexels",4);shader.setBool("classicLighting",false);shader.setInt("frameIndex",frameIndex_);
        for(int i=0;i<5;++i){gl::ActiveTexture(gl::Texture0+i);gl::BindSampler(i,0);glBindTexture(0x8C2A,bufferTextures_[i]);}
    }
    // Read existing GI metadata on the GPU; no readback or tracing is needed.
    void drawProbes(const glm::mat4& viewProjection){
        if(!ready_||!image_||width_<=0||height_<=0||!rayParameters_.radianceCascades)return;
        State restore;
        if(!probeDebugShader_)probeDebugShader_=std::make_unique<Shader>(path_/"Raster"/"StandardLighting.glsl",std::initializer_list<std::string>{"ProbeDebug"});
        struct PointState {GLboolean enabled=glIsEnabled(0x8642);~PointState(){if(!enabled)glDisable(0x8642);}} pointState;
        glEnable(0x8642 /* PROGRAM_POINT_SIZE */);glEnable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
        auto& shader=*probeDebugShader_;shader.usePass("ProbeDebug");shader.setInt("probeSurfaces",31);shader.setMatrix4("probeVP",viewProjection);shader.setVector2("probeSize",{width_,height_});
        gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image_);gl::BindSampler(31,0);gl::BindVertexArray(vao_);

        DrawCalls::Scope scope(DrawCalls::Stage::Scene,"ProbeDisplay","GI","Points");
        // Same sparse slot capacities and metadata packing as the RC shader.
        const int capacity=width_*height_,levels=rayParameters_.cascadeCount;
        const int base=524288;
        const auto slots=[&](int level){return std::max(base>>(2*level),8);};
        const auto layers=[&](int entries){return (entries+capacity-1)/capacity;};
        int reserved=0,offset=softShadows_?15:13;
        for(int level=0;level<levels;++level)reserved+=slots(level);
        const int metaLayer=offset+layers(reserved);
        shader.setInt("probeMetaLayer",metaLayer);
        int first=0;for(int level=levels-1;level>=0;--level){first=0;for(int i=0;i<level;++i)first+=slots(i);shader.setInt("probeLevel",level);shader.setInt("probeLevelOffset",first);glDrawArrays(GL_POINTS,0,slots(level));}
    }
    GLuint causticGuides()const{return image_;}
    int causticBank()const{return currentBank_;}
    glm::vec2 causticGuideSize()const{return {float(width_),float(height_)};}
    void bind(Material& material)const{gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image_);gl::BindSampler(31,0);material.set("rayReflectionImage",31);material.set("showProbeLodPatches",ready_&&rayParameters_.radianceCascades&&rayParameters_.probeLodDebug);material.set("probeCascadeCount",rayParameters_.cascadeCount);material.set("probeKeyLayer",rayParameters_.radianceCascades?cascadeKeyLayer():0);material.set("probeGatherCascade",rayParameters_.gatherCascade);material.set("probeLodFocal",glm::uintBitsToFloat(texels_[93]).w);material.set("probeLodTarget",rayParameters_.probeLodPixels);material.set("probeLodLow",glm::vec3(glm::uintBitsToFloat(texels_[93])));material.set("probeLodExtent",glm::vec3(glm::uintBitsToFloat(texels_[94])));material.set("raySurfaceLayer",currentBank_*6);material.set("rayViewport",displaySize_);material.set("rayPixelScale",displaySize_.y/height_);material.set("hasRayReflections",ready_);material.set("hasRayRoughReflectionReuse",ready_&&rayParameters_.roughReflectionReuse);material.set("hasRaySoftShadows",ready_&&softShadows_);}
private:
    int cascadeKeyLayer()const {return softShadows_?15:13;}
    void releaseShadowTargets(){
        glDeleteTextures(2,shadowHistory_.data());glDeleteTextures(2,shadowFilter_.data());
        shadowHistory_.fill(0);shadowFilter_.fill(0);shadowWidth_=shadowHeight_=0;shadowValid_=false;
    }
    void ensureDenoiseTargets(int width,int height,bool enabled,State& restore){
        // Pack colors first, then moments. Opaque passes never read or write
        // transmission, so they need four history layers and two filter layers.
        const int signals=enabled?(transmissionActive_?3:2):0;
        if((!enabled||!softShadows_)&&(shadowHistory_[0]||shadowFilter_[0])){
            for(auto texture:shadowHistory_)restore.forgetTexture(texture);
            for(auto texture:shadowFilter_)restore.forgetTexture(texture);
            releaseShadowTargets();
        }
        if(signals==denoiseSignals_&&(!signals||(width==denoiseWidth_&&height==denoiseHeight_)))return;
        for(auto texture:historyImages_)restore.forgetTexture(texture);
        for(auto texture:filterImages_)restore.forgetTexture(texture);
        glDeleteTextures(2,historyImages_.data());glDeleteTextures(2,filterImages_.data());
        historyImages_.fill(0);filterImages_.fill(0);
        denoiseSignals_=signals;denoiseWidth_=width;denoiseHeight_=height;denoiseHistoryValid_=false;
        if(!signals)return;
        glGenTextures(2,historyImages_.data());glGenTextures(2,filterImages_.data());
        const auto allocate=[&](GLuint texture,int layers){
            glBindTexture(0x8C1A,texture);gl::TexImage3D(0x8C1A,0,0x8814,width,height,layers,0,GL_RGBA,GL_FLOAT,nullptr);
            glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        };
        for(auto texture:historyImages_)allocate(texture,signals*2);
        for(auto texture:filterImages_)allocate(texture,signals);
        // Configuration/size changes already reset the ray history above.
        // New storage must also start with no temporal history.
        historyValid_=false;historyFrames_=0;
    }
    void resolve(const glm::mat4& vp,DrawCalls::Stage stage){
        if(!rayParameters_.denoise){if(vp!=previousVP_||sceneChanged_)historyFrames_=0;previousVP_=vp;historyValid_=true;historyFrames_=std::min(historyFrames_+1,48);return;}
        RayGpuTimer::Scope timing(diagnostics_.timer(RayTracingDiagnostics::Denoise));
        const GLuint currentHistory=historyImages_[currentBank_],previousHistory=historyImages_[1-currentBank_];
        const GLenum outputs[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3,0x8CE4,0x8CE5};
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::FramebufferTextureLayer(gl::Framebuffer,0x8CE6,0,0,0);
        for(int i=0;i<6;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],0,0,0);
        for(int i=0;i<denoiseSignals_;++i){gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],currentHistory,0,i);gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i+3],currentHistory,0,i+denoiseSignals_);}
        const GLenum temporalOutputs[]={outputs[0],outputs[1],GL_NONE,outputs[3],outputs[4]};
        gl::DrawBuffers(transmissionActive_?6:5,transmissionActive_?outputs:temporalOutputs);glViewport(0,0,width_,height_);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);
        if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete)throw std::runtime_error("Ray denoise framebuffer is incomplete");
        denoise_.usePass(transmissionActive_?"Temporal":"TemporalOpaque");denoise_.setBool("roughReflectionReuse",rayParameters_.roughReflectionReuse);denoise_.setInt("surfaces",5);denoise_.setInt("history",6);denoise_.setInt("momentOffset",denoiseSignals_);denoise_.setInt("guideBank",currentBank_);denoise_.setBool("historyValid",historyValid_||denoiseHistoryValid_);denoise_.setBool("lightingMoving",lightingRefreshFrames_>0);denoise_.setBool("nrdDiffuse",nrdDiffuseActive_);denoise_.setBool("nrdSpecular",nrdSpecularActive_);denoise_.setBool("nrdTransmission",nrdTransmissionActive_);denoise_.setBool("radianceCascadesGI",rayParameters_.radianceCascades);denoise_.setBool("cameraMoving",vp!=previousVP_);denoise_.setBool("geometryMoving",sceneChanged_);denoise_.setMatrix4("previousVP",previousVP_);denoise_.setVector2("viewport",glm::vec2(width_,height_));
        denoise_.setBool("objectMotionAvailable",motionTexture_!=0);denoise_.setInt("motionTransforms",9);denoise_.setInt("motionTransformCount",motionCount_);
        if(motionTexture_){gl::ActiveTexture(gl::Texture0+9);glBindTexture(0x8C2A,motionTexture_);gl::BindSampler(9,0);}
        gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,image_);gl::BindSampler(5,0);gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,previousHistory);gl::BindSampler(6,0);gl::BindVertexArray(vao_);
        {DrawCalls::Scope scope(stage,"RayTemporal","World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
        // Temporal color and moments are already in the next history bank.
        // Spatial filtering reads that estimate without copying or blurring it.
        denoise_.usePass(transmissionActive_?"Filter":"FilterOpaque");denoise_.setMatrix4("currentVP",vp);denoise_.setBool("nrdDiffuse",nrdDiffuseActive_);denoise_.setBool("nrdSpecular",nrdSpecularActive_);denoise_.setBool("nrdTransmission",nrdTransmissionActive_);denoise_.setBool("radianceCascadesGI",rayParameters_.radianceCascades);denoise_.setInt("guideBank",currentBank_);denoise_.setBool("roughReflectionReuse",rayParameters_.roughReflectionReuse);denoise_.setInt("surfaces",5);denoise_.setInt("momentsImage",7);denoise_.setInt("momentOffset",denoiseSignals_);denoise_.setInt("colorImage",8);denoise_.setVector2("viewport",glm::vec2(width_,height_));
        gl::ActiveTexture(gl::Texture0+7);glBindTexture(0x8C1A,currentHistory);gl::BindSampler(7,0);gl::BindSampler(8,0);gl::DrawBuffers(transmissionActive_?3:2,outputs);
        // Only rasterized geometry can carry denoised lighting. Project a
        // conservative union of world bounds; near-plane intersections use
        // the full viewport. Clear every destination before the clipped draw
        // so camera/object motion cannot leave old background pixels behind.
        glm::ivec4 filterRect(0,0,width_,height_);
        glm::vec2 low(width_,height_),high(0);bool bounded=true;
        for(const auto& instance:instanceCache_)for(int corner=0;corner<8;++corner){
            const auto& bounds=instance.world;
            glm::vec4 clip=vp*glm::vec4(corner&1?bounds.high.x:bounds.low.x,corner&2?bounds.high.y:bounds.low.y,corner&4?bounds.high.z:bounds.low.z,1);
            if(!std::isfinite(clip.x)||!std::isfinite(clip.y)||!std::isfinite(clip.z)||!std::isfinite(clip.w)||clip.w<=.00001f||clip.z<=-clip.w){bounded=false;break;}
            glm::vec2 pixel=(glm::vec2(clip)/clip.w*.5f+.5f)*glm::vec2(width_,height_);
            low=glm::min(low,pixel);high=glm::max(high,pixel);
        }
        if(bounded){
            glm::ivec2 a=glm::ivec2(glm::floor(glm::clamp(low-glm::vec2(2),glm::vec2(0),glm::vec2(width_,height_))));
            glm::ivec2 b=glm::ivec2(glm::ceil(glm::clamp(high+glm::vec2(2),glm::vec2(0),glm::vec2(width_,height_))));
            filterRect={a.x,a.y,std::max(0,b.x-a.x),std::max(0,b.y-a.y)};
        }
        const bool clipped=filterRect.z<width_||filterRect.w<height_;
        GLuint input=currentHistory;
        std::unique_ptr<RayGpuTimer::Scope> indirectTiming;
        // RC donors bypass diffuse filtering; only fallback pixels need it.
        const int filterPasses=3;
        for(int iteration=0;iteration<filterPasses;++iteration){
            GLuint target=filterImages_[iteration%2];
            for(int i=0;i<3;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],i<denoiseSignals_?target:0,0,i<denoiseSignals_?i:0);
            // Moments are sampled in this pass: detach their render targets.
            for(int i=3;i<6;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],0,0,0);
            if(clipped){glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);glEnable(GL_SCISSOR_TEST);glScissor(filterRect.x,filterRect.y,filterRect.z,filterRect.w);}
            gl::ActiveTexture(gl::Texture0+8);glBindTexture(0x8C1A,input);denoise_.setInt("stepWidth",1<<iteration);denoise_.setBool("firstPass",iteration==0);
            {DrawCalls::Scope scope(stage,"RayDenoise","World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}input=target;
            // SVGF feedback: the first spatial estimate stabilizes next frame's
            // diffuse and transmission histories. Keep original moments;
            // later wide filters never feed back and accumulate blur.
            if(iteration==0){glReadBuffer(outputs[1]);gl::ActiveTexture(gl::Texture0+7);glBindTexture(0x8C1A,currentHistory);gl::CopyTexSubImage3D(0x8C1A,0,0,0,1,0,0,width_,height_);
                if(transmissionActive_){glReadBuffer(outputs[2]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,2,0,0,width_,height_);}}
        }
        glDisable(GL_SCISSOR_TEST);
        gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image_);for(int i=0;i<(transmissionActive_?3:2);++i){glReadBuffer(outputs[i]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,i+3,0,0,width_,height_);}
        if(softShadows_)resolveShadows(vp,stage);
        // Next frame reads this bank's guides/reservoirs and writes the other.
        if(vp!=previousVP_||sceneChanged_)historyFrames_=0;previousVP_=vp;historyValid_=true;historyFrames_=std::min(historyFrames_+1,48);
    }

    void resolveShadows(const glm::mat4& vp,DrawCalls::Stage stage){
        if(!shadowDenoise_)shadowDenoise_=std::make_unique<Shader>(path_/"RayTracing"/"Denoise"/"RayShadowDenoise.glsl",std::initializer_list<std::string>{"Temporal","Filter"});
        if(shadowWidth_!=width_||shadowHeight_!=height_){
            if(!shadowHistory_[0])glGenTextures(2,shadowHistory_.data());if(!shadowFilter_[0])glGenTextures(2,shadowFilter_.data());
            for(GLuint texture:{shadowHistory_[0],shadowHistory_[1],shadowFilter_[0],shadowFilter_[1]}){glBindTexture(0x8C1A,texture);gl::TexImage3D(0x8C1A,0,0x8814,width_,height_,2,0,GL_RGBA,GL_FLOAT,nullptr);glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);}
            shadowWidth_=width_;shadowHeight_=height_;shadowValid_=false;
        }
        auto& shader=*shadowDenoise_;const GLenum outputs[]={0x8CE0,0x8CE1};
        for(int i=2;i<6;++i)gl::FramebufferTextureLayer(gl::Framebuffer,0x8CE0+i,0,0,0);
        gl::DrawBuffers(2,outputs);shader.usePass("Temporal");shader.setInt("surfaces",5);shader.setInt("history",6);shader.setInt("guideBank",currentBank_);shader.setBool("historyValid",shadowValid_&&(historyValid_||denoiseHistoryValid_)&&shadowSceneCompatible_);shader.setBool("lightingMoving",lightingRefreshFrames_>0);shader.setBool("cameraMoving",vp!=previousVP_);shader.setMatrix4("previousVP",previousVP_);shader.setVector2("viewport",glm::vec2(width_,height_));
        // Reuse stationary receivers unless a ray toward a light can cross a
        // swept caster region. The existing region buffer includes old/new bounds.
        shader.setInt("shadowMotionData",4);shader.setVector3("shadowSunDirection",previousSun_);
        gl::ActiveTexture(gl::Texture0+4);glBindTexture(0x8C2A,bufferTextures_[4]);gl::BindSampler(4,0);
        gl::ActiveTexture(gl::Texture0+5);glBindTexture(0x8C1A,image_);gl::BindSampler(5,0);gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,shadowHistory_[1-currentBank_]);gl::BindSampler(6,0);
        for(int i=0;i<2;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],shadowHistory_[currentBank_],0,i);
        {DrawCalls::Scope scope(stage,"RayShadowTemporal","World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}
        shader.usePass("Filter");shader.setInt("surfaces",5);shader.setInt("colorImage",6);shader.setInt("guideBank",currentBank_);shader.setVector2("viewport",glm::vec2(width_,height_));
        GLuint input=shadowHistory_[currentBank_];for(int pass=0;pass<2;++pass){for(int i=0;i<2;++i)gl::FramebufferTextureLayer(gl::Framebuffer,outputs[i],shadowFilter_[pass],0,i);gl::ActiveTexture(gl::Texture0+6);glBindTexture(0x8C1A,input);shader.setInt("stepWidth",1<<pass);{DrawCalls::Scope scope(stage,"RayShadowDenoise","World","Fullscreen");glDrawArrays(GL_TRIANGLES,0,3);}input=shadowFilter_[pass];}
        gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,image_);for(int i=0;i<2;++i){glReadBuffer(outputs[i]);gl::CopyTexSubImage3D(0x8C1A,0,0,0,13+i,0,0,width_,height_);}shadowValid_=true;
    }

    struct Bounds{glm::vec3 low{FLT_MAX},high{-FLT_MAX};void add(glm::vec3 p){low=glm::min(low,p);high=glm::max(high,p);}void add(const Bounds& b){add(b.low);add(b.high);}};
    struct InstanceCache {glm::mat4 matrix{1};glm::vec2 classic{0};int root=-1;Bounds local,world;};
    using Triangle=std::array<glm::vec4,16>;
    struct Geometry{std::uint64_t revision=0,pose=0,terrainIdentity=0;glm::vec3 color{0};float metal=-1,rough=-1;MaterialSettings material;std::vector<Triangle> triangles;std::vector<glm::vec4> nodes,packed;std::vector<uint32_t> emissiveTriangles,triangleOrder;Bounds bounds;std::vector<Bounds> boneBounds;bool gpuPose=false,gpuSoft=false,gpuTerrain=false;uint64_t cpuPose=UINT64_MAX;int root=0;uint32_t firstTriangle=0,nodeCapacity=0,triangleCapacity=0;bool packedDirty=false;};
    // CNI Eq. 8. Compute once at geometry creation; weld position/normal
    // pairs across OBJ/UV duplicates while preserving intentional hard edges.
    static bool basicRayMaterial(const MaterialSettings& material){
        for(std::size_t slot=6;slot<materialMapCount;++slot)if(material.images[slot]||!material.extraTextures[slot-6].empty())return false;
        return material.clearcoat<=0&&material.sheenColor==glm::vec3(0)&&material.specularFactor==1&&material.specularColor==glm::vec3(1)&&material.anisotropy<=0&&material.iridescence<=0&&material.diffuseTransmission<=0&&material.retroreflection<=0&&material.volumeScatter<=0;
    }
    static std::vector<float> consistentNormalAngles(std::span<const Vertex> vertices,std::span<const uint32_t> indices){
        using Key=std::array<float,6>;
        struct Hash {std::size_t operator()(const Key& key)const noexcept{
            std::size_t result=0;
            for(float value:key)result^=std::hash<float>{}(value)+0x9e3779b9+(result<<6)+(result>>2);
            return result;
        }};
        // Equality is still exact position/normal equality, including signed zero.
        // No iteration order enters the result: only per-key minimum is accumulated.
        std::unordered_map<Key,float,Hash> minimum;minimum.reserve(vertices.size());
        const auto key=[](const Vertex& v){return Key{v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z};};
        const auto count=indices.empty()?vertices.size():indices.size();
        for(std::size_t i=0;i+2<count;i+=3){const auto& a=vertices[indices.empty()?i:indices[i]];const auto& b=vertices[indices.empty()?i+1:indices[i+1]];const auto& c=vertices[indices.empty()?i+2:indices[i+2]];
            auto normal=glm::cross(b.position-a.position,c.position-a.position);if(glm::dot(normal,normal)<1e-16f)continue;normal=glm::normalize(normal);
            for(const auto* v:{&a,&b,&c}){const auto cosine=std::clamp(glm::dot(glm::normalize(v->normal),normal),0.f,1.f);auto [entry,inserted]=minimum.try_emplace(key(*v),cosine);if(!inserted)entry->second=std::min(entry->second,cosine);}}
        std::vector<float> angles(vertices.size());for(std::size_t i=0;i<vertices.size();++i){const auto entry=minimum.find(key(vertices[i]));if(entry==minimum.end())continue;const float cosine=entry->second;angles[i]=std::acos(cosine)*(1.f+.03632f*(1.f-cosine)*(1.f-cosine));}return angles;
    }
    static void refitCpuPose(Geometry& g,const Mesh& mesh){
        const auto vertices=mesh.vertices();const auto indices=mesh.indices();
        const auto palette=mesh.jointPalette();std::vector<Vertex> posed(vertices.begin(),vertices.end());
        if(!palette.empty())for(auto& v:posed){glm::mat4 skin(0);for(int j=0;j<4;++j)if(v.weights[j]>0&&std::size_t(v.joints[j])<palette.size())skin+=palette[std::size_t(v.joints[j])]*v.weights[j];v.position=glm::vec3(skin*glm::vec4(v.position,1));v.normal=glm::normalize(glm::transpose(glm::inverse(glm::mat3(skin)))*v.normal);}
        g.bounds={};
        for(std::size_t triangle=0;triangle<g.triangleOrder.size();++triangle)for(int j=0;j<3;++j){
            const auto index=std::size_t(g.triangleOrder[triangle])*3+j;const auto& v=posed[indices.empty()?index:indices[index]];
            auto& position=g.packed[triangle*16+j];position=glm::vec4(v.position,position.w);
            auto& normal=g.packed[triangle*16+j+3];normal=glm::vec4(v.normal,normal.w);g.bounds.add(v.position);
        }
        for(std::size_t end=g.nodes.size();end;end-=2){auto& low=g.nodes[end-2];auto& high=g.nodes[end-1];Bounds b;
            if(high.w<0){const auto left=std::size_t(low.w)*2,right=std::size_t(-high.w-1)*2;b.add(glm::vec3(g.nodes[left]));b.add(glm::vec3(g.nodes[left+1]));b.add(glm::vec3(g.nodes[right]));b.add(glm::vec3(g.nodes[right+1]));}
            else for(int t=int(low.w);t<int(low.w+high.w);++t)for(int j=0;j<3;++j)b.add(glm::vec3(g.packed[t*16+j]));
            low=glm::vec4(b.low,low.w);high=glm::vec4(b.high,high.w);
        }
        g.cpuPose=mesh.poseRevision();
    }
#if defined(ENGINE_VALIDATE_TERRAIN_RT)
    #include "Diagnostics/RayTerrainValidation.inl"
#endif
    void ensureSoftwareGeometry(){
        if(!softwareGeometryDirty_)return;
        upload(0,nodes_);upload(1,triangles_);softwareGeometryDirty_=false;
    }
    void syncSoftwareSkinning(){
        ensureSoftwareGeometry();
        for(auto& [key,g]:geometry_){const auto& mesh=*reinterpret_cast<const Mesh*>(key.first);if(!g.gpuPose||g.cpuPose==mesh.poseRevision())continue;
            refitCpuPose(g,mesh);const auto first=ranges_.at(g.root).first;
            for(std::size_t n=0;n<g.nodes.size();n+=2){auto low=g.nodes[n],high=g.nodes[n+1];if(high.w<0){low.w+=float(g.root);high.w-=float(g.root);}else low.w+=float(first);nodes_[g.root*2+n]=low;nodes_[g.root*2+n+1]=high;}
            std::copy(g.packed.begin(),g.packed.end(),triangles_.begin()+first*16);
            gl::BindBuffer(0x8C2A,buffers_[0]);gl::BufferSubData(0x8C2A,g.root*2*sizeof(glm::vec4),g.nodes.size()*sizeof(glm::vec4),nodes_.data()+g.root*2);
            gl::BindBuffer(0x8C2A,buffers_[1]);gl::BufferSubData(0x8C2A,first*16*sizeof(glm::vec4),g.packed.size()*sizeof(glm::vec4),g.packed.data());
        }
    }
    struct State{
        GLint drawFramebuffer=0,readFramebuffer=0,viewport[4]{},scissorBox[4]{},program=0,vao=0,active=0,arrayBuffer=0,cullMode=0,front=0,depthFunc=0;
        GLint textures[10][2]{},samplers[10]{},array31=0,texture31=0,sampler31=0;
        GLboolean depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),blend=glIsEnabled(GL_BLEND),scissor=glIsEnabled(GL_SCISSOR_TEST),depthWrite=0;GLfloat clear[4]{};
        State(){glGetIntegerv(0x8CA6,&drawFramebuffer);glGetIntegerv(0x8CAA,&readFramebuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissorBox);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(gl::VertexArrayBinding,&vao);glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8C2A,&arrayBuffer);glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);glGetIntegerv(GL_FRONT_FACE,&front);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);
            for(int i=0;i<10;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(0x8C2C,&textures[i][0]);glGetIntegerv(0x8C1D,&textures[i][1]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(gl::Texture0+31);glGetIntegerv(0x8C1D,&array31);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture31);glGetIntegerv(0x8919,&sampler31);}
        void forgetTexture(GLuint texture){
            if(!texture)return;
            // Resource retirement must not restore bindings to deleted names.
            for(auto& unit:textures)for(auto& saved:unit)if(GLuint(saved)==texture)saved=0;
            if(GLuint(array31)==texture)array31=0;if(GLuint(texture31)==texture)texture31=0;
        }
        ~State(){glScissor(scissorBox[0],scissorBox[1],scissorBox[2],scissorBox[3]);gl::BindFramebuffer(0x8CA9,drawFramebuffer);gl::BindFramebuffer(0x8CA8,readFramebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(0x8C2A,arrayBuffer);glCullFace(cullMode);glFrontFace(front);glDepthFunc(depthFunc);glDepthMask(depthWrite);glClearColor(clear[0],clear[1],clear[2],clear[3]);for(auto [cap,on]:{std::pair{GL_DEPTH_TEST,depth},std::pair{GL_CULL_FACE,cull},std::pair{GL_BLEND,blend},std::pair{GL_SCISSOR_TEST,scissor}})if(on)glEnable(cap);else glDisable(cap);
            for(int i=0;i<10;++i){gl::ActiveTexture(gl::Texture0+i);glBindTexture(0x8C2A,textures[i][0]);glBindTexture(0x8C1A,textures[i][1]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,array31);glBindTexture(GL_TEXTURE_2D,texture31);gl::BindSampler(31,sampler31);gl::ActiveTexture(active);}
    };
    static glm::vec3 linear(glm::vec3 c){for(int j=0;j<3;++j)c[j]=c[j]<=.04045f?c[j]/12.92f:std::pow((c[j]+.055f)/1.055f,2.4f);return c;}
    int build(std::vector<glm::vec4>& nodes,std::vector<int>& order,const std::vector<Bounds>& bounds,int first,int end,bool top,std::vector<Triangle>* triangles=nullptr,std::vector<uint32_t>* packedOrder=nullptr){
        Bounds b;for(int i=first;i<end;++i)b.add(bounds[order[i]]);int node=int(nodes.size()/2);nodes.push_back(glm::vec4(b.low,0));nodes.push_back(glm::vec4(b.high,0));
        if(end-first<=(top?1:4)){if(top){nodes[node*2].w=float(order[first]);nodes[node*2+1].w=1;}else{int start=int(triangles_.size()/16);for(int i=first;i<end;++i){if(packedOrder)packedOrder->push_back(uint32_t(order[i]));for(auto v:(*triangles)[order[i]])triangles_.push_back(v);}nodes[node*2].w=float(start);nodes[node*2+1].w=float(end-first);}return node;}
        auto extent=b.high-b.low;int axis=extent.x>extent.y?0:1;if(extent.z>extent[axis])axis=2;int mid=(first+end)/2;
        std::nth_element(order.begin()+first,order.begin()+mid,order.begin()+end,[&](int a,int c){return bounds[a].low[axis]+bounds[a].high[axis]<bounds[c].low[axis]+bounds[c].high[axis];});
        int left=build(nodes,order,bounds,first,mid,top,triangles,packedOrder),right=build(nodes,order,bounds,mid,end,top,triangles,packedOrder);nodes[node*2].w=float(left);nodes[node*2+1].w=float(-right-1);return node;
    }
    void upload(int slot,const std::vector<glm::vec4>& data){GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);if(data.size()>static_cast<std::size_t>(maximum))throw std::runtime_error("Ray geometry exceeds OpenGL texture buffer limits");gl::BindBuffer(0x8C2A,buffers_[slot]);gl::BufferData(0x8C2A,static_cast<std::ptrdiff_t>(data.size()*sizeof(glm::vec4)),data.data(),0x88E8);gl::ActiveTexture(gl::Texture0+slot);glBindTexture(0x8C2A,bufferTextures_[slot]);gl::TexBuffer(0x8C2A,0x8814,buffers_[slot]);}
    #include "Rendering/RayTracing/RayTerrainSurface.inl"
    void resetMaterialCache(){
        for(auto& [key,surface]:terrainSurfaces_)surface.offset=-1;
        texels_.resize(staticTexels_);samplingOffset_=samplingCapacity_=0;samplingTableDirty_=false;textureOffsets_.clear();sampledTextures_.clear();sampledTexturesDirty_=true;materials_.clear();materialUpdates_.clear();materialDirty_=false;texturesDirty_=true;
        hdrPlanes_.clear();geometry_.clear();terrainGeometryCache_.clear();nodeSlots_.clear();triangleSlots_.clear();nodes_.clear();triangles_.clear();ranges_.clear();instanceCache_.clear();instances_.clear();top_.clear();
        geometryDirty_=softwareGeometryDirty_=softwareInstancesDirty_=true;cascadeGridValid_=false;changedRoots_.clear();resetHistory();
#if defined(ENGINE_VULKAN_RT)
        hardwareTexturesDirty_=hardwareGeometryDirty_=true;hardwareChangedRoots_.clear();
#endif
    }
    void pruneMaterialCache(const std::vector<Entry>& entries){
        std::map<std::uint64_t,const Texture*> active;
        for(const auto& e:entries){
            if(!e.settings)continue;auto maps=e.maps;if(!maps[0])maps[0]=e.baseTexture;
            for(std::size_t i=0;i<materialMapCount;++i)if(maps[i])active.emplace(maps[i]->identity(),maps[i]);
            if(e.baseTexture)active.emplace(e.baseTexture->identity(),e.baseTexture);
        }
        for(const auto& [key,surface]:terrainSurfaces_){for(const auto& weight:surface.weights)if(weight)active.emplace(weight->identity(),weight.get());}
        if(terrainSurfaceGpu_)for(const auto& [key,surface]:terrainSurfaces_)for(int id=0;id<16;++id)if(surface.data->surfaceMask&(1u<<id))for(int c=0;c<3;++c)if(const auto* t=terrainSurfaceGpu_->rayTexture(id,c))active.emplace(t->identity(),t);
        GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);
        textureTableLimit_=std::min(RayTextureBudget::addressLimit,std::size_t(std::max(maximum,0)));
#if defined(ENGINE_VULKAN_RT)
        if(hardwareSelected_&&hardware_)textureTableLimit_=std::min(textureTableLimit_,hardware_->TextureTexelLimit());
#endif
        std::size_t records=entries.size()*materialRecordSize+terrainSurfaces_.size()*34;
        for(const auto& e:entries)if(e.settings)for(const auto& mapping:e.settings->mappings)
            if(mapping.animation)records+=1+mapping.animation->times.size();
        // Leave capacity for light-sampling records and future material edits.
        const auto reserve=textureTableLimit_/4;
        if(staticTexels_+records+reserve>=textureTableLimit_)throw std::runtime_error("Ray material metadata exceeds the available table budget");
        std::vector<std::pair<int,int>> dimensions;dimensions.reserve(active.size());
        for(const auto& [id,texture]:active)dimensions.emplace_back(texture->width(),texture->height());
        bool direct=false;
#if defined(ENGINE_VULKAN_RT)
        direct=hardwareSelected_&&hardware_&&hardware_->SampledTexturesSupported()&&rayParameters_.directTextureSampling&&active.size()<=1024;
#endif
        const int fixed=rayParameters_.textureResolution>0?std::clamp(rayParameters_.textureResolution,1,1024):0;
        const int maximumSize=direct?(fixed?fixed:1024):std::min(fixed?fixed:1024,RayTextureBudget::maximumSize(dimensions,textureTableLimit_-staticTexels_-records-reserve));
        // New/edited terrain weights append stable texture/material records; they do not invalidate every BLAS.
        bool stale=maximumSize!=textureMaximumSize_||direct!=sampledTexturesActive_;sampledTexturesActive_=direct;
        textureMaximumSize_=maximumSize;
        std::size_t pending=0;
        for(const auto& [id,texture]:active)if(!textureOffsets_.contains(id))pending+=direct?1:RayTextureBudget::packedSize(texture->width(),texture->height(),maximumSize);
        // Reclaim retired texture data before inserting replacements into a full table.
        stale|=pending>0&&texels_.size()+pending+records>textureTableLimit_-reserve;
        stale|=materials_.size()>std::max(std::size_t(128),entries.size()*4);
        // Compact retired records only after substantial churn, not on a texture edit.
        stale|=RayTextureBudget::compactTextures(textureOffsets_.size(),active.size(),sampledTextures_.size(),pending,direct);
        if(stale)resetMaterialCache();
    }
    // Each task owns one mesh's CPU cache and all of its material variants.
    // Terrain callbacks only sample CPU height data; OpenGL uploads remain on the render thread.
    void refitTerrain(const std::vector<Entry>& entries){
        struct Task {const Mesh* mesh;std::vector<Geometry*> variants;std::exception_ptr error;};
        std::set<const Mesh*> visited;std::vector<Task> tasks;
        for(const auto& entry:entries){const auto* mesh=entry.mesh;
            if(!mesh->terrainDraw()||!visited.insert(mesh).second)continue;
            Task task{mesh};const auto address=reinterpret_cast<std::uintptr_t>(mesh);
            for(auto it=geometry_.lower_bound({address,0});it!=geometry_.end()&&it->first.first==address;++it){auto& g=it->second;
                if(g.revision==mesh->geometryRevision()&&g.cpuPose!=mesh->poseRevision()&&g.pose!=mesh->poseRevision()&&!g.nodes.empty()&&!g.gpuSoft)task.variants.push_back(&g);
            }
            if(!task.variants.empty())tasks.push_back(std::move(task));
        }
        const auto run=[&](Task& task){try{for(auto* g:task.variants)refitCpuPose(*g,*task.mesh);}catch(...){task.error=std::current_exception();}};
        if(tasks.size()>=8)std::for_each(std::execution::par,tasks.begin(),tasks.end(),run);
        else for(auto& task:tasks)run(task);
        for(const auto& task:tasks)if(task.error)std::rethrow_exception(task.error);
    }
    std::map<const Mesh*,std::vector<float>> prepareNewTerrain(const std::vector<Entry>& entries){
        struct Task {const Mesh* mesh;std::vector<float> angles;std::exception_ptr error;};
        std::map<const Mesh*,std::vector<float>> result;
        if(!hardwareSelected_)return result;
        std::set<const Mesh*> visited;std::vector<Task> tasks;
        for(const auto& entry:entries){
            const auto* mesh=entry.mesh;
            if(!mesh->terrainDraw()||!visited.insert(mesh).second)continue;
            const auto address=reinterpret_cast<std::uintptr_t>(mesh),revision=rayTerrainTopologyRevision(*mesh);
            bool cached=false;
            for(auto it=geometry_.lower_bound({address,0});it!=geometry_.end()&&it->first.first==address;++it)
                if(it->second.gpuTerrain&&it->second.revision==revision&&!it->second.nodes.empty()){cached=true;break;}
            if(cached||terrainGeometryCache_.containsMatching([&](const auto& key,std::uint64_t version){return key.first==address&&version==revision;}))continue;
            tasks.push_back({mesh});
        }
        // Each task owns one mesh's CPU cache. Terrain callbacks read immutable
        // height data and never upload OpenGL resources. Publish only after join.
        const auto run=[](Task& task){try{
            task.angles=consistentNormalAngles(task.mesh->vertices(),task.mesh->indices());
        }catch(...){task.error=std::current_exception();}};
        if(tasks.size()>=4)std::for_each(std::execution::par,tasks.begin(),tasks.end(),run);
        else for(auto& task:tasks)run(task);
        for(auto& task:tasks){
            if(task.error)std::rethrow_exception(task.error);
            result.emplace(task.mesh,std::move(task.angles));
        }
        return result;
    }
    void update(const std::vector<Entry>& entries){
        terrainGeometryCache_.nextFrame();
        auto preparedTerrain=prepareNewTerrain(entries);
        if(!hardwareSelected_)refitTerrain(entries);
        bool dirty=false,layoutDirty=triangles_.empty();gpuPoseChanged_=false;changedRoots_.clear();std::vector<std::pair<std::uintptr_t,int>> keys;
        // Repeated instances can reference the same material and geometry.
        // These caches live only for this update, so edits and animation always
        // get checked again on the next frame.
        std::map<std::tuple<const MaterialSettings*,std::uint64_t,std::size_t>,int> frameMaterials;std::size_t fallbackIdentity=0;
        std::map<decltype(keys)::value_type,std::pair<const Mesh*,const MaterialSettings*>,KeyLess> verifiedGeometry;
        for(const auto& e:entries){const auto& m=*e.settings;const auto& mapping=m.mappings[0];
            auto maps=e.maps;if(!maps[0])maps[0]=e.baseTexture;
            // Preview callers without an owner still keep independently editable records.
            const auto* terrain=e.mesh->terrainDraw();
            const auto fallback=terrain?std::size_t(terrain->resource):e.owner?0:++fallbackIdentity;
            const auto materialKey=std::tuple{e.settings,e.owner,fallback};auto cachedMaterial=frameMaterials.find(materialKey);
            const int materialOffset=cachedMaterial!=frameMaterials.end()?cachedMaterial->second:frameMaterials.emplace(materialKey,material(e,maps,fallback)).first->second;
            auto key=std::pair{reinterpret_cast<std::uintptr_t>(e.mesh),materialOffset};keys.push_back(key);
            const auto identity=std::pair{e.mesh,e.settings};
            if(auto checked=verifiedGeometry.find(key);checked!=verifiedGeometry.end()&&checked->second==identity)continue;
            verifiedGeometry.insert_or_assign(key,identity);auto& g=geometry_[key];
            const bool gpuTerrain=hardwareSelected_&&e.mesh->terrainDraw();
            const bool gpuSoft=e.mesh->gpuDeformed()&&(hardwareSelected_||GpuCompute::supported());
            const auto geometryRevision=gpuTerrain?rayTerrainTopologyRevision(*e.mesh):gpuSoft?e.mesh->gpuTopologyRevision():e.mesh->geometryRevision();
            if(gpuTerrain&&!g.revision)if(auto cached=terrainGeometryCache_.take(key,geometryRevision)){
                g=std::move(*cached);g.packedDirty=true;dirty=layoutDirty=true;
                // Vertex color/legacy surface values are baked into packed data.
                if(g.color!=e.color||g.metal!=e.metallic||g.rough!=e.roughness)g.revision=0;
            }
            if(gpuSoft&&g.gpuSoft&&g.revision==geometryRevision&&!g.nodes.empty()){
                const bool moved=g.pose!=e.mesh->geometryRevision();g.pose=e.mesh->geometryRevision();
                const auto [low,high]=e.mesh->worldBounds(glm::mat4(1));g.bounds.low=low;g.bounds.high=high;
                g.gpuPose=true;g.material=m;g.emissiveTriangles.clear();
                if(glm::dot(linear(m.emissiveColor)*m.emissiveStrength,glm::vec3(.2126f,.7152f,.0722f))>0)for(uint32_t t=0;t<g.packed.size()/16;++t)g.emissiveTriangles.push_back(t);
                gpuPoseChanged_|=moved;continue;
            }
            if(g.gpuTerrain!=gpuTerrain)g.revision=0;
            if(gpuTerrain&&g.revision==geometryRevision&&!g.nodes.empty()){
                gpuPoseChanged_|=g.pose!=rayTerrainPoseRevision(*e.mesh);g.pose=rayTerrainPoseRevision(*e.mesh);g.gpuPose=true;
                const auto [low,high]=e.mesh->worldBounds(glm::mat4(1));g.bounds.low=low;g.bounds.high=high;
                if(!g.material.renderEquivalent(m)){g.material=m;g.emissiveTriangles.clear();if(glm::dot(linear(m.emissiveColor)*m.emissiveStrength,glm::vec3(.2126f,.7152f,.0722f))>0)for(uint32_t t=0;t<g.packed.size()/16;++t)g.emissiveTriangles.push_back(t);}
                continue;
            }
            if(g.gpuSoft!=gpuSoft)g.revision=0; // Backend/emission changes need fresh CPU or GPU geometry.
            if(g.revision==geometryRevision&&g.pose==e.mesh->poseRevision()&&(!g.gpuPose
#if defined(ENGINE_VULKAN_RT)
                ||hardwareSelected_
#endif
                )){
                // Editable values live in a stable material record, not in the BVH key.
                if(!g.material.renderEquivalent(m)){
                    const auto emission=linear(m.emissiveColor)*m.emissiveStrength;
                    const bool emits=glm::dot(emission,glm::vec3(.2126f,.7152f,.0722f))>0.f;
                    if(emits!=!g.emissiveTriangles.empty()){
                        g.emissiveTriangles.clear();
                        if(emits)for(uint32_t triangle=0;triangle<g.packed.size()/16;++triangle)g.emissiveTriangles.push_back(triangle);
                    }
                    g.material=m;
                }
                continue;
            }
#if defined(ENGINE_VULKAN_RT)
            if(hardwareSelected_&&hardware_&&g.revision==geometryRevision&&!g.nodes.empty()&&!e.mesh->jointPalette().empty()){
                const auto palette=e.mesh->jointPalette();
                if(g.boneBounds.size()!=palette.size()){
                    g.boneBounds.assign(palette.size(),Bounds{});
                    for(const auto& v:e.mesh->vertices())for(int j=0;j<4;++j)if(v.weights[j]>0&&v.joints[j]>=0&&std::size_t(v.joints[j])<palette.size())g.boneBounds[std::size_t(v.joints[j])].add(v.position);
                }
                g.bounds={};
                for(std::size_t b=0;b<palette.size();++b){const auto& box=g.boneBounds[b];if(box.low.x>box.high.x)continue;for(int c=0;c<8;++c)g.bounds.add(glm::vec3(palette[b]*glm::vec4(c&1?box.high.x:box.low.x,c&2?box.high.y:box.low.y,c&4?box.high.z:box.low.z,1)));}
                g.pose=e.mesh->poseRevision();gpuPoseChanged_=true;g.gpuPose=true;g.material=m;g.emissiveTriangles.clear();
                if(glm::dot(linear(m.emissiveColor)*m.emissiveStrength,glm::vec3(.2126f,.7152f,.0722f))>0.f)for(uint32_t t=0;t<g.packed.size()/16;++t)g.emissiveTriangles.push_back(t);
                continue;
            }
#endif
            if(g.revision==geometryRevision&&!g.nodes.empty()){
                // Skin deformation preserves triangle order and BVH topology.
                // Refit positions/normals and leaf bounds instead of sorting again.
                if(g.cpuPose!=e.mesh->poseRevision())refitCpuPose(g,*e.mesh);
                g.pose=e.mesh->poseRevision();g.gpuPose=false;g.material=m;g.emissiveTriangles.clear();
                if(glm::dot(linear(m.emissiveColor)*m.emissiveStrength,glm::vec3(.2126f,.7152f,.0722f))>0.f)for(uint32_t t=0;t<g.packed.size()/16;++t)g.emissiveTriangles.push_back(t);
                dirty=true;g.packedDirty=true;continue;
            }
            const auto previousNodes=g.nodes.size(),previousPacked=g.packed.size();
            dirty=true;layoutDirty|=g.revision==0;g.packedDirty=true;g.revision=geometryRevision;g.terrainIdentity=gpuTerrain?++nextTerrainIdentity_:0;g.pose=e.mesh->poseRevision();g.color=e.color;g.metal=e.metallic;g.rough=e.roughness;g.material=m;g.gpuPose=false;g.gpuSoft=gpuSoft;g.gpuTerrain=gpuTerrain;g.cpuPose=UINT64_MAX;g.boneBounds.clear();g.bounds={};g.triangles.clear();
            auto vertices=gpuSoft?e.mesh->topologyVertices():e.mesh->vertices();auto indices=e.mesh->indices();auto palette=e.mesh->jointPalette();std::vector<Vertex> posed(vertices.begin(),vertices.end());
            bool cpuSkin=true;
#if defined(ENGINE_VULKAN_RT)
            cpuSkin=!hardwareSelected_;
#endif
            if(cpuSkin&&!palette.empty())for(auto& v:posed){glm::mat4 skin{0};for(int j=0;j<4;++j)if(v.weights[j]>0&&std::size_t(v.joints[j])<palette.size())skin+=palette[std::size_t(v.joints[j])]*v.weights[j];v.position=glm::vec3(skin*glm::vec4(v.position,1));v.normal=glm::normalize(glm::transpose(glm::inverse(glm::mat3(skin)))*v.normal);}
            const auto prepared=preparedTerrain.find(e.mesh);
            // Material variants may share a mesh, so keep the prepared angles alive.
            const auto normalAngles=prepared!=preparedTerrain.end()?prepared->second:
                palette.empty()?consistentNormalAngles(posed,indices):std::vector<float>(posed.size(),0.f);
            const int textureOffset=texture(e.baseTexture,mapping);
            const auto uv=[&](const Vertex& v){auto value=mapping.uv==1?v.texCoord1:mapping.uv==2?v.texCoord2:v.texCoord;value*=m.tiling*mapping.scale;float c=std::cos(mapping.rotation),sn=std::sin(mapping.rotation);return glm::vec2(c*value.x-sn*value.y,sn*value.x+c*value.y)+mapping.offset;};
            auto count=indices.empty()?posed.size():indices.size();for(std::size_t i=0;i<count;i+=3){Triangle t{};for(int j=0;j<3;++j){const auto& v=posed[indices.empty()?i+j:indices[i+j]];t[j]=glm::vec4(v.position,j==0?e.metallic:j==1?e.roughness:0);t[j+3]=glm::vec4(v.normal,0);g.bounds.add(v.position);auto coord=uv(v);if(j==0){t[7].x=coord.x;t[7].y=coord.y;}else if(j==1){t[7].z=coord.x;t[7].w=coord.y;}else{t[8].x=coord.x;t[8].y=coord.y;}}for(int j=0;j<3;++j){const auto& v=posed[indices.empty()?i+j:indices[i+j]];const auto c=glm::clamp(glm::vec3(v.color),glm::vec3(0),glm::vec3(1));const auto rgb=std::uint32_t(std::round(c.x*255))|(std::uint32_t(std::round(c.y*255))<<8)|(std::uint32_t(std::round(c.z*255))<<16);t[j+2].w=float(rgb);}t[6]=glm::vec4(linear(e.color),float(textureOffset));t[8].z=m.unlit?1.f:0.f;t[8].w=mapping.magFilter==GL_NEAREST?0.f:1.f;t[9]=glm::vec4(linear(m.emissiveColor)*m.emissiveStrength,m.diffuse);t[9].w=float(materialOffset);
                for(int j=0;j<3;++j){const auto& vertex=posed[indices.empty()?i+j:indices[i+j]];const std::array<glm::vec2,3> coords{vertex.texCoord,vertex.texCoord1,vertex.texCoord2};for(int uv=0;uv<3;++uv){int component=(uv*3+j)*2;int record=10+component/4;int channel=component%4;t[record][channel]=coords[uv].x;t[record][channel+1]=coords[uv].y;}}
                t[14].z=posed[indices.empty()?i:indices[i]].color.a;t[14].w=posed[indices.empty()?i+1:indices[i+1]].color.a;t[15].w=posed[indices.empty()?i+2:indices[i+2]].color.a;
                for(int j=0;j<3;++j)t[15][j]=normalAngles[indices.empty()?i+j:indices[i+j]]; // spare xyz, alpha stays in w
                g.triangles.push_back(t);}
            g.nodes.clear();g.triangleOrder.clear();
            if(gpuTerrain){
                // Vulkan traverses its BLAS, never this software BVH. Keep a single
                // range leaf for stable slot bookkeeping and preserve topology order.
                // Switching backends invalidates g.revision and builds a real BVH.
                g.nodes={glm::vec4(g.bounds.low,0),glm::vec4(g.bounds.high,float(g.triangles.size()))};
                g.triangleOrder.resize(g.triangles.size());
                std::iota(g.triangleOrder.begin(),g.triangleOrder.end(),0u);
                g.packed.resize(g.triangles.size()*16);
                for(std::size_t t=0;t<g.triangles.size();++t)
                    std::copy(g.triangles[t].begin(),g.triangles[t].end(),g.packed.begin()+t*16);
            }else{
                std::vector<Bounds> boxes;for(const auto& t:g.triangles){Bounds b;for(int j=0;j<3;++j)b.add(glm::vec3(t[j]));boxes.push_back(b);}
                std::vector<int> order(boxes.size());std::iota(order.begin(),order.end(),0);
                std::vector<glm::vec4> saved;saved.swap(triangles_);build(g.nodes,order,boxes,0,int(order.size()),false,&g.triangles,&g.triangleOrder);g.packed.swap(triangles_);triangles_.swap(saved);
            }
            // Cache emissive triangle indices with geometry/material revisions.
            // Rigid motion only changes their world-space area and centroid.
            g.emissiveTriangles.clear();
            for(uint32_t triangle=0;triangle<g.packed.size()/16;++triangle){
                const int material=int(g.packed[triangle*16+9].w);
                const auto emission=glm::uintBitsToFloat(texels_[material+11]);
                const double power=double(glm::dot(glm::vec3(emission),glm::vec3(.2126f,.7152f,.0722f)));
                if(std::isfinite(power)&&power>0)g.emissiveTriangles.push_back(triangle);
            }
#if defined(ENGINE_VULKAN_RT)
            if(hardwareSelected_&&!palette.empty()){
                g.boneBounds.assign(palette.size(),Bounds{});for(const auto& v:vertices)for(int j=0;j<4;++j)if(v.weights[j]>0&&v.joints[j]>=0&&std::size_t(v.joints[j])<palette.size())g.boneBounds[std::size_t(v.joints[j])].add(v.position);
                g.bounds={};for(std::size_t b=0;b<palette.size();++b){const auto& box=g.boneBounds[b];if(box.low.x>box.high.x)continue;for(int c=0;c<8;++c)g.bounds.add(glm::vec3(palette[b]*glm::vec4(c&1?box.high.x:box.low.x,c&2?box.high.y:box.low.y,c&4?box.high.z:box.low.z,1)));}gpuPoseChanged_=true;g.gpuPose=true;
            }
#endif
            if(gpuSoft){const auto [low,high]=e.mesh->worldBounds(glm::mat4(1));g.bounds.low=low;g.bounds.high=high;g.pose=e.mesh->geometryRevision();g.gpuPose=true;gpuPoseChanged_=true;}
            if(gpuTerrain){g.pose=rayTerrainPoseRevision(*e.mesh);const auto [low,high]=e.mesh->worldBounds(glm::mat4(1));g.bounds.low=low;g.bounds.high=high;g.gpuPose=true;gpuPoseChanged_=true;g.cpuPose=e.mesh->poseRevision();}
            layoutDirty|=previousNodes!=g.nodes.size()||previousPacked!=g.packed.size();
            std::vector<Triangle>().swap(g.triangles);

        }
        for(auto it=geometry_.begin();it!=geometry_.end();)if(std::find(keys.begin(),keys.end(),it->first)==keys.end()){
            auto& g=it->second;ranges_.erase(g.root);nodeSlots_.release(uint32_t(g.root),g.nodeCapacity);triangleSlots_.release(g.firstTriangle,g.triangleCapacity);
            if(g.gpuTerrain){
                const auto bytes=sizeof(Geometry)+g.nodes.capacity()*sizeof(glm::vec4)+g.packed.capacity()*sizeof(glm::vec4)+g.triangles.capacity()*sizeof(Triangle)+g.triangleOrder.capacity()*sizeof(uint32_t)+g.emissiveTriangles.capacity()*sizeof(uint32_t)+g.boneBounds.capacity()*sizeof(Bounds);
                const auto revision=g.revision;g.root=0;g.firstTriangle=g.nodeCapacity=g.triangleCapacity=0;
                terrainGeometryCache_.put(it->first,revision,std::move(g),bytes);
            }
            it=geometry_.erase(it);dirty=true;layoutDirty=true;
        }else ++it;
        if(layoutDirty)resetLightingHistory(true);
        const auto previousNodeSize=nodes_.size(),previousTriangleSize=triangles_.size();
        for(auto& [key,g]:geometry_)if(g.packedDirty){
            const auto nodeCount=uint32_t(g.nodes.size()/2),triangleCount=uint32_t(g.packed.size()/16);
            if(g.nodeCapacity<nodeCount){if(g.nodeCapacity)ranges_.erase(g.root);nodeSlots_.release(uint32_t(g.root),g.nodeCapacity);g.root=int(nodeSlots_.allocate(nodeCount));g.nodeCapacity=nodeCount;}
            if(g.triangleCapacity<triangleCount){triangleSlots_.release(g.firstTriangle,g.triangleCapacity);g.firstTriangle=triangleSlots_.allocate(triangleCount);g.triangleCapacity=triangleCount;}
            nodes_.resize(std::max(nodes_.size(),(std::size_t(g.root)+nodeCount)*2));
            triangles_.resize(std::max(triangles_.size(),(std::size_t(g.firstTriangle)+triangleCount)*16));
            for(std::size_t n=0;n<g.nodes.size();n+=2){auto low=g.nodes[n],high=g.nodes[n+1];if(high.w<0){low.w+=float(g.root);high.w-=float(g.root);}else low.w+=float(g.firstTriangle);nodes_[std::size_t(g.root)*2+n]=low;nodes_[std::size_t(g.root)*2+n+1]=high;}
            std::copy(g.packed.begin(),g.packed.end(),triangles_.begin()+std::size_t(g.firstTriangle)*16);
            ranges_[g.root]={g.firstTriangle,triangleCount};changedRoots_.push_back(g.root);g.packedDirty=false;
        }
        if(dirty){
            if(hardwareSelected_||softwareGeometryDirty_||nodes_.size()!=previousNodeSize||triangles_.size()!=previousTriangleSize)softwareGeometryDirty_=true;
            else for(const auto& [key,g]:geometry_)if(std::find(changedRoots_.begin(),changedRoots_.end(),g.root)!=changedRoots_.end()){
                gl::BindBuffer(0x8C2A,buffers_[0]);gl::BufferSubData(0x8C2A,std::size_t(g.root)*2*sizeof(glm::vec4),g.nodes.size()*sizeof(glm::vec4),nodes_.data()+std::size_t(g.root)*2);
                gl::BindBuffer(0x8C2A,buffers_[1]);gl::BufferSubData(0x8C2A,std::size_t(g.firstTriangle)*16*sizeof(glm::vec4),g.packed.size()*sizeof(glm::vec4),triangles_.data()+std::size_t(g.firstTriangle)*16);
            }
            geometryDirty_=true;
        }
        softwareInstancesDirty_|=dirty||layoutDirty||instanceCache_.size()!=entries.size();
        bool contactBoundsDirty=dirty||layoutDirty||instanceCache_.size()!=entries.size();
        instanceCache_.resize(entries.size());instances_.resize(entries.size()*10);
        for(std::size_t i=0;i<entries.size();++i){
            const auto& e=entries[i];const auto& g=geometry_.at(keys[i]);auto& cached=instanceCache_[i];
            const bool transformChanged=cached.root<0||cached.matrix!=e.matrix;
            const bool boundsChanged=transformChanged||cached.local.low!=g.bounds.low||cached.local.high!=g.bounds.high;
            const float identityShadow=unitShadowTransmission(e)?1.f:0.f;
            if(transformChanged||cached.root!=g.root||cached.classic!=e.classicSurface||instances_[i*10+9].w!=identityShadow){
                auto inv=transformChanged?glm::inverse(e.matrix):glm::mat4(instances_[i*10],instances_[i*10+1],instances_[i*10+2],instances_[i*10+3]);
                for(int j=0;j<4;++j){instances_[i*10+j]=inv[j];instances_[i*10+5+j]=e.matrix[j];}
                contactBoundsDirty=true;
                instances_[i*10+4]=glm::vec4(1,0,0,float(g.root));instances_[i*10+9]=glm::vec4(e.classicSurface,0,identityShadow);
                softwareInstancesDirty_=true;
            }
            if(boundsChanged){contactBoundsDirty=true;cached.world={};for(int c=0;c<8;++c)cached.world.add(glm::vec3(e.matrix*glm::vec4(c&1?g.bounds.high.x:g.bounds.low.x,c&2?g.bounds.high.y:g.bounds.low.y,c&4?g.bounds.high.z:g.bounds.low.z,1)));softwareInstancesDirty_=true;}
            glm::vec2 planeRecord(0);
            if(e.settings&&!e.settings->unlit&&e.settings->alphaMode==0&&e.settings->transmission>=.999f&&e.metallic<=.001f&&e.roughness<=.12f&&e.settings->clearcoat<=.001f&&e.settings->volumeScatter<=.001f&&!g.gpuPose){
                bool textured=false;for(const auto* texture:e.maps)textured|=texture!=nullptr;for(const auto& image:e.settings->images)textured|=bool(image);textured|=e.baseTexture!=nullptr;
                if(!textured){
                    const auto key=std::make_pair(e.mesh,g.revision);auto found=hdrPlanes_.find(key);
                    if(found==hdrPlanes_.end()){
                        const auto& planes=hdrRecognition_.get(e.mesh,g.revision,[&]{return hdrConvexPlanes(g.packed);});glm::vec2 record(0);
                        if(!planes.empty()&&texels_.size()+planes.size()*2+g.packed.size()/16<textureTableLimit_){record=glm::vec2(float(planes.size()),float(texels_.size()));for(auto plane:planes)appendFloat(plane);const auto facets=convexFacetTriangles(g.packed,planes);if(facets.empty()){for(std::size_t facet=0;facet<planes.size();++facet)appendFloat(glm::vec4(-1,0,0,0));}else for(auto facet:facets)appendFloat(facet);}
                        found=hdrPlanes_.emplace(key,record).first;
                    }
                    planeRecord=found->second;
                }
            }
            if(instances_[i*10+4].y!=planeRecord.x||instances_[i*10+4].z!=planeRecord.y){instances_[i*10+4].y=planeRecord.x;instances_[i*10+4].z=planeRecord.y;softwareInstancesDirty_=true;}
            cached.matrix=e.matrix;cached.classic=e.classicSurface;cached.root=g.root;cached.local=g.bounds;
        }
        if(contactBoundsDirty){
            std::vector<RayContactBounds> bounds;bounds.reserve(instanceCache_.size());
            for(const auto& cached:instanceCache_)bounds.push_back({{cached.world.low.x,cached.world.low.y,cached.world.low.z},{cached.world.high.x,cached.world.high.y,cached.world.high.z}});
            const auto contacts=rayContactCandidates(bounds);
            for(std::size_t i=0;i<contacts.size();++i)instances_[i*10+4].x=contacts[i];
            softwareInstancesDirty_=true;
        }
    }
    // Vulkan consumes instance data directly. Build the software top-level BVH
    // only when that backend is actually used, including a mid-frame fallback.
    void updateSoftwareInstances(){
        if(!softwareInstancesDirty_)return;
        std::vector<Bounds> world;world.reserve(instanceCache_.size());for(const auto& cached:instanceCache_)world.push_back(cached.world);
        top_.clear();std::vector<int> order(world.size());std::iota(order.begin(),order.end(),0);build(top_,order,world,0,int(order.size()),true);
        upload(2,instances_);upload(3,top_);softwareInstancesDirty_=false;
    }
    int texture(const Texture* source,const MaterialMapping& mapping){
        if(!source)return -1;auto key=source->identity();if(auto it=textureOffsets_.find(key);it!=textureOffsets_.end())return it->second;
        int level=0,width=source->width(),height=source->height();while(width>textureMaximumSize_||height>textureMaximumSize_){++level;width=std::max(1,width/2);height=std::max(1,height/2);}
        const auto required=sampledTexturesActive_?1:RayTextureBudget::packedSize(width,height,textureMaximumSize_);
        if(texels_.size()+required>textureTableLimit_)throw std::runtime_error("Active ray texture table exceeds addressing limits");
        const int offset=static_cast<int>(texels_.size());
        GLint binding=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glBindTexture(GL_TEXTURE_2D,source->id());
        if(sampledTexturesActive_){
            RayTextureImage image;image.source=key;image.width=width;image.height=height;
            for(int w=width,h=height;;w=std::max(1,w/2),h=std::max(1,h/2)){std::vector<uint8_t> pixels(std::size_t(w)*h*4);glGetTexImage(GL_TEXTURE_2D,level++,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());image.mips.push_back(std::move(pixels));if(w==1&&h==1)break;}
            image.levels=int(image.mips.size());texels_.push_back(glm::uvec4(width,height,uint32_t(sampledTextures_.size()),uint32_t(image.levels)));sampledTextures_.push_back(std::move(image));sampledTexturesDirty_=true;
        }else while(true){
            std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width)*height*4);glGetTexImage(GL_TEXTURE_2D,level,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            texels_.push_back(glm::uvec4(width,height,mapping.wrapS,mapping.wrapT));
            for(std::size_t i=0;i<pixels.size()/4;i+=4){glm::uvec4 packed{0};for(int j=0;j<4&&i+j<pixels.size()/4;++j){auto p=(i+j)*4;packed[j]=std::uint32_t(pixels[p])|(std::uint32_t(pixels[p+1])<<8)|(std::uint32_t(pixels[p+2])<<16)|(std::uint32_t(pixels[p+3])<<24);}texels_.push_back(packed);}
            if(width==1&&height==1)break;++level;width=std::max(1,width/2);height=std::max(1,height/2);
        }
        glBindTexture(GL_TEXTURE_2D,binding);
        textureOffsets_[key]=offset;texturesDirty_=true;return offset;
    }
    // Addresses remain stable across numerical, mapping and texture edits.
    struct RayMaterial {MaterialSettings settings;std::array<const Texture*,materialMapCount> maps;int offset;const MaterialSettings* identity;std::uint64_t owner;std::size_t fallback;glm::vec3 color;float metal,rough;std::array<int,materialMapCount> curves;int terrain=-1;};
    std::vector<RayMaterial> materials_;
    static constexpr int materialRecordSize=12+materialMapCount*3+2;
    std::vector<std::pair<int,int>> materialUpdates_;bool materialDirty_=false;
    std::size_t staticTexels_=96,stbnOffset_=0;
    std::size_t environmentTexels_=96;bool environmentLoaded_=false,environmentDirty_=false,samplingEnvironmentDirty_=false;std::uint64_t environmentRevision_=0;
    void appendFloat(glm::vec4 value){texels_.push_back(glm::floatBitsToUint(value));texturesDirty_=true;}
    int material(const Entry& e,const std::array<const Texture*,materialMapCount>& maps,std::size_t fallback){
        const auto& m=*e.settings;const int terrain=terrainSurfaceMaterial(e);
        RayMaterial* existing=nullptr;
        for(auto& item:materials_)if(item.identity==&m&&item.owner==e.owner&&item.fallback==fallback){existing=&item;break;}
        if(existing&&existing->maps==maps&&existing->settings.renderEquivalent(m)&&existing->color==e.color&&existing->metal==e.metallic&&existing->rough==e.roughness&&existing->terrain==terrain)return existing->offset;
        std::array<int,materialMapCount> offsets{};for(std::size_t i=0;i<materialMapCount;++i)offsets[i]=texture(maps[i],m.mappings[i]);
        std::array<int,materialMapCount> curves{};curves.fill(-1);
        for(std::size_t i=0;i<materialMapCount;++i)if(const auto& a=m.mappings[i].animation;a&&!a->times.empty()){
            if(existing&&existing->settings.mappings[i].animation==a){curves[i]=existing->curves[i];continue;}
            curves[i]=int(texels_.size());appendFloat(glm::vec4(float(a->times.size()),a->times.back(),0,0));
            for(std::size_t j=0;j<a->times.size();++j)appendFloat(glm::vec4(a->times[j],a->values[j],0,0));
        }
        const int offset=existing?existing->offset:int(texels_.size());
        if(!existing){texels_.resize(texels_.size()+materialRecordSize);texturesDirty_=true;}
        int cursor=offset;const auto write=[&](glm::vec4 value){texels_[cursor++]=glm::floatBitsToUint(value);};
        write({m.clearcoat,m.clearcoatRoughness,m.clearcoatNormalScale,m.normalScale});
        write(glm::vec4(m.sheenColor,m.sheenRoughness));write(glm::vec4(m.specularColor,m.specularFactor));
        write({m.anisotropy,m.anisotropyRotation,m.iridescence,m.iridescenceIor});
        write({m.iridescenceThicknessMin,m.iridescenceThicknessMax,m.transmission,m.ior});
        write(glm::vec4(m.attenuationColor,m.attenuationDistance));
        write({m.thickness,m.dispersion,m.diffuseTransmission,m.retroreflection});
        write(glm::vec4(m.diffuseTransmissionColor,m.aoStrength));
        write({m.opacity,m.alphaCutoff,float(m.alphaMode),float(m.doubleSided)});
        write({m.volumeScatter,m.scatterAnisotropy,float(m.metallicChannel),float(m.roughnessChannel)});
        write(glm::vec4(m.multiscatterColor,float(m.unlit)));write(glm::vec4(linear(m.emissiveColor)*m.emissiveStrength,m.diffuse));
        for(std::size_t i=0;i<materialMapCount;++i){const auto& mapping=m.mappings[i];
            write({float(offsets[i]),float(mapping.uv),mapping.magFilter==GL_NEAREST?0.f:1.f,mapping.rotation});
            write(glm::vec4(mapping.scale*m.tiling,mapping.offset));write({float(curves[i]),i==0?m.ambient:0.f,float(mapping.wrapS),float(mapping.wrapT)});
        }
        write(glm::vec4(linear(e.color),e.metallic));write({e.roughness,float(terrain),0,0});
        if(existing){
            *existing={m,maps,offset,&m,e.owner,fallback,e.color,e.metallic,e.roughness,curves,terrain};
            materialUpdates_.emplace_back(offset,materialRecordSize);
            if(!materialDirty_)resetLightingHistory(false);
            materialDirty_=true;
        }else materials_.push_back({m,maps,offset,&m,e.owner,fallback,e.color,e.metallic,e.roughness,curves,terrain});
        return offset;
    }
    int readHdr(std::ifstream& stream,int width,int levels,int faces,int channels){
        const int offset=int(texels_.size());texels_.push_back(glm::uvec4(width,width,faces,levels));
        for(int level=0;level<levels;++level){const int size=std::max(1,width>>level);std::vector<float> data(size*size*channels);
            for(int face=0;face<faces;++face){stream.read(reinterpret_cast<char*>(data.data()),data.size()*sizeof(float));if(!stream)throw std::runtime_error("Truncated ray environment");
                for(int i=0;i<size*size;++i){glm::vec4 pixel{0,0,0,1};for(int c=0;c<channels;++c)pixel[c]=data[i*channels+c];appendFloat(pixel);}}
        }return offset;
    }
    void updateEnvironment(){
        if(environmentLoaded_)return;const auto folder=path_.parent_path()/"Environments";
        std::ifstream stream(folder/"kiara_1_dawn.ibl",std::ios::binary);std::array<uint32_t,6> header{};stream.read(reinterpret_cast<char*>(header.data()),sizeof(header));
        if(!stream||header[0]!=0x4c424945)throw std::runtime_error("Missing ray environment");
        texels_[0].y=readHdr(stream,32,1,6,3);texels_[0].z=readHdr(stream,128,8,6,3);texels_[0].w=readHdr(stream,128,1,1,2);
        std::ifstream sheen(folder/"kiara_1_dawn.sheen.ibl",std::ios::binary);std::array<uint32_t,5> sh{};sheen.read(reinterpret_cast<char*>(sh.data()),sizeof(sh));
        if(!sheen||sh[0]!=0x4c424953)throw std::runtime_error("Missing ray sheen environment");
        texels_[1].x=readHdr(sheen,64,7,6,3);texels_[1].y=readHdr(sheen,128,1,1,2);environmentTexels_=texels_.size();
        // Immutable packed RGBA8 samples share the existing texture buffer/SSBO.
        // Keep them outside the environment range so animated skies do not reupload them.
        constexpr std::size_t bytes=128u*128u*64u*4u;
        std::ifstream noise(path_.parent_path()/"Textures"/"STBN"/"stbn_vec2_128x128x64.rgba8.bin",std::ios::binary|std::ios::ate);
        if(noise&&noise.tellg()==std::streampos(bytes)){
            std::vector<glm::uvec4> packed(bytes/sizeof(glm::uvec4));noise.seekg(0);noise.read(reinterpret_cast<char*>(packed.data()),bytes);
            if(noise){stbnOffset_=texels_.size();texels_.insert(texels_.end(),packed.begin(),packed.end());}
        }
        if(!stbnOffset_)std::cerr<<"STBN asset missing or invalid; using pseudorandom sampling\n";
        staticTexels_=texels_.size();environmentLoaded_=true;
    }
    void resetLightingHistory(bool boundedMotion){
        const bool keepDenoiser=boundedMotion&&(historyValid_||denoiseHistoryValid_)&&rayParameters_.denoise;
        resetHistory();denoiseHistoryValid_=keepDenoiser;
        if(keepDenoiser)lightingRefreshFrames_=8;
    }
    bool cascadeGridValid_=false;glm::vec3 cascadeGridLow_{0},cascadeGridExtent_{1};
    bool neeGiActive_=false;
    std::size_t samplingOffset_=0,samplingCapacity_=0;bool samplingTableDirty_=false;
    std::vector<glm::vec4> samplingEmitterInstances_;
    bool gpuEmitters_=false;RaySoftGeometry softGeometry_;uint64_t softUploadEpoch_=0;
    void updateLightSampling(){
        gpuEmitters_=std::any_of(geometry_.begin(),geometry_.end(),[](const auto& item){return (item.second.gpuSoft||item.second.gpuTerrain)&&!item.second.emissiveTriangles.empty();});
        // A moving non-emitter changes visibility, not the source distribution.
        bool emittersChanged=false;
        if(sceneChanged_||geometryDirty_||gpuPoseChanged_||!samplingOffset_){
            std::set<int> roots;for(const auto& [key,g]:geometry_)if(!g.emissiveTriangles.empty())roots.insert(g.root);
            std::vector<glm::vec4> sources;
            for(std::size_t i=0;i<instances_.size()/10;++i)if(roots.contains(int(instances_[i*10+4].w))){sources.emplace_back(float(i),0,0,0);sources.insert(sources.end(),instances_.begin()+i*10,instances_.begin()+(i+1)*10);}
            emittersChanged=sources!=samplingEmitterInstances_;samplingEmitterInstances_=std::move(sources);
        }
        if(environmentDirty_&&samplingOffset_&&!emittersChanged&&!geometryDirty_&&!materialDirty_&&!texturesDirty_){
            const int environment=int(texels_[0].z);int envSize=int(texels_[environment].x),envBase=environment+1;while(envSize>16){envBase+=envSize*envSize*6;envSize/=2;}
            std::array<double,1536> weights{};double total=0;
            for(int f=0;f<6;++f)for(int y=0;y<16;++y)for(int x=0;x<16;++x){int i=f*256+y*16+x;auto c=glm::uintBitsToFloat(texels_[envBase+f*envSize*envSize+(y*envSize/16)*envSize+x*envSize/16]);double u=(x+.5)/8.-1,v=(y+.5)/8.-1;weights[i]=std::max(double(glm::dot(glm::vec3(c),glm::vec3(.2126f,.7152f,.0722f))),1e-8)/std::pow(1+u*u+v*v,1.5);total+=weights[i];}
            double sum=0;float previous=0;for(int i=0;i<1536;++i){sum+=weights[i];float cdf=i==1535?1.f:float(sum/total);texels_[samplingOffset_+i]=glm::floatBitsToUint(glm::vec4(cdf,cdf-previous,0,0));previous=cdf;}
            environmentSamplingAverage_=float(total/(64*4*3.141592653589793));samplingEnvironmentDirty_=true;
        }
        if(emittersChanged||geometryDirty_||(gpuPoseChanged_&&!gpuEmitters_)||materialDirty_||texturesDirty_||!samplingOffset_){
            std::vector<glm::vec4> payload(1537,glm::vec4(0));
            const int environment=int(texels_[0].z);int envSize=int(texels_[environment].x),envBase=environment+1;
            while(envSize>16){envBase+=envSize*envSize*6;envSize/=2;}
            double envSum=0;std::vector<double> environmentWeights(1536);
            for(int f=0;f<6;++f)for(int y=0;y<16;++y)for(int x=0;x<16;++x){
                const int i=f*256+y*16+x;const auto c=glm::uintBitsToFloat(texels_[envBase+f*envSize*envSize+(y*envSize/16)*envSize+x*envSize/16]);
                const double u=(x+.5)/8.-1,v=(y+.5)/8.-1;
                environmentWeights[i]=std::max(double(glm::dot(glm::vec3(c),glm::vec3(.2126f,.7152f,.0722f))),1e-8)/std::pow(1+u*u+v*v,1.5);
                envSum+=environmentWeights[i];
            }
            double sum=0;float previous=0;
            for(int i=0;i<1536;++i){sum+=environmentWeights[i];float cdf=i==1535?1.f:float(sum/envSum);payload[i]={cdf,cdf-previous,0,0};previous=cdf;}
            std::vector<double> emitterWeights;double emitterSum=0;glm::dvec3 center(0);
            for(std::size_t i=0;i<instances_.size()/10;++i){
                const auto range=ranges_.at(int(instances_[i*10+4].w));if(!range.second)continue;
                glm::mat4 model(instances_[i*10+5],instances_[i*10+6],instances_[i*10+7],instances_[i*10+8]);
                const int root=int(instances_[i*10+4].w);
                const auto geometry=std::find_if(geometry_.begin(),geometry_.end(),[root](const auto& pair){return pair.second.root==root;});
                if(geometry==geometry_.end())throw std::logic_error("Missing emissive sampling geometry");
                for(const uint32_t localTriangle:geometry->second.emissiveTriangles){
                    const uint32_t j=range.first+localTriangle;
                    const int m=int(triangles_[j*16+9].w);const auto emission=glm::uintBitsToFloat(texels_[m+11]);
                    double power=std::max(double(glm::dot(glm::vec3(emission),glm::vec3(.2126f,.7152f,.0722f))),0.);if(!std::isfinite(power)||power<=0)continue;
                    // GPU weights are rebuilt from the current triangles after deformation.
                    // Keep zero-area rows too: a collapsed emitter may expand next frame.
                    if(gpuEmitters_){emitterSum+=1;emitterWeights.push_back(1);payload.emplace_back(float(j),float(i),0,0);continue;}
                    const auto point=[&](int corner){glm::vec3 position(triangles_[j*16+corner]);
                        if(geometry->second.gpuPose){const auto* mesh=reinterpret_cast<const Mesh*>(geometry->first.first);const auto source=std::size_t(geometry->second.triangleOrder[localTriangle])*3+corner;const auto indices=mesh->indices();const auto& vertex=mesh->vertices()[indices.empty()?source:indices[source]];glm::mat4 skin(0);const auto palette=mesh->jointPalette();for(int k=0;k<4;++k)if(vertex.weights[k]>0&&std::size_t(vertex.joints[k])<palette.size())skin+=palette[std::size_t(vertex.joints[k])]*vertex.weights[k];position=glm::vec3(skin*glm::vec4(vertex.position,1));}
                        return glm::vec3(model*glm::vec4(position,1));};
                    auto a=point(0),b=point(1),c=point(2);
                    double weight=power*.5*double(glm::length(glm::cross(b-a,c-a)));if(!std::isfinite(weight)||weight<=1e-12)continue;
                    emitterSum+=weight;center+=glm::dvec3((a+b+c)/3.f)*weight;emitterWeights.push_back(weight);payload.emplace_back(float(j),float(i),0,0);
                }
            }
            if(emitterSum>0)center/=emitterSum;payload[1536]=glm::vec4(glm::vec3(center),float(emitterSum));
            sum=0;previous=0;for(std::size_t i=0;i<emitterWeights.size();++i){sum+=emitterWeights[i];float cdf=i+1==emitterWeights.size()?1.f:float(sum/emitterSum);payload[1537+i].z=cdf;payload[1537+i].w=cdf-previous;previous=cdf;}
            if(payload.size()>samplingCapacity_){
                samplingCapacity_=std::bit_ceil(payload.size());if(texels_.size()+samplingCapacity_>textureTableLimit_)throw std::runtime_error("Active light sampling table exceeds addressing limits");
                samplingOffset_=texels_.size();texels_.resize(texels_.size()+samplingCapacity_);texturesDirty_=true;
            }
            for(std::size_t i=0;i<payload.size();++i)texels_[samplingOffset_+i]=glm::floatBitsToUint(payload[i]);
            texels_[1].z=uint32_t(samplingOffset_+1537);texels_[1].w=uint32_t(emitterWeights.size());
            environmentSamplingAverage_=float(envSum/(64*4*3.141592653589793));samplingTableDirty_=true;
        }
        auto control=glm::uintBitsToFloat(texels_[3]);control.y=float(samplingOffset_);control.z=environmentSamplingAverage_;control.w=1;texels_[3]=glm::floatBitsToUint(control);
    }
    float environmentSamplingAverage_=0;
    std::unique_ptr<Shader> loadHdrShader(){
        std::ifstream base(path_/"RayTracing"/"Tracing"/"RayReflections.glsl"),extension(path_/"RayTracing"/"Tracing"/"RayHdrTransmission.glsl");
        if(!base||!extension)throw std::runtime_error("Missing HDR transmission shader");
        std::ostringstream a,b;a<<base.rdbuf();b<<extension.rdbuf();auto source=a.str();
        const std::string marker="// Weighted reservoir resampling adapted from RobotTraining_Physx.";
        source.insert(source.find(marker),b.str()+"\n");
        const std::string oldCall="value+=smoothGlass?traceGlassTransmission(";
        source.replace(source.find(oldCall),oldCall.size(),"value+=traceHdrTransmission(");
        const std::string tail="):tracePath(GlassRayOrigin(position.xyz,geometric,ray),ray,footprint,surface.front?ior:1.0,absorption,absorptionDistance,channel,false,true);";
        source.replace(source.find(tail),tail.size(),");");
        auto shader=std::make_unique<Shader>();shader->loadSource(source,{"Transmission"},"HDR transmission");return shader;
    }
    std::unique_ptr<Shader> loadGIShader(std::initializer_list<std::string> passes){
        std::ifstream base(path_/"RayTracing"/"GI"/"RayProbeGI.glsl"),sampling(path_/"RayTracing"/"GI"/"RayLightSampling.glsl");
        if(!base||!sampling)throw std::runtime_error("Missing GI light sampling shader");std::ostringstream source;source<<"#define ENABLE_NEE_GI 1\n"<<base.rdbuf()<<'\n'<<sampling.rdbuf();
        auto shader=std::make_unique<Shader>();shader->loadSource(source.str(),passes,"GI light sampling");return shader;
    }
    void updateLights(const std::vector<PunctualLightData>& lights,float environmentStrength,float angularDiameter){
        const bool soft=angularDiameter>0||std::any_of(lights.begin(),lights.end(),[](const auto& light){return light.radius>0;});if(soft!=softShadows_||angularDiameter!=previousAngularDiameter_)resetHistory();softShadows_=soft;previousAngularDiameter_=angularDiameter;texels_[3]=glm::floatBitsToUint(glm::vec4(std::tan(glm::radians(angularDiameter*.5f)),0,0,0));
        const auto previousCount=texels_[0].x;std::array<glm::uvec4,64> previousLights{};std::copy_n(texels_.begin()+4,64,previousLights.begin());
        texels_[0].x=uint32_t(std::min(lights.size(),std::size_t(16)));
        texels_[2]=glm::floatBitsToUint(glm::vec4(environmentStrength,float(sampledTexturesActive_),MaterialTextures::animationSeconds(),float(softShadows_)));
        for(std::size_t i=0;i<texels_[0].x;++i){const auto& l=lights[i];const int index=4+int(i)*4;
            texels_[index]=glm::floatBitsToUint(glm::vec4(l.position,l.range));texels_[index+1]=glm::floatBitsToUint(glm::vec4(l.color,l.intensity));
            texels_[index+2]=glm::floatBitsToUint(glm::vec4(l.direction,l.outerCos));texels_[index+3]=glm::floatBitsToUint(glm::vec4(l.innerCos,float(l.type),l.radius,0));
        }
        if(previousCount!=texels_[0].x||!std::equal(previousLights.begin(),previousLights.begin()+texels_[0].x*4,texels_.begin()+4)){
            // Only bounded rigid light motion may retain denoiser history.
            // Raw reservoirs/probes/world cache always reject previous lighting.
            bool boundedMotion=previousCount==texels_[0].x;
            for(std::size_t i=0;i<texels_[0].x&&boundedMotion;++i){
                const auto offset=i*4;const auto oldPosition=glm::uintBitsToFloat(previousLights[offset]);
                const auto newPosition=glm::uintBitsToFloat(texels_[4+offset]);
                const auto oldDirection=glm::uintBitsToFloat(previousLights[offset+2]);
                const auto newDirection=glm::uintBitsToFloat(texels_[6+offset]);
                boundedMotion=oldPosition.w==newPosition.w&&oldDirection.w==newDirection.w
                    &&previousLights[offset+1]==texels_[5+offset]&&previousLights[offset+3]==texels_[7+offset]
                    &&glm::distance(glm::vec3(oldPosition),glm::vec3(newPosition))<=.25f
                    &&glm::distance(glm::vec3(oldDirection),glm::vec3(newDirection))<=.1f;
            }
            // Do not blend a previous light position's quantized shadow mask.
            shadowValid_=false;
            resetLightingHistory(boundedMotion);nrdLightingFrames_=8;
        }
    }

    void uploadTextures(){GLint maximum=0;glGetIntegerv(0x8C2B,&maximum);if(texels_.size()>std::size_t(maximum))throw std::runtime_error("Ray textures exceed buffer limits");gl::BindBuffer(0x8C2A,buffers_[4]);gl::BufferData(0x8C2A,texels_.size()*sizeof(glm::uvec4),texels_.data(),gl::StaticDraw);gl::ActiveTexture(gl::Texture0+4);glBindTexture(0x8C2A,bufferTextures_[4]);gl::TexBuffer(0x8C2A,0x8D70,buffers_[4]);}
    bool sampledTexturesActive_=false,sampledTexturesDirty_=true;std::vector<RayTextureImage> sampledTextures_;
    int textureMaximumSize_=1024;std::size_t textureTableLimit_=RayTextureBudget::addressLimit;
    std::vector<glm::uvec4> texels_=std::vector<glm::uvec4>(96,glm::uvec4(0));std::map<std::uint64_t,int> textureOffsets_;bool texturesDirty_=true;
    struct KeyLess{bool operator()(const std::pair<std::uintptr_t,int>& a,const std::pair<std::uintptr_t,int>& b)const{return a<b;}};
    bool temporalReset_=true;
    bool nrdDiffuseActive_=false,nrdSpecularActive_=false,nrdTransmissionActive_=false,nrdCameraValid_=false;std::string nrdError_;glm::mat4 nrdView_{1},nrdProjection_{1};glm::vec2 nrdJitter_{0};std::span<const glm::vec4> motionRecords_{};
    GLuint motionTexture_=0;int motionCount_=0;
    std::string hardwareError_;bool noGeometry_=false;
    float photonSunBlend_=0.f,photonMaxDistance_=1.5f;std::filesystem::path path_;    bool transmissionActive_=false,classicActive_=false;
    RayTracingDiagnostics diagnostics_;
    bool hardwareSelected_=false;
    RayTracingSettings rayParameters_{};glm::vec2 displaySize_{1};
    bool softShadows_=false,shadowValid_=false,shadowSceneCompatible_=false;float previousAngularDiameter_=-1;int shadowWidth_=0,shadowHeight_=0;std::array<GLuint,2> shadowHistory_{},shadowFilter_{};std::unique_ptr<Shader> shadowTrace_,shadowDenoise_;
    std::unique_ptr<Shader> probeDebugShader_;
    std::unique_ptr<Shader> shader_,basicShader_,classicShader_,indirectShader_,basicIndirectShader_,classicIndirectShader_;Shader denoise_;std::array<GLuint,5> buffers_{},bufferTextures_{};GLuint framebuffer_=0,depth_=0,vao_=0,softwareImage_=0,image_=0;int width_=0,height_=0,softwareLayers_=0;bool ready_=false,geometryDirty_=true,softwareGeometryDirty_=true,softwareAllocated_=false,reflectionAllocated_=false;
    std::array<GLuint,7> reflectionTargets_{};std::array<GLuint,2> filterImages_{},historyImages_{};int denoiseSignals_=0,denoiseWidth_=0,denoiseHeight_=0;int currentBank_=0;glm::mat4 previousVP_{1};glm::vec3 previousSun_{0},previousRadiance_{0};float previousEnvironmentStrength_=-1;int frameIndex_=0,historyFrames_=0;bool denoiseHistoryValid_=false;int lightingRefreshFrames_=0,nrdLightingFrames_=0;bool historyValid_=false,sceneChanged_=false;std::size_t previousPose_=0,probeLodSignature_=0;RayProbeUpdates probeUpdates_;std::uint32_t worldEpoch_=1;
    std::unique_ptr<Shader> hdrShader_;
    HdrConvexGeometryCache hdrRecognition_;
    bool sampleHdr_=false;std::map<std::pair<const Mesh*,std::uint64_t>,glm::vec2> hdrPlanes_;
    std::vector<InstanceCache> instanceCache_;bool softwareInstancesDirty_=true;
    std::map<std::pair<std::uintptr_t,int>,Geometry,KeyLess> geometry_;RayGeometryCache<std::pair<std::uintptr_t,int>,Geometry,KeyLess> terrainGeometryCache_;uint64_t nextTerrainIdentity_=0;bool gpuPoseChanged_=false;std::vector<glm::vec4> nodes_,triangles_,instances_,top_;RayGeometrySlots nodeSlots_,triangleSlots_;std::map<int,std::pair<uint32_t,uint32_t>> ranges_;std::vector<int> changedRoots_;
#if defined(ENGINE_VULKAN_RT)
    bool hardwareTexturesDirty_=true,hardwareGeometryDirty_=true;
    std::vector<int> hardwareChangedRoots_;
    std::unique_ptr<HardwareRayTracing> hardware_;
#endif
};
}
