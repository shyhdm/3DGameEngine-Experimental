#pragma once
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/MaterialEditor.h"
#include "Imgui/CheckboxFlow.h"
#include "Scene/Scene.h"

namespace engine {
class MeshProperties final : private PropertyWidgets {
public:
    static void materialSlots(Object& object,bool pbr,std::size_t node=Scene::noNode) {
        auto& mesh=*object.meshRenderer;
        for(std::size_t i=0;i<mesh.materialSlots.size();++i) {
            const auto& source=mesh.importedModel->parts[i];
            if(node!=Scene::noNode&&source.node!=node)continue;
            auto& slot=mesh.materialSlots[i];ImGui::PushID(static_cast<int>(i));
            if(ImGui::TreeNodeEx("MaterialSlot",ImGuiTreeNodeFlags_DefaultOpen,"%s",source.material.name.c_str())) {
                MaterialEditor::draw(slot.material,slot.color,slot.surface,pbr,&source,true);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    static void animationControls(Object& object) {
        if(!object.meshRenderer||!object.meshRenderer->importedModel||!object.meshRenderer->importedModel->animation)return;
        auto& mesh=*object.meshRenderer;const auto& clips=mesh.importedModel->animation->clips;if(clips.empty())return;
        if(!ImGui::CollapsingHeader("动画参数",ImGuiTreeNodeFlags_DefaultOpen))return;
        auto& settings=mesh.animator;const auto index=std::clamp(settings.clip,0,int(clips.size())-1);
        if(ImGui::BeginCombo("动画",clips[index].name.c_str())) {for(std::size_t i=0;i<clips.size();++i)if(ImGui::Selectable(clips[i].name.c_str(),int(i)==index)){EditorHistory::touch(&object);settings.clip=int(i);settings.seek=0;++settings.seekSerial;}ImGui::EndCombo();}
        CheckboxFlow flags;flags.next("播放");EditWidgets::Checkbox("播放",&settings.playing);flags.next("循环");EditWidgets::Checkbox("循环",&settings.loop);
        EditWidgets::DragFloat("播放速度",&settings.speed,.01f,0.f,4.f);
        auto* pose=mesh.pose();float time=pose?pose->time:0;
        if(ImGui::SliderFloat("动画时间",&time,0,clips[index].duration,"%.2f s")){EditorHistory::touch(&object);settings.seek=time;++settings.seekSerial;mesh.pose();}
    }
    static void draw(Object& object,bool pbr,Scene* scene=nullptr) {
        if(object.meshRenderer) {
            ImGui::PushID("MeshRenderer");
            auto& mesh=*object.meshRenderer;
            if(!object.body&&!object.softBody&&!object.camera) {
                auto transform=object.transform();
                bool changed=editVector("位置",transform.position);
                changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
                changed|=editVector("缩放",transform.scale);
                if(changed){if(scene&&object.assembly)for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);object.setTransform(transform);}
            }
            if(ImGui::CollapsingHeader("材质参数",ImGuiTreeNodeFlags_DefaultOpen)){
                if(mesh.importedModel&&!mesh.importedModel->parts.empty()) {
                    EditWidgets::ColorEdit3("整体颜色",&mesh.color.x,ImGuiColorEditFlags_Float);
                    if(!object.assembly)materialSlots(object,pbr);
                } else MaterialEditor::draw(mesh.material,mesh.color,mesh.surface,pbr,nullptr,true);
            }
            ImGui::PopID();
        } else if(!object.body&&!object.softBody&&!object.camera&&!object.light&&!object.pointLight&&!object.spotLight) {
            auto transform=object.transform();
            bool changed=editVector("位置",transform.position);
            changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
            changed|=editVector("缩放",transform.scale);
            if(changed){if(scene&&object.assembly)for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);object.setTransform(transform);}
        }

        animationControls(object);
    }

};
} // namespace engine
