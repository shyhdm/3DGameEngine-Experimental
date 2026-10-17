#pragma once
#include "Imgui/EditWidgets.h"
#include "Imgui/CheckboxFlow.h"
#include "Rendering/MaterialLibrary.h"
#include <imgui.h>
#include "Rendering/Models/ModelImporter.h"
namespace engine {
class MaterialEditor final {
public:
    static void draw(MaterialSettings& material,glm::vec3& color,glm::vec2& surface,bool pbr=true,const ImportedPart* original=nullptr,bool flowCheckboxes=false,bool* presetChanged=nullptr) {
        if(ImGui::BeginCombo("材质",material.name.c_str())) {
            const auto drawPreset=[&](const MaterialDefinition& entry) {
                ImGui::PushID(entry.settings.id.c_str());
                const bool selected=material.id==entry.settings.id;
                if(ImGui::Selectable(entry.settings.name.c_str(),selected)) {
                    EditorHistory::touch();if(presetChanged)*presetChanged=true;
                    material=entry.settings;color=entry.color;surface=entry.surface;
                }
                if(selected)ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            };
            if(original) {
                ImGui::PushID(original->material.id.c_str());
                const bool selected=material.id==original->material.id;
                if(ImGui::Selectable(original->material.name.c_str(),selected)) {
                    EditorHistory::touch();if(presetChanged)*presetChanged=true;
                    material=original->material;color=original->color;surface={.25f,32.f};
                }
                if(selected) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            if(original) for(const auto& variant:original->variants) {
                ImGui::PushID(variant.name.c_str());
                if(ImGui::Selectable(variant.name.c_str(),material.id==variant.material.id)) {
                    EditorHistory::touch();if(presetChanged)*presetChanged=true;material=variant.material;color=variant.color;
                }
                ImGui::PopID();
            }
            for(const auto& entry:MaterialLibrary::all())drawPreset(entry);
            ImGui::EndCombo();
        }
        // Classic highlight controls and PBR parameters are independent.
        EditWidgets::ColorEdit3("颜色",&color.x,ImGuiColorEditFlags_Float);
        if(!pbr)EditWidgets::Checkbox("无光照",&material.unlit);
        if(pbr||(!material.unlit&&(!material.normalTexture.empty()||bool(material.images[1]))))
            EditWidgets::SliderFloat("法线强度",&material.normalScale,0,4,"%.3f");
        if(pbr) {
            EditWidgets::SliderFloat("金属度",&material.metallic,0,1,"%.3f");
            EditWidgets::SliderFloat("粗糙度",&material.roughness,0,1,"%.3f");
            if(ImGui::TreeNode("高级材质")) {
                EditWidgets::SliderFloat("清漆强度",&material.clearcoat,0,1,"%.3f");
                EditWidgets::SliderFloat("清漆粗糙度",&material.clearcoatRoughness,0,1,"%.3f");
                EditWidgets::SliderFloat("清漆法线强度",&material.clearcoatNormalScale,0,4);
                EditWidgets::ColorEdit3("绒光颜色",&material.sheenColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat("绒光粗糙度",&material.sheenRoughness,0,1);
                EditWidgets::SliderFloat("镜面强度",&material.specularFactor,0,1);
                EditWidgets::ColorEdit3("镜面颜色",&material.specularColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR);
                EditWidgets::SliderFloat("各向异性",&material.anisotropy,0,1);
                EditWidgets::SliderFloat("各向异性旋转",&material.anisotropyRotation,-3.141593f,3.141593f);
                EditWidgets::SliderFloat("虹彩强度",&material.iridescence,0,1);
                EditWidgets::SliderFloat("薄膜折射率",&material.iridescenceIor,1,3);
                EditWidgets::DragFloat("薄膜最小厚度",&material.iridescenceThicknessMin,1,0,10000,"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::DragFloat("薄膜最大厚度",&material.iridescenceThicknessMax,1,0,10000,"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::SliderFloat("透射强度",&material.transmission,0,1);
                EditWidgets::SliderFloat("折射率",&material.ior,1,3);
                EditWidgets::DragFloat("厚度",&material.thickness,.01f,0,10000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::ColorEdit3("吸收颜色",&material.attenuationColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::DragFloat("吸收距离",&material.attenuationDistance,.01f,0,1e9f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::SliderFloat("色散",&material.dispersion,0,10);
                EditWidgets::SliderFloat("漫透射",&material.diffuseTransmission,0,1);
                EditWidgets::ColorEdit3("漫透射颜色",&material.diffuseTransmissionColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat("回归反射",&material.retroreflection,0,1);
                EditWidgets::SliderFloat("体积散射",&material.volumeScatter,0,1);
                EditWidgets::ColorEdit3("散射颜色",&material.multiscatterColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat("散射方向性",&material.scatterAnisotropy,-.9f,.9f);
                ImGui::TreePop();
            }
        } else if(!material.unlit) {
            EditWidgets::SliderFloat("高光强度",&surface.x,0,1,"%.3f");
            EditWidgets::DragFloat("高光指数",&surface.y,.5f,1,1024,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            EditWidgets::DragFloat("漫反射",&material.diffuse,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        }
        EditWidgets::Combo("透明模式",&material.alphaMode,"不透明\0裁切\0混合\0");
        if(pbr||material.alphaMode!=0)EditWidgets::SliderFloat("不透明度",&material.opacity,0,1);
        if(material.alphaMode==1)EditWidgets::SliderFloat("裁切阈值",&material.alphaCutoff,0,1);
        CheckboxFlow flags(flowCheckboxes);flags.next("双面");
        EditWidgets::Checkbox("双面",&material.doubleSided);
        if(pbr){flags.next("无光照");EditWidgets::Checkbox("无光照",&material.unlit);}
        if(pbr||(!material.unlit&&(!material.aoTexture.empty()||bool(material.images[4]))))
            EditWidgets::SliderFloat("AO 强度",&material.aoStrength,0,1,"%.3f");
        EditWidgets::ColorEdit3("自发光颜色",&material.emissiveColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat("自发光强度",&material.emissiveStrength,.01f,0,1000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        if(pbr||!material.unlit)EditWidgets::DragFloat("环境光",&material.ambient,.005f,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
};
} // namespace engine
