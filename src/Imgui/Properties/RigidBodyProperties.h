#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/ScaleEditor.h"
#include "Imgui/TerrainPanel.h"
#include <string_view>

namespace engine {
class RigidBodyProperties final : private PropertyWidgets {
public:
    static bool draw(RigidBody& body,std::string& scaleError,bool editablePose=true,bool anchor=false,Object* scaleOwner=nullptr,bool disableScale=false,Scene* scene=nullptr,bool* terrainPomShadows=nullptr) {
        ImGui::PushID("RigidBody");
        auto p=body.GetProperties();
        if(editablePose) {
            if(editVector("位置",p.position)) body.SetPose(p.position,p.rotationDegrees);
            if(editVector("旋转（度）",p.rotationDegrees,0.5f)) body.SetPose(p.position,p.rotationDegrees);
        } else {readOnlyVector("位置",p.position);readOnlyVector("旋转（度）",p.rotationDegrees); }
        if(scaleOwner) {
            auto transform=scaleOwner->transform();
            const bool ground=scaleOwner->meshRenderer&&scaleOwner->meshRenderer->groundSlab;
            ImGui::BeginDisabled(disableScale);
            if(scene&&scaleOwner->meshRenderer&&scaleOwner->meshRenderer->terrainEnabled)TerrainPanel::dimensions(*scene,*scaleOwner);
            else if(ScaleEditor::draw(ground?"尺寸（米）":"缩放",transform.scale,false,ground,nullptr,ground?glm::vec3(20):glm::vec3(1))) {
                try {scaleOwner->setTransform(transform);scaleError.clear();}
                catch(const std::exception& e){scaleError=e.what();}
            }
            ImGui::EndDisabled();
            if(!scaleError.empty())ImGui::TextWrapped("%s",scaleError.c_str());
        } else readOnlyVector("缩放",p.scale);
        if(scene&&scaleOwner)TerrainPanel::draw(*scene,*scaleOwner,terrainPomShadows);
        bool physicsOpen=false;
        const auto livePhysics=[&](const char* raw){
            const std::string_view key=raw;
            if(key=="physicsGroup")return physicsOpen=!anchor&&ImGui::CollapsingHeader(EditorPresentation::label("presentation/RigidBodyProperties/text/物理参数","物理参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen);
            if(key=="dynamic")return !p.isStatic&&!anchor;
            if(key=="mass"){if(editFloat("质量（kg）",p.mass,[&]{return body.DefaultMass();},.001f,1000000,.1f))body.SetMass(p.mass);}
            else if(key=="velocity"){if(editVector("线速度",p.velocity))body.SetVelocity(p.velocity);}
            else if(key=="angularVelocity"){if(editVector("角速度（rad/s）",p.angularVelocity))body.SetAngularVelocity(p.angularVelocity);}
            else if(key=="linearDamping"){if(editFloat("线性阻尼",p.linearDamping,PhysicsDefaults::linearDamping,0,1000))body.SetDamping(p.linearDamping,p.angularDamping);}
            else if(key=="angularDamping"){if(editFloat("角阻尼",p.angularDamping,PhysicsDefaults::angularDamping,0,1000))body.SetDamping(p.linearDamping,p.angularDamping);}
            else if(key=="state")readOnlyText("状态",p.sleeping?"休眠":"活动");
            else {bool changed=false;if(key=="staticFriction")changed=editFloat("静摩擦",p.staticFriction,PhysicsDefaults::staticFriction,0,1000);
                else if(key=="dynamicFriction")changed=editFloat("动摩擦",p.dynamicFriction,PhysicsDefaults::dynamicFriction,0,1000);
                else if(key=="restitution")changed=editFloat("恢复系数",p.restitution,PhysicsDefaults::restitution,0,1);
                if(changed)body.SetMaterial(p.staticFriction,p.dynamicFriction,p.restitution);}
            return true;
        };
        if(EditorCode::panel("rigidPhysics",livePhysics)){ImGui::PopID();return physicsOpen;}
        if(anchor||!ImGui::CollapsingHeader(EditorPresentation::label("presentation/RigidBodyProperties/text/物理参数","物理参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){ImGui::PopID();return false;}
        if(!p.isStatic&&!anchor) {
            if(editFloat("质量（kg）",p.mass,[&]{return body.DefaultMass();},0.001f,1000000.0f,0.1f)) body.SetMass(p.mass);
            if(editVector("线速度",p.velocity)) body.SetVelocity(p.velocity);
            if(editVector("角速度（rad/s）",p.angularVelocity)) body.SetAngularVelocity(p.angularVelocity);
            bool damping=editFloat("线性阻尼",p.linearDamping,PhysicsDefaults::linearDamping,0,1000);
            damping|=editFloat("角阻尼",p.angularDamping,PhysicsDefaults::angularDamping,0,1000);
            if(damping) body.SetDamping(p.linearDamping,p.angularDamping);
            readOnlyText("状态",p.sleeping?"休眠":"活动");
        }
        if(!anchor) {
            bool material=editFloat("静摩擦",p.staticFriction,PhysicsDefaults::staticFriction,0,1000);
            material|=editFloat("动摩擦",p.dynamicFriction,PhysicsDefaults::dynamicFriction,0,1000);
            material|=editFloat("恢复系数",p.restitution,PhysicsDefaults::restitution,0,1);
            if(material) body.SetMaterial(p.staticFriction,p.dynamicFriction,p.restitution);
        }
        ImGui::PopID();return true;
    }

};
} // namespace engine
