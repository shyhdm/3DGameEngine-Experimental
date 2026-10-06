#pragma once
#include "Scene/SceneManager.h"
#include <imgui.h>
#include <cfloat>

namespace engine {
class ScenePanel final {
public:
    void draw(SceneManager& scenes) {
        const float scale=ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextWindowSize(ImVec2(300*scale,260*scale),ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(180*scale,100*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Scene",nullptr,ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(8*scale,2*scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4*scale);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(8*scale,6*scale));
            const float available=ImGui::GetContentRegionAvail().x;
            const float right=ImGui::GetCursorScreenPos().x+available;
            bool first=true;
            for(const auto& name:scenes.names()) {
                const float width=std::min(available,std::max(80*scale,ImGui::CalcTextSize(name.c_str()).x+16*scale));
                if(!first&&ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+width<=right)ImGui::SameLine();
                const bool current=name==scenes.currentName();
                if(current)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                if(ImGui::Button(name.c_str(),ImVec2(width,22*scale)))scenes.requestSwitch(name,current);
                if(current)ImGui::PopStyleColor();
                first=false;
            }
            ImGui::PopStyleVar(3);
        }
        ImGui::End();
    }
};
}
