#pragma once
#include <glm/glm.hpp>
namespace engine {
// Main scene settings; shadow and UI passes keep their own render state.
enum class SkyEnvironment { Sky=0, SpongeBob=1, Museum=2 };
enum class LightingModel { BlinnPhong=0, CookTorranceGGX=1 };
struct DirectionalShadowSettings {
    bool cascaded=true;float distance=4000.f;
    bool operator==(const DirectionalShadowSettings&)const=default;
};
struct LightingSettings {
    float exposureEV=0.76f;
    float environmentStrength=0.60f;
    bool operator==(const LightingSettings&)const=default;
};
struct RayTracingSettings {
    float resolution=1.f;
    float sceneRadius=200.f; // Camera-centered ray geometry; distant scenery remains rasterized.
    int samples=10,bounces=2,giSamples=2;
    // Fixed rendering features, shared by the scene and prefab preview.
    static constexpr bool denoise=true, reuse=true;
    static constexpr bool roughReflectionReuse=true, spatialProbeLod=true;
    bool hardware=true;
    bool directTextureSampling=true;
    int textureResolution=0; // 0: automatic; fixed resolution permits equal-quality comparisons.
    bool radianceCascades=false;
    bool probeLodDebug=false;
    bool showProbes=false;
    float probeLodPixels=64.f;
    int cascadeCount=3,gatherCascade=0;
    float cascadeDistanceMultiplier=1.f,probeStepMultiplier=1.f;
    bool operator==(const RayTracingSettings&)const=default;
};
struct VolumetricFogSettings {
    bool enabled=true;
    float density=.003f,anisotropy=.5f,distance=40.f;
    float heightFalloff=.1f,baseHeight=0.f;
    // Direct scattering is authored relative to 0.003/m, independent of extinction.
    bool referenceFogSampling=false; // Probe-only A/B control, never serialized.
    bool adaptiveSunScatter=true; // Explicit override for live A/B measurements.
    float sunScatter=16.f,localScatter=1.f,ambientScatter=1.f,skyInfluence=.15f;
    glm::vec3 albedo{.9f};
    bool operator==(const VolumetricFogSettings&)const=default;
};
struct BloomSettings {
    bool enabled=true;
    float strength=.15f,threshold=1.f,radius=1.f;
    bool operator==(const BloomSettings&)const=default;
};
struct LensFlareSettings {
    bool enabled=true;
    float strength=.15f,threshold=4.f,ghostSpacing=.4f,haloRadius=.3f,chromaticAberration=.003f;
    float starStrength=.2f,starLength=.12f,rotation=0.f,apertureSoftness=.25f;
    int apertureShape=0;
    bool operator==(const LensFlareSettings&)const=default;
};
struct CausticSettings {
    bool enabled=false;
    int photonResolution=128;
    // Retain the saved radius field for compatibility; PDS smoothing s=radius/.035*2.
    float radius=.0875f,strength=1.f,maxDistance=1.5f;
    bool operator==(const CausticSettings&)const=default;
};
// AO, SSGI and SSR always evaluate at half width and half height.
struct AmbientOcclusionSettings {
    bool enabled=true;
    float radius=1.f,strength=1.5f;
    int quality=1; // 4/6/8 direction sampling
    bool operator==(const AmbientOcclusionSettings&)const=default;
};
struct ScreenSpaceGISettings {
    bool enabled=false;
    float radius=12.f,strength=1.f;
    int quality=1; // 4/8/16 rays, 16/24/32 depth steps
    bool operator==(const ScreenSpaceGISettings&)const=default;
};
struct ScreenSpaceReflectionsSettings {
    bool enabled=false;
    float distance=40.f,strength=1.f,maxRoughness=.65f;
    int quality=1; // 4/2/1-pixel projected stride
    bool operator==(const ScreenSpaceReflectionsSettings&)const=default;
};
enum class AntiAliasingMode { Off=0, FXAA=1, SMAA=2, TAA=3 };
struct AntiAliasingSettings {
    AntiAliasingMode mode=AntiAliasingMode::FXAA;
    float historyWeight=.9f;
    bool operator==(const AntiAliasingSettings&)const=default;
};
struct RenderSettings {
    LightingModel lightingModel=LightingModel::CookTorranceGGX;
    LightingSettings blinnPhong{0.0f,1.0f};
    LightingSettings cookTorranceGGX{0.76f,0.60f};
    LightingSettings& lighting() noexcept {
        return lightingModel==LightingModel::BlinnPhong?blinnPhong:cookTorranceGGX;
    }
    const LightingSettings& lighting() const noexcept {
        return lightingModel==LightingModel::BlinnPhong?blinnPhong:cookTorranceGGX;
    }
    AntiAliasingSettings antiAliasing{};
    int anisotropicFiltering=8;
    DirectionalShadowSettings directionalShadows{};
    AmbientOcclusionSettings ambientOcclusion{};
    ScreenSpaceGISettings screenSpaceGI{};
    ScreenSpaceReflectionsSettings screenSpaceReflections{};
    VolumetricFogSettings volumetricFog{};
    BloomSettings bloom{};
    LensFlareSettings lensFlare{};
    CausticSettings caustics{};
    bool skybox=true;
    SkyEnvironment skyEnvironment=SkyEnvironment::Sky;
    bool rayTracing=false;
    RayTracingSettings rayParameters{};
    bool wireframe=false;
    bool depthTest=true,depthWrite=true,cullBackFaces=true;
    float lineWidth=1.0f;
    glm::vec3 background{0.10f,0.16f,0.24f};
    bool terrainPomShadows=false;
    bool particleVoxels=false;
    bool operator==(const RenderSettings&)const=default;
};
}
