#pragma once
#include "Imgui/EditWidgets.h"
#include "Rendering/MaterialLibrary.h"
#include <imgui.h>
#include "Rendering/Models/ModelImporter.h"
namespace engine {
class MaterialEditor final {
public:
    static void draw(MaterialSettings& material,glm::vec3& color,glm::vec2& surface,bool pbr=true,const ImportedPart* original=nullptr) {
        if(ImGui::BeginCombo("材质",material.name.c_str())) {
            if(original) {
                ImGui::PushID(original->material.id.c_str());
                const bool selected=material.id==original->material.id;
                if(ImGui::Selectable(original->material.name.c_str(),selected)) {
                    EditorHistory::touch();
                    material=original->material;color=original->color;surface={.25f,32.f};
                }
                if(selected) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            for(const auto& entry:MaterialLibrary::all()) {
                ImGui::PushID(entry.settings.id.c_str());
                const bool selected=material.id==entry.settings.id;
                if(ImGui::Selectable(entry.settings.name.c_str(),selected)) {
                    EditorHistory::touch();
                    material=entry.settings;color=entry.color;surface=entry.surface;
                }
                if(selected) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        // Classic highlight controls and PBR parameters are independent.
        EditWidgets::ColorEdit3("颜色",&color.x,ImGuiColorEditFlags_Float);
        EditWidgets::SliderFloat("法线强度",&material.normalScale,0,4,"%.3f");
        if(pbr) {
            EditWidgets::SliderFloat("金属度",&material.metallic,0,1,"%.3f");
            EditWidgets::SliderFloat("粗糙度",&material.roughness,0,1,"%.3f");
        } else {
            EditWidgets::SliderFloat("高光强度",&surface.x,0,1,"%.3f");
            EditWidgets::DragFloat("高光指数",&surface.y,.5f,1,1024,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            EditWidgets::DragFloat("漫反射",&material.diffuse,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        }
        EditWidgets::SliderFloat("AO 强度",&material.aoStrength,0,1,"%.3f");
        EditWidgets::ColorEdit3("自发光颜色",&material.emissiveColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat("自发光强度",&material.emissiveStrength,.01f,0,1000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        EditWidgets::DragFloat("环境光",&material.ambient,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
};
} // namespace engine
