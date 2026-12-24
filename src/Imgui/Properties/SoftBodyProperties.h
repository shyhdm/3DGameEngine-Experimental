#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/ScaleEditor.h"
#include "Scene/Scene.h"
#include "Physics/SoftBody/SoftMaterialPreset.h"
#include <string_view>

namespace engine {
class SoftBodyProperties final : private PropertyWidgets {
    static void drawMaterial(SoftBody& body){
        const auto& material=body.GetPhysicalMaterial();
        const auto* current=findSoftMaterial(body.GetBaseStiffness(),material.getPoissons(),material.getElasticityDamping());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*.60f);
        if(ImGui::BeginCombo("物理材质",current?current->name:"自定义")){
            for(const auto& preset:softMaterialPresets){
                if(ImGui::Selectable(preset.name,current==&preset)&&current!=&preset){
                    EditorHistory::touch();
                    preset.apply(body);
                }
                if(current==&preset)ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if(EditWidgets::resetRequested()){
            const SoftBody::Snapshot defaults{};
            if(body.GetBaseStiffness()!=defaults.stiffness||material.getPoissons()!=defaults.poisson||material.getElasticityDamping()!=defaults.elasticityDamping){
                EditorHistory::touch();
                body.SetMaterial(defaults.stiffness,defaults.poisson);
                body.SetElasticityDamping(defaults.elasticityDamping);
            }
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("预设只修改硬度、泊松比和弹性阻尼。手动调整可自定义。");
    }
public:
    static bool draw(Scene& scene,Object& object,std::string& scaleError,void (*holdScale)(Scene&,Object&)) {
        return drawBody(*object.softBody,scaleError,[&]{holdScale(scene,object);});
    }
    template<class Hold> static bool drawBody(SoftBody& body,std::string& scaleError,Hold&& holdScale) {
        static const SoftBody::Snapshot initial{};
        Transform transform{body.GetPosition(),body.GetRotation(),body.GetScaleXYZ()};bool changed=editVector("位置",transform.position);
        changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/SoftBodyProperties/SetNextItemWidth/layout/width/1",.60f));
        bool scaling=false;const bool scaleChanged=ScaleEditor::draw("缩放",transform.scale,false,false,&scaling);
        if(scaling||scaleChanged){holdScale();transform.rotationDegrees=body.GetRotation();}
        changed|=scaleChanged;
        const bool physicsOpen=ImGui::CollapsingHeader(EditorPresentation::label("presentation/SoftBodyProperties/text/物理参数","物理参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen);
        if(physicsOpen)drawMaterial(body);
        try {if(changed)body.SetTransform(transform.position,transform.rotationDegrees,transform.scale);if(physicsOpen&&!EditorCode::draw){float mass=body.GetMass();if(editFloat("质量（kg）",mass,initial.mass,.001f,1000000.f,.1f))body.SetMass(mass);}scaleError.clear();}
        catch(const std::exception& e){scaleError=e.what();}
        if(!scaleError.empty())ImGui::TextWrapped("%s",scaleError.c_str());
        const auto livePhysics=[&](const char* raw){
            const std::string_view key=raw;
            if(key=="mass"){float value=body.GetMass();if(editFloat("质量（kg）",value,initial.mass,.001f,1000000,.1f)){try{body.SetMass(value);scaleError.clear();}catch(const std::exception& e){scaleError=e.what();}}}
            else if(key=="linearDamping"){float value=body.GetActor().getLinearDamping();if(editFloat("线性阻尼",value,initial.linearDamping,0,1000))body.SetLinearDamping(value);}
            else if(key=="state")readOnlyText("状态",body.IsEditorMoving()?"编辑中":(!body.GetActor().getScene()||body.GetActor().isSleeping()?"休眠":"活动"));
            else if(key=="dynamicFriction"){float value=body.GetPhysicalMaterial().getDynamicFriction();if(editFloat("动摩擦",value,initial.dynamicFriction,0,1000))body.SetDynamicFriction(value);}
            else if(key=="stiffness"){float value=body.GetBaseStiffness();if(editFloat("硬度",value,initial.stiffness,.001f,10,.005f))body.SetMaterial(value,body.GetPhysicalMaterial().getPoissons());}
            else if(key=="poisson"){float value=body.GetPhysicalMaterial().getPoissons();if(editFloat("泊松比",value,initial.poisson,0,.49f,.01f))body.SetMaterial(body.GetBaseStiffness(),value);}
            else if(key=="elasticityDamping"){float value=body.GetPhysicalMaterial().getElasticityDamping();if(editFloat("弹性阻尼",value,initial.elasticityDamping,0,1000))body.SetElasticityDamping(value);}
            return true;
        };
        if(physicsOpen&&EditorCode::panel("softPhysics",livePhysics))return true;
        if(physicsOpen){
            float linearDamping=body.GetActor().getLinearDamping();
            if(editFloat("线性阻尼",linearDamping,initial.linearDamping,0,1000))body.SetLinearDamping(linearDamping);
            readOnlyText("状态",body.IsEditorMoving()?"编辑中":(!body.GetActor().getScene()||body.GetActor().isSleeping()?"休眠":"活动"));
            float friction=body.GetPhysicalMaterial().getDynamicFriction();
            if(editFloat("动摩擦",friction,initial.dynamicFriction,0,1000))body.SetDynamicFriction(friction);
            float stiffness=body.GetBaseStiffness(),poisson=body.GetPhysicalMaterial().getPoissons();
            bool materialChanged=editFloat("硬度",stiffness,initial.stiffness,.001f,10,.005f);materialChanged|=editFloat("泊松比",poisson,initial.poisson,0,.49f,.01f);
            if(materialChanged)body.SetMaterial(stiffness,poisson);
            float elasticityDamping=body.GetPhysicalMaterial().getElasticityDamping();
            if(editFloat("弹性阻尼",elasticityDamping,initial.elasticityDamping,0,1000))body.SetElasticityDamping(elasticityDamping);
        }
        return physicsOpen;
    }

};
} // namespace engine
