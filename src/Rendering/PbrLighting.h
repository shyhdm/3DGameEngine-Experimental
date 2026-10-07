#pragma once
#include "Rendering/Material.h"
#include "Scene/Scene.h"
namespace engine {
inline std::vector<PunctualLightData> scenePunctualLights(const Scene& scene) {
    std::vector<PunctualLightData> result;result.reserve(16);
    for(const auto& object:scene.objects()) {
        const PointLight* light=object->spotLight?static_cast<const PointLight*>(object->spotLight.get()):object->pointLight.get();
        if(!light||!light->enabled||light->intensity<=0||(!light->unlimitedRange&&light->range<=0))continue;
        PunctualLightData value;const auto transform=object->matrix();
        value.radius=light->radius;value.position=glm::vec3(transform[3]);value.color=light->color;value.intensity=light->intensity;value.range=light->unlimitedRange?0:light->range;
        if(object->spotLight){const auto& spot=*object->spotLight;value.type=2;value.direction=glm::normalize(glm::mat3(transform)*glm::vec3(0,0,-1));value.innerCos=std::cos(glm::radians(spot.innerDegrees));value.outerCos=std::cos(glm::radians(spot.outerDegrees));}
        result.push_back(value);if(result.size()==16)break;
    }
    return result;
}
inline std::vector<PunctualLightData> importedPunctualLights(const ModelData& model,const glm::mat4& matrix) {
    std::vector<PunctualLightData> result;result.reserve(std::min(model.lights.size(),std::size_t(16)));
    for(const auto& light:model.lights) {
        if((light.type!="point"&&light.type!="spot")||light.intensity<=0)continue;const auto transform=matrix*light.transform;
        PunctualLightData value;value.type=light.type=="spot"?2:1;
        value.position=glm::vec3(transform[3]);value.direction=glm::normalize(glm::mat3(transform)*glm::vec3(0,0,-1));
        value.color=light.color;value.intensity=light.intensity;value.range=light.unlimitedRange?0:light.range;
        value.innerCos=std::cos(glm::radians(light.innerDegrees));value.outerCos=std::cos(glm::radians(light.outerDegrees));
        result.push_back(value);if(result.size()==16)break;
    }
    return result;
}
inline void setPunctualLights(Material& material,const std::vector<PunctualLightData>& lights) {
    const auto count=std::min(lights.size(),std::size_t{16});material.setPunctualLighting(count>0);material.set("punctualCount",static_cast<int>(count));
    for(std::size_t index=0;index<count;++index){const auto& light=lights[index];const auto key="["+std::to_string(index)+"]";material.set("punctualPositionRange"+key,glm::vec4(light.position,light.range));material.set("punctualColorIntensity"+key,glm::vec4(light.color,light.intensity));material.set("punctualDirectionOuter"+key,glm::vec4(light.direction,light.outerCos));material.set("punctualInnerType"+key,glm::vec4(light.innerCos,float(light.type),0,0));}
}
}
