#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/CheckboxFlow.h"
#include "Scene/Object.h"
#include <string_view>

namespace engine {
class LightProperties final : private PropertyWidgets {
public:
    static void draw(Object& object) {
        if(EditorCode::draw){
            if(object.light){
                ImGui::PushID("DirectionalLight");const DirectionalLight defaults{};auto& light=*object.light;
                EditorCode::panel("directionalLight",[&](const char* raw){const std::string_view key=raw;
                    if(key=="type")readOnlyText("类型","平行光");
                    else if(key=="azimuth")editFloat("光源方位（度）",light.azimuth,defaults.azimuth,0,0,.5f);
                    else if(key=="elevation")editFloat("光源仰角（度）",light.elevation,defaults.elevation,0,0,.5f);
                    else if(key=="lightGroup")return ImGui::CollapsingHeader(EditorPresentation::label("presentation/LightProperties/text/光照参数","光照参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen);
                    else if(key=="color")EditWidgets::parameter(light.color,defaults.color,EditWidgets::ColorEdit3(EditorPresentation::label("presentation/LightProperties/text/颜色 RGB","颜色 RGB").c_str(),&light.color.x,ImGuiColorEditFlags_NoOptions));
                    else if(key=="intensity")editFloat("光照强度",light.intensity,defaults.intensity,0,1000,.01f);
                    return true;});
                ImGui::PopID();
            }
            if(object.pointLight||object.spotLight){
                ImGui::PushID("PunctualLight");const PointLight defaults{};auto& light=object.spotLight?static_cast<PointLight&>(*object.spotLight):*object.pointLight;CheckboxFlow flags;
                EditorCode::panel("punctualLight",[&](const char* raw){const std::string_view key=raw;
                    if(key=="type")readOnlyText("类型",object.spotLight?"聚光灯":"点光源");
                    else if(key=="enabled"){flags.next("启用");EditWidgets::parameter(light.enabled,defaults.enabled,EditWidgets::Checkbox(EditorPresentation::label("presentation/LightProperties/text/启用","启用").c_str(),&light.enabled));}
                    else if(key=="debugGrid"){flags.next("调试网格");EditWidgets::parameter(light.debugGrid,defaults.debugGrid,EditWidgets::Checkbox(EditorPresentation::label("presentation/LightProperties/text/调试网格","调试网格").c_str(),&light.debugGrid));}
                    else if(key=="position"){auto transform=object.transform();if(editVector("位置",transform.position))object.setTransform(transform);}
                    else if(key=="rotation"&&object.spotLight){auto transform=object.transform();if(editVector("旋转（度）",transform.rotationDegrees,.5f))object.setTransform(transform);}
                    else if(key=="lightGroup")return ImGui::CollapsingHeader(EditorPresentation::label("presentation/LightProperties/text/光照参数","光照参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen);
                    else if(key=="color")EditWidgets::parameter(light.color,defaults.color,EditWidgets::ColorEdit3(EditorPresentation::label("presentation/LightProperties/text/颜色 RGB","颜色 RGB").c_str(),&light.color.x,ImGuiColorEditFlags_NoOptions));
                    else if(key=="intensity")editFloat("光照强度",light.intensity,defaults.intensity,0,1000,.1f);
                    else if(key=="range"){if(editFloat("范围",light.range,defaults.range,0,100000,.1f))light.unlimitedRange=false;}
                    else if(key=="innerCone"&&object.spotLight)editFloat("内锥角（度）",object.spotLight->innerDegrees,SpotLight{}.innerDegrees,0,object.spotLight->outerDegrees,.1f);
                    else if(key=="outerCone"&&object.spotLight)editFloat("外锥角（度）",object.spotLight->outerDegrees,SpotLight{}.outerDegrees,std::max(.01f,object.spotLight->innerDegrees),89.9f,.1f);
                    return true;});
                ImGui::PopID();
            }
            return;
        }
        if(object.light) {
            ImGui::PushID("DirectionalLight");
            const DirectionalLight defaults{};auto& light=*object.light;
            readOnlyText("类型","平行光");
            float azimuth=light.azimuth,elevation=light.elevation;
            if(editFloat("光源方位（度）",azimuth,defaults.azimuth,0,0,0.5f)) light.azimuth=azimuth;
            if(editFloat("光源仰角（度）",elevation,defaults.elevation,0,0,0.5f)) light.elevation=elevation;
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/LightProperties/text/光照参数","光照参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){
                EditWidgets::parameter(light.color,defaults.color,EditWidgets::ColorEdit3(EditorPresentation::label("presentation/LightProperties/text/颜色 RGB","颜色 RGB").c_str(),&light.color.x,ImGuiColorEditFlags_NoOptions));
                float intensity=light.intensity;
                if(editFloat("光照强度",intensity,defaults.intensity,0,1000,0.01f)) light.intensity=intensity;
            }
            ImGui::PopID();
        }
        if(object.pointLight||object.spotLight) {
            ImGui::PushID("PunctualLight");
            const PointLight defaults{};auto& light=object.spotLight?static_cast<PointLight&>(*object.spotLight):*object.pointLight;
            readOnlyText("类型",object.spotLight?"聚光灯":"点光源");
            CheckboxFlow flags;flags.next("启用");EditWidgets::parameter(light.enabled,defaults.enabled,EditWidgets::Checkbox(EditorPresentation::label("presentation/LightProperties/text/启用","启用").c_str(),&light.enabled));
            flags.next("调试网格");EditWidgets::parameter(light.debugGrid,defaults.debugGrid,EditWidgets::Checkbox(EditorPresentation::label("presentation/LightProperties/text/调试网格","调试网格").c_str(),&light.debugGrid));
            auto transform=object.transform();bool changed=editVector("位置",transform.position);
            if(object.spotLight)changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);
            if(changed)object.setTransform(transform);
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/LightProperties/text/光照参数","光照参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){
                EditWidgets::parameter(light.color,defaults.color,EditWidgets::ColorEdit3(EditorPresentation::label("presentation/LightProperties/text/颜色 RGB","颜色 RGB").c_str(),&light.color.x,ImGuiColorEditFlags_NoOptions));
                editFloat("光照强度",light.intensity,defaults.intensity,0,1000,.1f);
                if(editFloat("范围",light.range,defaults.range,0,100000,.1f))light.unlimitedRange=false;
                if(object.spotLight){auto& spot=*object.spotLight;editFloat("内锥角（度）",spot.innerDegrees,SpotLight{}.innerDegrees,0,spot.outerDegrees,.1f);editFloat("外锥角（度）",spot.outerDegrees,SpotLight{}.outerDegrees,std::max(.01f,spot.innerDegrees),89.9f,.1f);}
            }
            ImGui::PopID();
        }
    }

};
} // namespace engine
