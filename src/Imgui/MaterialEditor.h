#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Imgui/CheckboxFlow.h"
#include "Rendering/MaterialLibrary.h"
#include <imgui.h>
#include "Rendering/Models/ModelImporter.h"
namespace engine {
class MaterialEditor final {
public:
    static void draw(MaterialSettings& material,glm::vec3& color,glm::vec2& surface,bool pbr=true,const ImportedPart* original=nullptr,bool flowCheckboxes=false,bool* presetChanged=nullptr) {
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/MaterialEditor/text/材质","材质").c_str(),material.name.c_str())) {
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
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/颜色","颜色").c_str(),&color.x,ImGuiColorEditFlags_Float);
        if(!pbr)EditWidgets::Checkbox(EditorPresentation::label("presentation/MaterialEditor/text/无光照","无光照").c_str(),&material.unlit);
        if(pbr||(!material.unlit&&(!material.normalTexture.empty()||bool(material.images[1]))))
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/法线强度","法线强度").c_str(),&material.normalScale,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/法线强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/法线强度/maximum/1",4),"%.3f");
        const auto drawTextureScale=[&]{
            auto scale=material.tiling;const auto before=scale;
            if(EditWidgets::DragFloat2(EditorPresentation::label("presentation/MaterialEditor/text/纹理缩放","纹理缩放").c_str(),&scale.x,.05f,.001f,10000.f,"%.3f",ImGuiSliderFlags_AlwaysClamp)){
                for(int i=0;i<2;++i)if(!std::isfinite(scale[i]))scale[i]=before[i];
                material.tiling=glm::clamp(scale,glm::vec2(.001f),glm::vec2(10000.f));
            }
        };
        if(pbr) {
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/金属度","金属度").c_str(),&material.metallic,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/maximum/1",1),"%.3f");
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/粗糙度","粗糙度").c_str(),&material.roughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/粗糙度/maximum/1",1),"%.3f");
            drawTextureScale();
            if(ImGui::TreeNode(EditorPresentation::label("presentation/MaterialEditor/text/高级材质","高级材质").c_str())) {
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆强度","清漆强度").c_str(),&material.clearcoat,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆强度/maximum/1",1),"%.3f");
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆粗糙度","清漆粗糙度").c_str(),&material.clearcoatRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆粗糙度/maximum/1",1),"%.3f");
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/清漆法线强度","清漆法线强度").c_str(),&material.clearcoatNormalScale,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/清漆法线强度/maximum/1",4));
                EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/绒光颜色","绒光颜色").c_str(),&material.sheenColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/绒光粗糙度","绒光粗糙度").c_str(),&material.sheenRoughness,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/绒光粗糙度/maximum/1",1));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/镜面强度","镜面强度").c_str(),&material.specularFactor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/镜面强度/maximum/1",1));
                EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/镜面颜色","镜面颜色").c_str(),&material.specularColor.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性","各向异性").c_str(),&material.anisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性/maximum/1",1));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/各向异性旋转","各向异性旋转").c_str(),&material.anisotropyRotation,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/minimum/1",-3.141593f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/各向异性旋转/maximum/1",3.141593f));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/虹彩强度","虹彩强度").c_str(),&material.iridescence,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/虹彩强度/maximum/1",1));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜折射率","薄膜折射率").c_str(),&material.iridescenceIor,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/薄膜折射率/maximum/1",3));
                EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最小厚度","薄膜最小厚度").c_str(),&material.iridescenceThicknessMin,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最小厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/薄膜最大厚度","薄膜最大厚度").c_str(),&material.iridescenceThicknessMax,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/speed/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/薄膜最大厚度/maximum/1",10000),"%.1f nm",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/透射强度","透射强度").c_str(),&material.transmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/透射强度/maximum/1",1));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/折射率","折射率").c_str(),&material.ior,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/折射率/maximum/1",3));
                EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/厚度","厚度").c_str(),&material.thickness,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/厚度/maximum/1",10000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/吸收颜色","吸收颜色").c_str(),&material.attenuationColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/吸收距离","吸收距离").c_str(),&material.attenuationDistance,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/吸收距离/maximum/1",1e9f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/色散","色散").c_str(),&material.dispersion,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/色散/maximum/1",10));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫透射","漫透射").c_str(),&material.diffuseTransmission,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/漫透射/maximum/1",1));
                EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/漫透射颜色","漫透射颜色").c_str(),&material.diffuseTransmissionColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/回归反射","回归反射").c_str(),&material.retroreflection,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/回归反射/maximum/1",1));
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/体积散射","体积散射").c_str(),&material.volumeScatter,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/体积散射/maximum/1",1));
                EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/散射颜色","散射颜色").c_str(),&material.multiscatterColor.x,ImGuiColorEditFlags_Float);
                EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/散射方向性","散射方向性").c_str(),&material.scatterAnisotropy,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/minimum/1",-.9f),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/散射方向性/maximum/1",.9f));
                ImGui::TreePop();
            }
        } else if(!material.unlit) {
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光强度","高光强度").c_str(),&surface.x,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/高光强度/maximum/1",1),"%.3f");
            EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/高光指数","高光指数").c_str(),&surface.y,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/speed/1",.5f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/minimum/1",1),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/高光指数/maximum/1",1024),"%.1f",ImGuiSliderFlags_AlwaysClamp);
            EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/漫反射","漫反射").c_str(),&material.diffuse,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/speed/1",.005f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/漫反射/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        }
        if(!pbr)drawTextureScale();
        EditWidgets::Combo(EditorPresentation::label("presentation/MaterialEditor/text/透明模式","透明模式").c_str(),&material.alphaMode,"不透明\0裁切\0混合\0");
        if(pbr||material.alphaMode!=0)EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/不透明度","不透明度").c_str(),&material.opacity,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/不透明度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/不透明度/maximum/1",1));
        if(material.alphaMode==1)EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/裁切阈值","裁切阈值").c_str(),&material.alphaCutoff,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/裁切阈值/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/裁切阈值/maximum/1",1));
        CheckboxFlow flags(flowCheckboxes);flags.next("双面");
        EditWidgets::Checkbox(EditorPresentation::label("presentation/MaterialEditor/text/双面","双面").c_str(),&material.doubleSided);
        if(pbr){flags.next("无光照");EditWidgets::Checkbox(EditorPresentation::label("presentation/MaterialEditor/text/无光照","无光照").c_str(),&material.unlit);}
        if(pbr||(!material.unlit&&(!material.aoTexture.empty()||bool(material.images[4]))))
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/AO 强度","AO 强度").c_str(),&material.aoStrength,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/AO 强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/AO 强度/maximum/1",1),"%.3f");
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/自发光颜色","自发光颜色").c_str(),&material.emissiveColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/自发光强度","自发光强度").c_str(),&material.emissiveStrength,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/maximum/1",1000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        if(pbr||!material.unlit)EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/环境光","环境光").c_str(),&material.ambient,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/speed/1",.005f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
};
} // namespace engine
