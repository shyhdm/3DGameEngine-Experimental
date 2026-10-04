#pragma once
#include "Rendering/Material.h"
#include "Scene/Scene.h"
namespace engine {
inline std::vector<PunctualLightData> scenePunctualLights(const Scene& scene) {
    std::vector<PunctualLightData> result;result.reserve(16);
    for(const auto& object:scene.objects()) {
        const PointLight* light=object->spotLight?static_cast<const PointLight*>(object->spotLight.get()):object->pointLight.get();
        if(!light||!light->enabled||light->intensity<=0||light->range<=0)continue;
        PunctualLightData value;const auto transform=object->transform();
        value.position=transform.position;value.color=light->color;value.intensity=light->intensity;value.range=light->range;
        if(object->spotLight){const auto& spot=*object->spotLight;value.type=2;value.direction=glm::quat(glm::radians(transform.rotationDegrees))*glm::vec3(0,0,-1);value.innerCos=std::cos(glm::radians(spot.innerDegrees));value.outerCos=std::cos(glm::radians(spot.outerDegrees));}
        result.push_back(value);if(result.size()==16)break;
    }
    return result;
}
inline void setPunctualLights(Material& material,const std::vector<PunctualLightData>& lights) {
    const auto count=std::min(lights.size(),std::size_t{16});material.setPunctualLighting(count>0);material.set("punctualCount",static_cast<int>(count));
    for(std::size_t index=0;index<count;++index){const auto& light=lights[index];const auto key="["+std::to_string(index)+"]";material.set("punctualPositionRange"+key,glm::vec4(light.position,light.range));material.set("punctualColorIntensity"+key,glm::vec4(light.color,light.intensity));material.set("punctualDirectionOuter"+key,glm::vec4(light.direction,light.outerCos));material.set("punctualInnerType"+key,glm::vec4(light.innerCos,float(light.type),0,0));}
}
}
