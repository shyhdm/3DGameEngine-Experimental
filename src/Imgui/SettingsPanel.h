#pragma once
#include "Imgui/EditorConfig.h"
#include "Imgui/RenderConfig.h"
#include "Imgui/PhysicsConfig.h"
#include <cfloat>

namespace engine {
class SettingsPanel final {
public:
    void draw(ImGuiSystem& imgui,RenderSettings& render,PhysicsSettings& physics,bool hardware=false,const std::string& rayStatus={},const std::function<bool()>& detectHardware={}) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextWindowPos(viewport->WorkPos,ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(320*scale,480*scale),ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowCollapsed(true,ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(220*scale,160*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Setting###Settings",nullptr,ImGuiWindowFlags_NoFocusOnAppearing)) {
            EditorConfig::draw(imgui);
            RenderConfig::draw(render);
            RenderConfig::drawLighting(render,hardware,rayStatus,detectHardware);
            PhysicsConfig::draw(physics,render.wireframe);
        }
        ImGui::End();
    }
};
}
