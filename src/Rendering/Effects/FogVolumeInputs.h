#pragma once
#include "Rendering/Graphics/RenderSettings.h"
#include "Rendering/DirectionalShadowView.h"
#include "Rendering/Lights/PunctualLight.h"
#include <array>
#include <vector>
#include <cstdint>
namespace engine {
// Exact input identity: no temporal filtering or approximate camera quantization.
struct FogVolumeInputs {
    int width,height;glm::mat4 projection,view,lightSpace;
    glm::vec3 camera,sun,radiance;
    std::uint32_t shadow,localShadow;std::uint64_t shadowRevision;
    VolumetricFogSettings settings;
    int cascadeCount=1;glm::vec4 splits{0},biasScales{0};std::array<glm::mat4,4> matrices{};
    std::vector<std::array<glm::vec4,4>> lights;
    std::vector<glm::vec4> shadowInfo;std::vector<glm::mat4> shadowMatrices;
    std::uint32_t fogRadianceMap=0;
    std::uint64_t environmentRevision=0;
    float environmentStrength=0.f;
    bool operator==(const FogVolumeInputs&)const=default;
    static FogVolumeInputs capture(int width,int height,const glm::mat4& projection,const glm::mat4& view,
        glm::vec3 camera,glm::vec3 sun,glm::vec3 radiance,const glm::mat4& lightSpace,
        std::uint32_t shadow,const VolumetricFogSettings& settings,const std::vector<PunctualLightData>& lights,
        const std::array<glm::vec4,16>& info,const std::array<glm::mat4,16>& matrices,
        std::uint32_t localShadow,const DirectionalCascades* cascades,std::uint64_t revision){
        FogVolumeInputs key{width,height,projection,view,lightSpace,camera,sun,radiance,shadow,localShadow,revision,settings};
        if(cascades){key.cascadeCount=cascades->count;key.splits=cascades->splits;key.biasScales=cascades->biasScales;key.matrices=cascades->matrices;}
        const int count=localShadow?std::min(int(lights.size()),16):0;
        for(int i=0;i<count;++i){const auto& light=lights[i];
            key.lights.push_back({glm::vec4(light.position,light.range),glm::vec4(light.color*std::max(light.intensity,0.f),light.radius),
                glm::vec4(light.direction,light.outerCos),glm::vec4(light.innerCos,float(light.type),0,0)});
            key.shadowInfo.push_back(info[i]);key.shadowMatrices.push_back(matrices[i]);
        }
        return key;
    }
};
}
