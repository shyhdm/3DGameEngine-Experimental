#pragma once
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/ScaleEditor.h"
#include "Scene/Scene.h"

namespace engine {
class SoftBodyProperties final : private PropertyWidgets {
public:
    static bool draw(Scene& scene,Object& object,std::string& scaleError,void (*holdScale)(Scene&,Object&)) {
        return drawBody(*object.softBody,scaleError,[&]{holdScale(scene,object);});
    }
    template<class Hold> static bool drawBody(SoftBody& body,std::string& scaleError,Hold&& holdScale) {
        Transform transform{body.GetPosition(),body.GetRotation(),body.GetScaleXYZ()};bool changed=editVector("位置",transform.position);
        changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*.60f);
        bool scaling=false;const bool scaleChanged=ScaleEditor::draw("缩放",transform.scale,false,false,&scaling);
        if(scaling||scaleChanged){holdScale();transform.rotationDegrees=body.GetRotation();}
        changed|=scaleChanged;
        const bool physicsOpen=ImGui::CollapsingHeader("物理参数",ImGuiTreeNodeFlags_DefaultOpen);
        try {if(changed)body.SetTransform(transform.position,transform.rotationDegrees,transform.scale);if(physicsOpen){float mass=body.GetMass();if(editFloat("质量（kg）",mass,.001f,1000000.f,.1f))body.SetMass(mass);}scaleError.clear();}
        catch(const std::exception& e){scaleError=e.what();}
        if(!scaleError.empty())ImGui::TextWrapped("%s",scaleError.c_str());
        if(physicsOpen){
            float linearDamping=body.GetActor().getLinearDamping();
            if(editFloat("线性阻尼",linearDamping,0,1000))body.SetLinearDamping(linearDamping);
            readOnlyText("状态",body.IsEditorMoving()?"编辑中":(!body.GetActor().getScene()||body.GetActor().isSleeping()?"休眠":"活动"));
            float friction=body.GetPhysicalMaterial().getDynamicFriction();
            if(editFloat("动摩擦",friction,0,1000))body.SetDynamicFriction(friction);
            float stiffness=body.GetBaseStiffness(),poisson=body.GetPhysicalMaterial().getPoissons();
            bool materialChanged=editFloat("硬度",stiffness,.001f,10,.005f);materialChanged|=editFloat("泊松比",poisson,0,.49f,.01f);
            if(materialChanged)body.SetMaterial(stiffness,poisson);
            float elasticityDamping=body.GetPhysicalMaterial().getElasticityDamping();
            if(editFloat("弹性阻尼",elasticityDamping,0,1000))body.SetElasticityDamping(elasticityDamping);
        }
        return physicsOpen;
    }

};
} // namespace engine
