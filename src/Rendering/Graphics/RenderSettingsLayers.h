#pragma once
#include "Rendering/Graphics/RenderSettings.h"
#include <nlohmann/json.hpp>
#include <type_traits>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace engine {
class RenderSettingsCodec final {
public:
    using Json=nlohmann::json;
    inline static constexpr const char* retiredRayKeys[]={
        "sampleHDR","denoise","reuse","roughReflectionReuse","spatialProbeLod"
    };
    template<class F> static void visit(DirectionalShadowSettings& v,F&& f){f("cascaded",v.cascaded);f("distance",v.distance);}
    template<class F> static void visit(LightingSettings& v,F&& f){f("exposureEV",v.exposureEV);f("environmentStrength",v.environmentStrength);}
    template<class F> static void visit(RayTracingSettings& v,F&& f){f("resolution",v.resolution);f("sceneRadius",v.sceneRadius);f("samples",v.samples);f("bounces",v.bounces);f("giSamples",v.giSamples);f("hardware",v.hardware);f("directTextureSampling",v.directTextureSampling);f("textureResolution",v.textureResolution);f("radianceCascades",v.radianceCascades);f("probeLodDebug",v.probeLodDebug);f("showProbes",v.showProbes);f("probeLodPixels",v.probeLodPixels);f("cascadeCount",v.cascadeCount);f("gatherCascade",v.gatherCascade);f("cascadeDistanceMultiplier",v.cascadeDistanceMultiplier);f("probeStepMultiplier",v.probeStepMultiplier);}
    template<class F> static void visit(VolumetricFogSettings& v,F&& f){f("enabled",v.enabled);f("density",v.density);f("anisotropy",v.anisotropy);f("distance",v.distance);f("heightFalloff",v.heightFalloff);f("baseHeight",v.baseHeight);f("sunScatter",v.sunScatter);f("localScatter",v.localScatter);f("ambientScatter",v.ambientScatter);f("skyInfluence",v.skyInfluence);f("albedo",v.albedo);}
    template<class F> static void visit(BloomSettings& v,F&& f){f("enabled",v.enabled);f("strength",v.strength);f("threshold",v.threshold);f("radius",v.radius);}
    template<class F> static void visit(LensFlareSettings& v,F&& f){f("enabled",v.enabled);f("strength",v.strength);f("threshold",v.threshold);f("ghostSpacing",v.ghostSpacing);f("haloRadius",v.haloRadius);f("chromaticAberration",v.chromaticAberration);f("starStrength",v.starStrength);f("starLength",v.starLength);f("rotation",v.rotation);f("apertureSoftness",v.apertureSoftness);f("apertureShape",v.apertureShape);}
    template<class F> static void visit(CausticSettings& v,F&& f){f("enabled",v.enabled);f("photonResolution",v.photonResolution);f("radius",v.radius);f("strength",v.strength);f("maxDistance",v.maxDistance);}
    template<class F> static void visit(AmbientOcclusionSettings& v,F&& f){f("enabled",v.enabled);f("radius",v.radius);f("strength",v.strength);f("quality",v.quality);}
    template<class F> static void visit(ScreenSpaceGISettings& v,F&& f){f("enabled",v.enabled);f("radius",v.radius);f("strength",v.strength);f("quality",v.quality);}
    template<class F> static void visit(ScreenSpaceReflectionsSettings& v,F&& f){f("enabled",v.enabled);f("distance",v.distance);f("strength",v.strength);f("maxRoughness",v.maxRoughness);f("quality",v.quality);}
    template<class F> static void visit(AntiAliasingSettings& v,F&& f){f("mode",v.mode);f("historyWeight",v.historyWeight);}
    template<class F> static void visit(RenderSettings& v,F&& f){f("lightingModel",v.lightingModel);f("blinnPhong",v.blinnPhong);f("cookTorranceGGX",v.cookTorranceGGX);f("antiAliasing",v.antiAliasing);f("anisotropicFiltering",v.anisotropicFiltering);f("directionalShadows",v.directionalShadows);f("ambientOcclusion",v.ambientOcclusion);f("screenSpaceGI",v.screenSpaceGI);f("screenSpaceReflections",v.screenSpaceReflections);f("volumetricFog",v.volumetricFog);f("bloom",v.bloom);f("lensFlare",v.lensFlare);f("caustics",v.caustics);f("skybox",v.skybox);f("skyEnvironment",v.skyEnvironment);f("rayTracing",v.rayTracing);f("rayParameters",v.rayParameters);f("wireframe",v.wireframe);f("particleVoxels",v.particleVoxels);f("depthTest",v.depthTest);f("depthWrite",v.depthWrite);f("cullBackFaces",v.cullBackFaces);f("lineWidth",v.lineWidth);f("background",v.background);f("terrainPomShadows",v.terrainPomShadows);}
    template<class T> static Json encode(const T& value){
        if constexpr(std::is_arithmetic_v<T>)return value;
        else if constexpr(std::is_enum_v<T>)return static_cast<int>(value);
        else if constexpr(requires{T::length();}){Json a=Json::array();for(int i=0;i<T::length();++i)a.push_back(encode(value[i]));return a;}
        else{Json j=Json::object();visit(const_cast<T&>(value),[&](const char* key,auto& v){j[key]=encode(v);});return j;}
    }
    template<class T> static void apply(T& value,const Json& patch){
        if constexpr(std::is_same_v<T,bool>){if(!patch.is_boolean())throw std::runtime_error("Scene setting must be boolean.");value=patch.get<bool>();}
        else if constexpr(std::is_arithmetic_v<T>){
            if(!patch.is_number()||(std::is_integral_v<T>&&!patch.is_number_integer()))throw std::runtime_error("Invalid numeric scene setting.");
            const double n=patch.get<double>();if(!std::isfinite(n)||n<double(std::numeric_limits<T>::lowest())||n>double(std::numeric_limits<T>::max()))throw std::runtime_error("Scene setting is out of range.");value=patch.get<T>();
        }else if constexpr(std::is_enum_v<T>){int n=0;apply(n,patch);const int max=std::is_same_v<T,SkyEnvironment>?2:std::is_same_v<T,LightingModel>?1:3;if(n<0||n>max)throw std::runtime_error("Invalid scene setting enum.");value=static_cast<T>(n);}
        else if constexpr(requires{T::length();}){if(!patch.is_array()||patch.size()!=T::length())throw std::runtime_error("Invalid scene setting vector.");for(int i=0;i<T::length();++i)apply(value[i],patch.at(i));}
        else{if(!patch.is_object())throw std::runtime_error("Scene settings must be an object.");for(auto i=patch.begin();i!=patch.end();++i){
            if constexpr(std::is_same_v<T,RayTracingSettings>){
                bool retired=false;
                for(auto key:retiredRayKeys)if(i.key()==key){retired=true;break;}
                if(retired&&i.value().is_boolean())continue;
            }
            bool found=false;visit(value,[&](const char* key,auto& member){if(i.key()==key){apply(member,i.value());found=true;}});if(!found)throw std::runtime_error("Unknown scene setting: "+i.key());}}
    }
    static void validate(const Json& patch){RenderSettings check;apply(check,patch);}
    static Json select(const Json& values,const Json& shape){Json result=Json::object();for(auto i=shape.begin();i!=shape.end();++i)result[i.key()]=i.value().is_object()?select(values.at(i.key()),i.value()):values.at(i.key());return result;}
};
// Global preferences and effective scene values have separate storage.
class RenderSettingsLayers final {
public:
    RenderSettings global,effective,observed;
    nlohmann::json overrides=nlohmann::json::object();
    void activate(const nlohmann::json& patch){RenderSettingsCodec::validate(patch);overrides=patch;
        if(auto ray=overrides.find("rayParameters");ray!=overrides.end()){
            for(auto key:RenderSettingsCodec::retiredRayKeys)ray->erase(key);
            if(ray->empty())overrides.erase(ray);
        }
        effective=global;RenderSettingsCodec::apply(effective,overrides);observed=effective;}
    void commitEdits(){
        if(effective==observed)return;
        const auto inherited=RenderSettingsCodec::select(RenderSettingsCodec::encode(global),overrides);
        overrides=RenderSettingsCodec::select(RenderSettingsCodec::encode(effective),overrides);
        global=effective;RenderSettingsCodec::apply(global,inherited);observed=effective;
    }
};
}
