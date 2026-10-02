#pragma once
#include "Physics/RigidBody.h"
#include <imgui.h>
namespace engine {
class CollisionEditor final {
public:
    static bool draw(CollisionSettings& value,bool primitive=false,bool authored=false) {
        const char* names[]={"无碰撞","单凸包","多凸包分解","基础形状","模型自带碰撞"};
        bool changed=false;
        if(ImGui::BeginCombo("碰撞生成方式",names[static_cast<int>(value.mode)])) {
            for(int i=0;i<5;++i) {
                if((i==3&&!primitive)||(i==4&&!authored))continue;
                if(ImGui::Selectable(names[i],static_cast<int>(value.mode)==i)){value.mode=static_cast<CollisionMode>(i);changed=true;}
            }
            ImGui::EndCombo();
        }
        if(value.mode==CollisionMode::SingleConvex||value.mode==CollisionMode::Decomposition) {
            ImGui::DragInt("凸包顶点上限",&value.maxVertices,1,4,255,"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
        }
        if(value.mode==CollisionMode::Decomposition) {
            ImGui::DragInt("凸包数量上限",&value.maxHulls,1,1,128,"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
            changed|=ImGui::Combo("精细度",&value.quality,"低\0中\0高\0");
        }
        return changed;
    }
    static void body(RigidBody& body) {
        if(!body.supportsCollisionGeneration())return;
        // Keep the edit draft while a slider is active; submit only on release.
        ImGui::PushID(&body);
        auto& draft=currentDraft();
        if(draft.owner!=&body||draft.actor!=body.GetActor()){draft=Draft{};draft.owner=&body;draft.actor=body.GetActor();}
        if(!draft.editing)draft.value=body.collisionSettings();
        if(draw(draft.value,body.hasPrimitiveCollision(),body.hasAuthoredCollision())) {
            try {body.requestCollision(draft.value);draft.error.clear();}
            catch(const std::exception& e){draft.error=e.what();}
        }
        if(draft.value.mode==CollisionMode::Primitive&&body.hasPrimitiveCollision()) {
            int shape=static_cast<int>(body.collisionShape());
            if(ImGui::Combo("基础碰撞体",&shape,"方盒\0球体\0平面\0圆柱\0圆锥\0胶囊\0圆环\0"))try{body.SetCollisionShape(static_cast<BodyShape>(shape));draft.error.clear();}catch(const std::exception& e){draft.error=e.what();}
        }
        draft.editing=ImGui::IsAnyItemActive();
        if(body.collisionPending())ImGui::TextUnformatted("正在生成碰撞网格…");
        else if(body.collisionSettings().mode==CollisionMode::Decomposition)ImGui::Text("已生成 %u 个凸包",body.GetActor()->getNbShapes());
        if(!body.collisionError().empty())ImGui::TextWrapped("%s",body.collisionError().c_str());
        if(!draft.error.empty())ImGui::TextWrapped("%s",draft.error.c_str());
        ImGui::PopID();
    }
private:
    struct Draft {const RigidBody* owner=nullptr;const physx::PxRigidActor* actor=nullptr;CollisionSettings value;bool editing=false;std::string error;};
    static Draft& currentDraft(){static Draft value;return value;}

};
}
