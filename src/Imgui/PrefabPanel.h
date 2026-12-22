#pragma once
#include "Core/EditorPresentation.h"
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include "Imgui/PrefabPreview.h"
#include <imgui.h>
#include <string>
#include <cstring>
#include <exception>
#include <cstdio>
#include <cfloat>

namespace engine {
class PrefabPanel final {
public:
    void drawPreview(const RenderSettings& settings,const PreviewIllumination& illumination={}) { preview_.draw(settings.lightingModel,settings.lighting().exposureEV,settings.lighting().environmentStrength,settings.rayTracing,settings.rayParameters,settings.caustics,settings.bloom,illumination); }
    void draw(Scene* scene) {
        const auto& prefabs=Prefab::all();
        ImGui::Text("%s %zu",EditorPresentation::text("presentation/PrefabPanel/title","Prefabs:").c_str(),prefabs.size());
        if(!copyError_.empty())ImGui::TextWrapped("%s",copyError_.c_str());
        ImGui::Separator();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if(ImGui::InputTextWithHint("##PrefabSearch",EditorPresentation::text("presentation/PrefabPanel/searchHint","搜索").c_str(),filter_.InputBuf,IM_ARRAYSIZE(filter_.InputBuf)))filter_.Build();
        if(ImGui::BeginChild("PrefabObjects",ImVec2(0,0))) {
            const auto drawPrefab=[&](const Prefab& prefab) {
                ImGui::PushID(prefab.templateId.c_str());
                if(ImGui::Selectable(prefab.name.c_str(),selected_==prefab.name,ImGuiSelectableFlags_AllowDoubleClick)) {
                    selected_=prefab.name;
                    if(ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) preview_.open(prefab);
                }
                if(ImGui::IsItemHovered())TextureResources::prepareModel(prefab);
                if(ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
                    ImGui::SetDragDropPayload("ENGINE_PREFAB",prefab.name.c_str(),prefab.name.size()+1);
                    ImGui::EndDragDropSource();
                }
                ImGui::PopID();
            };
            const auto drawGenerators=[&]{
                if(scene&&!scene->particleGeneratorTypes().empty()&&(filter_.PassFilter("粒子生成器")||
                   std::any_of(scene->particleGeneratorTypes().begin(),scene->particleGeneratorTypes().end(),
                       [&](const auto& t){return filter_.PassFilter(t.name.c_str());}))){
                    if(filter_.IsActive())ImGui::SetNextItemOpen(true,ImGuiCond_Always);
                    if(ImGui::TreeNode("粒子生成器")){
                        for(const auto& type:scene->particleGeneratorTypes())if(
                            (filter_.PassFilter(type.name.c_str())||filter_.PassFilter("粒子生成器"))){
                            if(ImGui::Selectable(type.name.c_str(),selected_==type.id))selected_=type.id;
                            if(ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)){
                                ImGui::SetDragDropPayload("ENGINE_PREFAB",type.id.c_str(),type.id.size()+1);
                                ImGui::EndDragDropSource();
                            }
                        }
                        ImGui::TreePop();
                    }
                }
            };
            bool generatorsDrawn=false;
            // Walk the flattened Lua list in place, preserving group boundaries and order.
            for(std::size_t i=0;i<prefabs.size();) {
                const auto& first=prefabs[i];
                if(first.groupId==0) {
                    if(filter_.PassFilter(first.name.c_str()))drawPrefab(first);
                    ++i;continue;
                }
                if(!generatorsDrawn&&first.group=="Example Models"){
                    drawGenerators();
                    generatorsDrawn=true;
                }
                auto end=i+1;
                while(end<prefabs.size()&&prefabs[end].groupId==first.groupId)++end;
                bool visible=false;
                for(auto j=i;j<end;++j)visible|=filter_.PassFilter(prefabs[j].name.c_str());
                if(visible) {
                    ImGui::PushID(first.templateId.c_str());
                    // Search does not change the normal collapse state.
                    ImGui::PushID(filter_.IsActive()?"Search":"Browse");
                    if(filter_.IsActive())ImGui::SetNextItemOpen(true,ImGuiCond_Always);
                    if(ImGui::TreeNode(first.group.c_str())) {
                        for(auto j=i;j<end;++j)
                            if(filter_.PassFilter(prefabs[j].name.c_str()))drawPrefab(prefabs[j]);
                        ImGui::TreePop();
                    }
                    ImGui::PopID();ImGui::PopID();
                }
                i=end;
            }
            if(!generatorsDrawn)drawGenerators();
        }
        ImGui::EndChild();
    }
    // Called after all editor windows: the scene is the uncovered main viewport.
    void drop(Scene* scene) {
        const auto& io=ImGui::GetIO();
        const bool popup=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
        if(scene&&!scene->manipulatingObject()&&!io.AppFocusLost&&!io.WantTextInput&&ImGui::GetActiveID()==0&&!popup&&io.KeyCtrl&&!io.KeyShift&&!io.KeyAlt&&!io.KeySuper&&ImGui::IsKeyPressed(ImGuiKey_D,false)){
            try{copyError_.clear();scene->duplicateSelection();}catch(const std::exception& e){copyError_=e.what();}
        }
        const auto* payload=ImGui::GetDragDropPayload();
        if(!payload || !payload->IsDataType("ENGINE_PREFAB")) { if(scene) scene->cancelPrefabPreview(); return; }
        if(!scene) return;
        if(ImGui::GetIO().AppFocusLost) { scene->cancelPrefabPreview(); return; }
        if(ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow|ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) { scene->cancelPrefabPreview(); return; }
        const auto* viewport=ImGui::GetMainViewport();
        const auto mouse=ImGui::GetMousePos();
        const float x=mouse.x-viewport->Pos.x,y=mouse.y-viewport->Pos.y;
        if(x<0 || y<0 || x>=viewport->Size.x || y>=viewport->Size.y) { scene->cancelPrefabPreview(); return; }
        const char* name=static_cast<const char*>(payload->Data);
        if(payload->DataSize<=0 || name[payload->DataSize-1]!='\0' || (!Prefab::find(name)&&!scene->particleGeneratorType(name))) return;
        try {
            const int width=static_cast<int>(viewport->Size.x),height=static_cast<int>(viewport->Size.y);
            if(ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                scene->dropPrefab(name,x,y,width,height);
            } else if(ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                scene->previewPrefab(name,x,y,width,height);
            } else scene->cancelPrefabPreview();
        } catch(const std::exception& e) { scene->cancelPrefabPreview(); std::fprintf(stderr,"Prefab placement: %s\n",e.what()); }
    }
private:
    std::string copyError_;
    PrefabPreview preview_;
    std::string selected_;
    ImGuiTextFilter filter_;
};
} // namespace engine
