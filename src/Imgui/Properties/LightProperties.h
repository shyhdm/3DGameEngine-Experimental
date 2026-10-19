#pragma once
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/CheckboxFlow.h"
#include "Scene/Object.h"

namespace engine {
class LightProperties final : private PropertyWidgets {
public:
    static void draw(Object& object) {
        if(object.light) {
            ImGui::PushID("DirectionalLight");
            auto& light=*object.light;
            readOnlyText("类型","平行光");
            float azimuth=light.azimuth,elevation=light.elevation;
            if(editFloat("光源方位（度）",azimuth,0,0,0.5f)) light.azimuth=azimuth;
            if(editFloat("光源仰角（度）",elevation,0,0,0.5f)) light.elevation=elevation;
            if(ImGui::CollapsingHeader("光照参数",ImGuiTreeNodeFlags_DefaultOpen)){
                EditWidgets::ColorEdit3("颜色 RGB",&light.color.x);
                float intensity=light.intensity;
                if(editFloat("光照强度",intensity,0,1000,0.01f)) light.intensity=intensity;
            }
            ImGui::PopID();
        }
        if(object.pointLight||object.spotLight) {
            ImGui::PushID("PunctualLight");
            auto& light=object.spotLight?static_cast<PointLight&>(*object.spotLight):*object.pointLight;
            readOnlyText("类型",object.spotLight?"聚光灯":"点光源");
            CheckboxFlow flags;flags.next("启用");EditWidgets::Checkbox("启用",&light.enabled);
            flags.next("调试网格");EditWidgets::Checkbox("调试网格",&light.debugGrid);
            auto transform=object.transform();bool changed=editVector("位置",transform.position);
            if(object.spotLight)changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);
            if(changed)object.setTransform(transform);
            if(ImGui::CollapsingHeader("光照参数",ImGuiTreeNodeFlags_DefaultOpen)){
                EditWidgets::ColorEdit3("颜色 RGB",&light.color.x);
                editFloat("光照强度",light.intensity,0,1000,.1f);
                if(editFloat("范围",light.range,0,100000,.1f))light.unlimitedRange=false;
                if(object.spotLight){auto& spot=*object.spotLight;editFloat("内锥角（度）",spot.innerDegrees,0,spot.outerDegrees,.1f);editFloat("外锥角（度）",spot.outerDegrees,std::max(.01f,spot.innerDegrees),89.9f,.1f);}
            }
            ImGui::PopID();
        }
    }

};
} // namespace engine
