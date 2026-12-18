#pragma once
#include "Core/EditorPresentation.h"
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
                MaterialEditor::draw(slot.material,slot.color,slot.surface,pbr,&source,true,bool(object.softBody));
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    static void animationControls(Object& object) {
        if(!object.meshRenderer||!object.meshRenderer->importedModel||!object.meshRenderer->importedModel->animation)return;
        auto& mesh=*object.meshRenderer;const auto& clips=mesh.importedModel->animation->clips;if(clips.empty())return;
        if(!ImGui::CollapsingHeader(EditorPresentation::label("presentation/MeshProperties/text/动画参数","动画参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen))return;
        auto& settings=mesh.animator;const auto index=std::clamp(settings.clip,0,int(clips.size())-1);
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/MeshProperties/text/动画","动画").c_str(),clips[index].name.c_str())) {for(std::size_t i=0;i<clips.size();++i)if(ImGui::Selectable(clips[i].name.c_str(),int(i)==index)){EditorHistory::touch(&object);settings.clip=int(i);settings.seek=0;++settings.seekSerial;}ImGui::EndCombo();}
        CheckboxFlow flags;flags.next("播放");EditWidgets::Checkbox(EditorPresentation::label("presentation/MeshProperties/text/播放","播放").c_str(),&settings.playing);flags.next("循环");EditWidgets::Checkbox(EditorPresentation::label("presentation/MeshProperties/text/循环","循环").c_str(),&settings.loop);
        EditWidgets::DragFloat(EditorPresentation::label("presentation/MeshProperties/text/播放速度","播放速度").c_str(),&settings.speed,EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/speed/1",.01f),EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/minimum/1",0.f),EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/maximum/1",4.f));
        auto* pose=mesh.pose();float time=pose?pose->time:0;
        if(ImGui::SliderFloat(EditorPresentation::label("presentation/MeshProperties/text/动画时间","动画时间").c_str(),&time,EditorPresentation::number<float>("presentation/MeshProperties/SliderFloat/动画时间/minimum/1",0),clips[index].duration,"%.2f s")){EditorHistory::touch(&object);settings.seek=time;++settings.seekSerial;mesh.pose();}
    }
    static void transformControls(Object& object,Scene* scene=nullptr){
        auto transform=object.transform();bool changed=editVector("位置",transform.position);changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);changed|=editVector("缩放",transform.scale);
        if(changed){if(scene&&object.assembly)for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);object.setTransform(transform);}
    }
    static void draw(Object& object,bool pbr,Scene* scene=nullptr) {
        if(object.meshRenderer) {
            ImGui::PushID("MeshRenderer");
            auto& mesh=*object.meshRenderer;
            if(!object.hasSurface()&&!object.body&&!object.softBody&&!object.camera&&!object.player) {
                auto transform=object.transform();
                bool changed=editVector("位置",transform.position);
                changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
                changed|=editVector("缩放",transform.scale);
                if(changed){if(scene&&object.assembly)for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);object.setTransform(transform);}
            }
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/MeshProperties/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){
                if(mesh.importedModel&&!mesh.importedModel->parts.empty()) {
                    EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MeshProperties/text/整体颜色","整体颜色").c_str(),&mesh.color.x,ImGuiColorEditFlags_Float);
                    if(!object.assembly)materialSlots(object,pbr);
                } else MaterialEditor::draw(mesh.material,mesh.color,mesh.surface,pbr,nullptr,true,bool(object.softBody),nullptr,Prefab::localMaterial(mesh.modelLabel,object.hasSurface()));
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
