#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Physics/RigidBody/RigidBody.h"
#include "Editor/EditorHistory.h"
#include <imgui.h>
namespace engine {
class CollisionEditor final {
public:
    static bool draw(CollisionSettings& value,bool primitive=false,bool authored=false) {
        const char* names[]={"无碰撞","单凸包","多凸包分解","基础形状","模型自带碰撞"};
        bool changed=false;
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/CollisionEditor/text/碰撞生成方式","碰撞生成方式").c_str(),names[static_cast<int>(value.mode)])) {
            for(int i=0;i<5;++i) {
                if((i==3&&!primitive)||(i==4&&!authored))continue;
                if(ImGui::Selectable(names[i],static_cast<int>(value.mode)==i)){EditorHistory::touch();value.mode=static_cast<CollisionMode>(i);changed=true;}
            }
            ImGui::EndCombo();
        }
        if(value.mode==CollisionMode::SingleConvex||value.mode==CollisionMode::Decomposition) {
            EditWidgets::DragInt(EditorPresentation::label("presentation/CollisionEditor/text/凸包顶点上限","凸包顶点上限").c_str(),&value.maxVertices,EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包顶点上限/speed/1",1),EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包顶点上限/minimum/1",4),EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包顶点上限/maximum/1",255),"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
        }
        if(value.mode==CollisionMode::Decomposition) {
            EditWidgets::DragInt(EditorPresentation::label("presentation/CollisionEditor/text/凸包数量上限","凸包数量上限").c_str(),&value.maxHulls,EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包数量上限/speed/1",1),EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包数量上限/minimum/1",1),EditorPresentation::number("presentation/CollisionEditor/DragInt/凸包数量上限/maximum/1",128),"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
            changed|=EditWidgets::Combo(EditorPresentation::label("presentation/CollisionEditor/text/精细度","精细度").c_str(),&value.quality,"低\0中\0高\0");
        }
        return changed;
    }
    static void body(RigidBody& body,Scene* scene=nullptr,Object::Id owner=0,std::size_t node=Scene::noNode) {
        if(!body.supportsCollisionGeneration())return;
        // Keep the edit draft while a slider is active; submit only on release.
        ImGui::PushID(&body);
        auto& draft=currentDraft();
        if(draft.owner!=&body||draft.actor!=body.GetActor()){draft=Draft{};draft.owner=&body;draft.actor=body.GetActor();}
        if(!draft.editing)draft.value=body.collisionSettings();
        const auto before=draft.value;
        if(draw(draft.value,body.hasPrimitiveCollision(),body.hasAuthoredCollision())) {
            try {EditorHistory::touch();body.requestCollision(draft.value);draft.error.clear();}
            catch(const std::exception& e){draft.error=e.what();}
        }
        if(draft.value.mode==CollisionMode::Primitive&&body.hasPrimitiveCollision()) {
            int shape=static_cast<int>(body.collisionShape());
            if(EditWidgets::Combo(EditorPresentation::label("presentation/CollisionEditor/text/基础碰撞体","基础碰撞体").c_str(),&shape,"方盒\0球体\0平面\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0"))try{body.SetCollisionShape(static_cast<BodyShape>(shape));draft.error.clear();}catch(const std::exception& e){draft.error=e.what();}
        }
        if(scene&&owner&&!(before==draft.value)) {
            EditorHistory::record("collision-draft:"+std::to_string(owner)+":"+std::to_string(node),before,draft.value,[scene,owner,node](CollisionSettings value){
                auto* object=scene->findObject(owner);if(!object)return;
                RigidBody* target=object->body.get();
                if(node!=Scene::noNode&&object->assembly) {
                    target=nullptr;
                    for(const auto& part:object->assembly->parts())if(part.node==node){target=part.body.get();break;}
                }
                if(!target)return;
                if(!(value==target->collisionSettings()))target->requestCollision(value);
                auto& draft=currentDraft();draft=Draft{};draft.owner=target;draft.actor=target->GetActor();draft.value=value;
            },20);
        }
        draft.editing=ImGui::IsAnyItemActive();
        if(body.collisionPending())ImGui::TextUnformatted(EditorPresentation::text("presentation/CollisionEditor/text/正在生成碰撞网格…","正在生成碰撞网格…").c_str());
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
