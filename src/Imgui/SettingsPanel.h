#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/PresentationWidgets.h"
#include "Imgui/EditorConfig.h"
#include "Imgui/RenderConfigBridge.h"
#include "Imgui/PhysicsConfig.h"
#include "Imgui/WorldConfig.h"
#include <cfloat>
#include <algorithm>

namespace engine {
class SettingsPanel final {
public:
    void draw(ImGuiSystem& imgui,RenderSettings& render,PhysicsSettings& physics,WorldSettings& world,bool hardware=false,const std::string& rayStatus={},const std::function<bool()>& detectHardware={}) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x,viewport->WorkPos.y+std::min(EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/y/1",248.f)*scale,viewport->WorkSize.y*EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/y/2",.5f))),ImGuiCond_FirstUseEver);
        PresentationWidgets::initialSize("SettingsPanel",ImVec2(EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/x/1",320)*scale,EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/y/3",480)*scale));
        ImGui::SetNextWindowCollapsed(true,ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/x/2",220)*scale,EditorPresentation::number("presentation/SettingsPanel/ImVec2/layout/y/4",160)*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin(EditorPresentation::label("presentation/SettingsPanel/text/Setting###Settings","Setting###Settings").c_str(),nullptr,ImGuiWindowFlags_NoFocusOnAppearing)) {
            const auto section=[&](const char* key){
                if(std::strcmp(key,"editor")==0)EditorConfig::draw(imgui);
                else if(std::strcmp(key,"render")==0)RenderConfig::draw(render,1.f,hardware,rayStatus,detectHardware);
                else if(std::strcmp(key,"physics")==0)PhysicsConfig::draw(physics,render.wireframe);
                else if(std::strcmp(key,"world")==0)WorldConfig::draw(world);
                return true;
            };
            if(!EditorCode::panel("settings",section)){section("editor");section("render");section("physics");section("world");}
        }
        ImGui::End();
    }
};
}
