#pragma once
#include "Imgui/MaterialPanels.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Imgui/CheckboxFlow.h"
#include "Rendering/MaterialLibrary.h"
#include "Scene/Prefab.h"
#include <imgui.h>
#include "Rendering/Models/ModelImporter.h"
namespace engine {
class MaterialEditor final {
public:
    static void draw(MaterialSettings& material,glm::vec3& color,glm::vec2& surface,bool pbr=true,const ImportedPart* original=nullptr,bool flowCheckboxes=false,bool soft=false,bool* presetChanged=nullptr,const Prefab* local=nullptr) {
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/MaterialEditor/text/材质","材质").c_str(),material.name.c_str())) {
            const auto drawPreset=[&](const MaterialSettings& settings,const glm::vec3& tint,const glm::vec2& highlights) {
                ImGui::PushID(settings.id.c_str());
                const bool selected=material.id==settings.id;
                if(ImGui::Selectable(settings.name.c_str(),selected)) {
                    EditorHistory::touch();if(presetChanged)*presetChanged=true;
                    material=settings;color=tint;surface=highlights;
                }
                if(ImGui::IsItemHovered())TextureResources::prepare(settings);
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
                if(ImGui::IsItemHovered())TextureResources::prepare(original->material);
                if(selected) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            if(original) for(const auto& variant:original->variants) {
                ImGui::PushID(variant.name.c_str());
                if(ImGui::Selectable(variant.name.c_str(),material.id==variant.material.id)) {
                    EditorHistory::touch();if(presetChanged)*presetChanged=true;material=variant.material;color=variant.color;
                }
                if(ImGui::IsItemHovered())TextureResources::prepare(variant.material);
                ImGui::PopID();
            }
            if(local)drawPreset(local->material,local->color,local->surface);
            for(const auto& entry:MaterialLibrary::all())drawPreset(entry.settings,entry.color,entry.surface);
            ImGui::EndCombo();
        }
        const MaterialSettings* source=nullptr;
        if(original){
            if(original->material.id==material.id)source=&original->material;
            else for(const auto& variant:original->variants)
                if(variant.material.id==material.id){source=&variant.material;break;}
        }
        if(!source&&local&&local->material.id==material.id)source=&local->material;
        if(!source)if(const auto* preset=MaterialLibrary::find(material.id))source=&preset->settings;
        const auto shader=MaterialShading::resolve(material,pbr,soft,source);
        PropertyWidgets::readOnlyText(EditorPresentation::text("presentation/MaterialEditor/text/Shader","Shader").c_str(),shader.displayName().c_str());
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/颜色","颜色").c_str(),&color.x,ImGuiColorEditFlags_Float);
        MaterialPanels::draw(shader,material,surface);
        if(!material.unlit&&(!material.normalTexture.empty()||material.images[1]))
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/法线强度","法线强度").c_str(),&material.normalScale,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/法线强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/法线强度/maximum/1",4),"%.3f");
        if(!material.unlit&&(!material.aoTexture.empty()||material.images[4]))
            EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/AO 强度","AO 强度").c_str(),&material.aoStrength,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/AO 强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/AO 强度/maximum/1",1),"%.3f");
        const auto drawTextureScale=[&]{
            auto scale=material.tiling;const auto before=scale;
            if(EditWidgets::DragFloat2(EditorPresentation::label("presentation/MaterialEditor/text/纹理缩放","纹理缩放").c_str(),&scale.x,.05f,.001f,10000.f,"%.3f",ImGuiSliderFlags_AlwaysClamp)){
                for(int i=0;i<2;++i)if(!std::isfinite(scale[i]))scale[i]=before[i];
                material.tiling=glm::clamp(scale,glm::vec2(.001f),glm::vec2(10000.f));
            }
        };
        drawTextureScale();
        if(shader.model!=MaterialShading::Model::Diamond){
            EditWidgets::Combo(EditorPresentation::label("presentation/MaterialEditor/text/透明模式","透明模式").c_str(),&material.alphaMode,"不透明\0裁切\0混合\0");
            if(material.alphaMode!=0)EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/不透明度","不透明度").c_str(),&material.opacity,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/不透明度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/不透明度/maximum/1",1));
            if(material.alphaMode==1)EditWidgets::SliderFloat(EditorPresentation::label("presentation/MaterialEditor/text/裁切阈值","裁切阈值").c_str(),&material.alphaCutoff,EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/裁切阈值/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/裁切阈值/maximum/1",1));
        }
        CheckboxFlow flags(flowCheckboxes);flags.next("双面");
        EditWidgets::Checkbox(EditorPresentation::label("presentation/MaterialEditor/text/双面","双面").c_str(),&material.doubleSided);
        {flags.next("无光照");EditWidgets::Checkbox(EditorPresentation::label("presentation/MaterialEditor/text/无光照","无光照").c_str(),&material.unlit);}
        EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MaterialEditor/text/自发光颜色","自发光颜色").c_str(),&material.emissiveColor.x,ImGuiColorEditFlags_Float);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/自发光强度","自发光强度").c_str(),&material.emissiveStrength,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/speed/1",.01f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/自发光强度/maximum/1",1000),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        if(shader.model==MaterialShading::Model::Pbr||shader.model==MaterialShading::Model::Classic)EditWidgets::DragFloat(EditorPresentation::label("presentation/MaterialEditor/text/环境光","环境光").c_str(),&material.ambient,EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/speed/1",.005f),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/minimum/1",0),EditorPresentation::number<float>("presentation/MaterialEditor/DragFloat/环境光/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    }
};
} // namespace engine
