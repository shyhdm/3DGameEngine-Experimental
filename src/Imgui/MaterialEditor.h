#pragma once
#include "Rendering/MaterialLibrary.h"
#include <imgui.h>
namespace engine {
class MaterialEditor final {
public:
    static void draw(MaterialSettings& material,glm::vec3& color,glm::vec2& surface) {
        if(ImGui::BeginCombo("材质",material.name.c_str())) {
            for(const auto& entry:MaterialLibrary::all()) {
                const bool selected=material.name==entry.settings.name;
                if(ImGui::Selectable(entry.settings.name.c_str(),selected)) {
                    material=entry.settings;color=entry.color;surface=entry.surface;
                }
                if(selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::ColorEdit3("颜色",&color.x,ImGuiColorEditFlags_Float);
        ImGui::SliderFloat("高光强度",&surface.x,0,1,"%.3f");
        ImGui::DragFloat("高光指数",&surface.y,.5f,1,1024,"%.1f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("金属度",&material.metallic,0,1,"%.3f");
        ImGui::BeginDisabled(material.metallic<=0);
        ImGui::SliderFloat("粗糙度",&material.roughness,.08f,1,"%.3f");
        ImGui::EndDisabled();
        ImGui::DragFloat("环境光",&material.ambient,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("漫反射",&material.diffuse,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::BeginDisabled(material.texture.empty());
        ImGui::DragFloat2("贴图平铺",&material.tiling.x,.02f,.001f,10000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
    }
};
} // namespace engine
