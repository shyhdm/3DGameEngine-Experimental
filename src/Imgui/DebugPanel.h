#pragma once
#include "Diagnostics/SystemResourceMonitor.h"
#include "Imgui/EditorConfig.h"
#include "Imgui/RenderConfig.h"
#include "Imgui/PhysicsConfig.h"
#include "Imgui/ObjectPanels.h"
#include "Imgui/PrefabPanel.h"
#include "Imgui/MouseTools.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <string>

namespace engine {
class DebugPanel final {
public:
    void draw(double fps,const char* debugText,ImGuiSystem& imgui,Scene* scene=nullptr,const std::string& sceneName={}) {
        drawPanel(fps,debugText,imgui,scene,sceneName);
        mouseTools_.draw(panelPosition_);
        if(showDebugInfo_) drawResources();
        prefabs_.drawPreview(renderSettings_);
        prefabs_.drop(scene);
    }
    [[nodiscard]] bool wireframe() const noexcept { return physicsSettings_.collisionGrid; }
    [[nodiscard]] const Scene::MouseOptions& mouseOptions() const noexcept { return mouseTools_.options(); }
    [[nodiscard]] Scene::MouseTool mouseTool() const noexcept { return mouseTools_.selected(); }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] bool showDebugInfo() const noexcept { return showDebugInfo_; }
    [[nodiscard]] PhysicsSettings& physicsSettings() noexcept { return physicsSettings_; }
    [[nodiscard]] const RenderSettings& renderSettings() const noexcept { return renderSettings_; }
private:
    PrefabPanel prefabs_;
    MouseTools mouseTools_;
    ImVec2 panelPosition_{0,0};
    bool paused_=false;
    bool showDebugInfo_=true;
    bool dockInitialized_=false;
    PhysicsSettings physicsSettings_;
    SystemResourceMonitor resources_;
    RenderSettings renderSettings_;

    void drawPanel(double fps,const char* debugText,ImGuiSystem& imgui,Scene* scene,const std::string& sceneName) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const float width=std::min(300.0f*scale,viewport->WorkSize.x*0.45f);
        const bool initialize=!dockInitialized_;
        if(initialize) {
            const ImGuiID dockId=ImHashStr("EngineEditorDock");
            ImGui::DockBuilderRemoveNode(dockId);
            ImGui::DockBuilderAddNode(dockId);
            ImGui::DockBuilderSetNodePos(dockId,ImVec2(viewport->WorkPos.x+viewport->WorkSize.x-width,viewport->WorkPos.y));
            ImGui::DockBuilderSetNodeSize(dockId,ImVec2(width,viewport->WorkSize.y));
            ImGui::DockBuilderDockWindow("Debug",dockId);
            ImGui::DockBuilderDockWindow("Hierarchy",dockId);
            ImGui::DockBuilderDockWindow("Properties",dockId);
            ImGui::DockBuilderDockWindow("Prefabs",dockId);
            ImGui::DockBuilderFinish(dockId);
            dockInitialized_=true;
        }
        // Initialize once: later undocking, splitting and docking belong to the user.
        constexpr ImGuiWindowFlags flags=ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav;
        ImGui::PushStyleVar(ImGuiStyleVar_TabBarBorderSize,0.0f);
        if(initialize) ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Debug",nullptr,flags)) {
            ImGui::Text("FPS: %.1f",fps);
            ImGui::SameLine();
            if (ImGui::Button("复制调试信息") && debugText) {
                std::string text=debugText;
                text+="\nSystem resources (whole system / adapter, not this process):\n";
                const auto snapshot=resources_.Read();
                for(size_t i=0;i<snapshot.size();++i) {
                    text+=SystemResourceMonitor::Format(i,snapshot[i]); text+='\n';
                }
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::Checkbox("暂停",&paused_);
            ImGui::SameLine();
            ImGui::Checkbox("调试信息",&showDebugInfo_);
            EditorConfig::draw(imgui);
            RenderConfig::draw(renderSettings_);
            RenderConfig::drawLighting(renderSettings_);
            PhysicsConfig::draw(physicsSettings_,renderSettings_.wireframe);
        }
        // Anchor beside the docking panel itself, including its top tab bar.
        const auto* panelDock=ImGui::GetWindowDockNode();
        panelPosition_=panelDock?panelDock->Pos:ImGui::GetWindowPos();
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        bool openProperties=false;
        if(ImGui::Begin("Hierarchy",nullptr,flags)) openProperties=ObjectPanels::drawHierarchy(scene,sceneName);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(openProperties) ImGui::SetNextWindowFocus();
        if(ImGui::Begin("Properties",nullptr,flags)) ObjectPanels::drawProperties(scene);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Prefabs",nullptr,flags)) prefabs_.draw(scene);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void drawResources() const {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const auto snapshot=resources_.Read();
        std::array<std::string,4> labels;
        auto* font=ImGui::GetFont();
        float size=15*scale,gap=18*scale,totalWidth=0;
        for (size_t i=0;i<labels.size();++i) {
            labels[i]=SystemResourceMonitor::Format(i,snapshot[i]);
            totalWidth+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x;
        }
        totalWidth+=3*gap;
        const float available=std::max(1.0f,viewport->WorkSize.x-16*scale);
        if (totalWidth>available) {
            const float factor=available/totalWidth;
            size*=factor; gap*=factor; totalWidth=available;
        }
        ImVec2 pos(viewport->WorkPos.x+(viewport->WorkSize.x-totalWidth)*.5f,viewport->WorkPos.y+6*scale);
        auto* draw=ImGui::GetForegroundDrawList();
        draw->AddRectFilled(ImVec2(pos.x-6*scale,pos.y-3*scale),
            ImVec2(pos.x+totalWidth+6*scale,pos.y+size+3*scale),IM_COL32(15,18,23,210),4*scale);
        for (size_t i=0;i<labels.size();++i) {
            const ImU32 color=snapshot[i].percent<0 ? IM_COL32(170,170,170,255) :
                SystemResourceMonitor::High(i,snapshot[i]) ? IM_COL32(255,75,75,255) : IM_COL32(90,225,120,255);
            draw->AddText(font,size,pos,color,labels[i].c_str());
            pos.x+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x+gap;
        }
    }
};
} // namespace engine
