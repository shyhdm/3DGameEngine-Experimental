#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/Properties/PropertyWidgets.h"
#include "Imgui/MaterialEditor.h"
#include "Imgui/CheckboxFlow.h"
#include "Imgui/Properties/InspectorTarget.h"
#include "Editor/SelectionMaterials.h"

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
        if(EditWidgets::resetOnRightClick(settings.clip,0)){settings.seek=0;++settings.seekSerial;}
        CheckboxFlow flags;flags.next("播放");EditWidgets::parameter(settings.playing,AnimatorSettings{}.playing,EditWidgets::Checkbox(EditorPresentation::label("presentation/MeshProperties/text/播放","播放").c_str(),&settings.playing));flags.next("循环");EditWidgets::parameter(settings.loop,AnimatorSettings{}.loop,EditWidgets::Checkbox(EditorPresentation::label("presentation/MeshProperties/text/循环","循环").c_str(),&settings.loop));
        EditWidgets::parameter(settings.speed,AnimatorSettings{}.speed,EditWidgets::DragFloat(EditorPresentation::label("presentation/MeshProperties/text/播放速度","播放速度").c_str(),&settings.speed,EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/speed/1",.01f),EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/minimum/1",0.f),EditorPresentation::number<float>("presentation/MeshProperties/DragFloat/播放速度/maximum/1",4.f)));
        auto* pose=mesh.pose();float time=pose?pose->time:0;
        if(EditWidgets::parameter(time,0.f,ImGui::SliderFloat(EditorPresentation::label("presentation/MeshProperties/text/动画时间","动画时间").c_str(),&time,EditorPresentation::number<float>("presentation/MeshProperties/SliderFloat/动画时间/minimum/1",0),clips[index].duration,"%.2f s"))){EditorHistory::touch(&object);settings.seek=time;++settings.seekSerial;mesh.pose();}
    }
    static void transformControls(Object& object,Scene* scene=nullptr){
        auto transform=object.transform();bool changed=editVector("位置",transform.position);changed|=editVector("旋转（度）",transform.rotationDegrees,.5f);changed|=editVector("缩放",transform.scale,.05f,glm::vec3(1));
        if(changed){if(scene&&object.assembly)for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);object.setTransform(transform);}
    }
    static void sharedMaterial(const std::vector<SelectionMaterials::Target>& slots,bool pbr){
        const auto& first=slots.front();
        const auto* original=first.original;
        const auto* local=original?nullptr:Prefab::localMaterial(*first.object);
        bool soft=false;
        for(const auto& slot:slots){
            soft|=bool(slot.object->softBody);
            if(local){
                const auto* other=slot.original?nullptr:Prefab::localMaterial(*slot.object);
                if(!other||other->material!=local->material||other->color!=local->color||other->surface!=local->surface)local=nullptr;
            }
            // Never offer a source-specific preset or variant from just one child.
            if(original){
                const auto* other=slot.original;
                if(!other||other->material!=original->material||other->color!=original->color||
                   !std::equal(original->variants.begin(),original->variants.end(),other->variants.begin(),other->variants.end(),
                    [](const auto& a,const auto& b){return a.name==b.name&&a.material==b.material&&a.color==b.color;}))original=nullptr;
            }
        }
        ImGui::PushID("SharedChildMaterial");
        SelectionMaterials::editShared(slots,[&](MaterialSlot& draft){
            MaterialEditor::draw(draft.material,draft.color,draft.surface,pbr,original,true,soft,nullptr,local);
        });
        ImGui::PopID();
    }
    static void draw(const InspectorTarget& target) {
        auto& object=target.owner;
        const bool pbr=target.pbr();
        auto* scene=&target.scene;
        if(target.part){
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/ObjectPanels/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen))
                materialSlots(object,pbr,target.part->node);
            return;
        }
        const auto shared=SelectionMaterials::sharedChildren(*scene,object);
        if(object.meshRenderer) {
            ImGui::PushID("MeshRenderer");
            auto& mesh=*object.meshRenderer;
            if(target.plainTransform())transformControls(object,scene);
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/MeshProperties/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)){
                if(mesh.importedModel&&!mesh.importedModel->parts.empty()) {
                    EditWidgets::parameter(mesh.color,glm::vec3(1),EditWidgets::ColorEdit3(EditorPresentation::label("presentation/MeshProperties/text/整体颜色","整体颜色").c_str(),&mesh.color.x,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_NoOptions));
                    if(!object.assembly)materialSlots(object,pbr);
                    else if(!shared.empty())sharedMaterial(shared,pbr);
                } else MaterialEditor::draw(mesh.material,mesh.color,mesh.surface,pbr,nullptr,true,bool(object.softBody),nullptr,Prefab::localMaterial(object));
            }
            ImGui::PopID();
        } else if(target.plainTransform()) {
            auto transform=object.transform();
            bool changed=editVector("位置",transform.position);
            changed|=editVector("旋转（度）",transform.rotationDegrees,0.5f);
            changed|=editVector("缩放",transform.scale,.05f,glm::vec3(1));
            if(changed&&scene){
                transform.scale=glm::clamp(transform.scale,glm::vec3(.001f),glm::vec3(1000000));
                EditorHistory::touch(&object);
                for(auto* child:scene->descendants(object.id()))EditorHistory::touch(child);
                scene->setEditorTransform(object,transform);
            }else if(changed)object.setTransform(transform);
        }

        if(!object.assembly&&!shared.empty()){
            // A mesh parent still owns its own editor; keep it separate from the descendants.
            const auto title=object.meshRenderer?std::string("子对象材质参数"):
                EditorPresentation::label("presentation/MeshProperties/text/材质参数","材质参数");
            if(ImGui::CollapsingHeader(title.c_str(),ImGuiTreeNodeFlags_DefaultOpen))sharedMaterial(shared,pbr);
        }
        animationControls(object);
    }

};
} // namespace engine
