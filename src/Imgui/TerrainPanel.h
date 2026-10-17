#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include <imgui.h>

namespace engine {
class TerrainPanel final {
public:
    static void draw(Scene& scene,Object& object) {
        if(!object.meshRenderer||!object.meshRenderer->groundSlab||!object.body)return;
        auto& mesh=*object.meshRenderer;auto& editor=scene.terrainEditor();
        ImGui::PushID("Terrain");
        bool enabled=mesh.terrainEnabled;
        if(ImGui::Checkbox("启用地形",&enabled))try {
            EditorHistory::touch(&object);
            object.setTerrain(mesh.terrain?mesh.terrain:std::make_shared<TerrainData>(),enabled);
            if(!enabled&&editor.target==object.id())editor.editing=false;
            editor.status.clear();
        }catch(const std::exception& e){editor.status=std::string("地形切换失败：")+e.what();}
        if(mesh.terrainEnabled&&ImGui::CollapsingHeader("地形编辑",ImGuiTreeNodeFlags_DefaultOpen)) {
            const bool active=editor.editing&&editor.target==object.id();
            if(active)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if(ImGui::Button(active?"结束地形编辑":"地形编辑工具")){editor.editing=!active;editor.target=object.id();editor.status.clear();}
            if(ImGui::IsItemHovered())ImGui::SetTooltip("Shift + 左键：反向抬高/降低，擦除颜色\nCtrl + 左键：取样压平高度");
            if(active)ImGui::PopStyleColor();
            int resolution=mesh.terrain->resolution;
            if(ImGui::SliderInt("分辨率",&resolution,17,257,"%d",ImGuiSliderFlags_AlwaysClamp))try {
                EditorHistory::touch(&object);object.setTerrain(std::make_shared<TerrainData>(mesh.terrain->resampled(resolution)),true);editor.status.clear();
            }catch(const std::exception& e){editor.status=e.what();}
            int tool=static_cast<int>(editor.brush.tool);
            if(ImGui::Combo("笔刷工具",&tool,"抬高\0降低\0平滑\0压平\0绘制颜色\0"))editor.brush.tool=static_cast<TerrainTool>(tool);
            ImGui::DragFloat("笔刷半径（米）",&editor.brush.radius,.05f,.01f,10000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("笔刷强度",&editor.brush.strength,.05f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("边缘硬度",&editor.brush.hardness,0,.99f,"%.2f");
            if(editor.brush.tool==TerrainTool::Flatten)ImGui::DragFloat("目标高度（米）",&editor.brush.targetHeight,.05f,-10000,10000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if(editor.brush.tool==TerrainTool::Paint)ImGui::ColorEdit3("笔刷颜色",&editor.brush.color.x);
            if(ImGui::Button("重置"))try {
                EditorHistory::touch(&object);object.setTerrain(std::make_shared<TerrainData>(mesh.terrain->resolution),true);editor.status.clear();
            }catch(const std::exception& e){editor.status=e.what();}
        }
        if(editor.target==object.id()||!editor.editing)if(!editor.status.empty())ImGui::TextWrapped("%s",editor.status.c_str());
        ImGui::PopID();
    }
};
}
