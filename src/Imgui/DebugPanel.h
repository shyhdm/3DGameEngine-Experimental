#pragma once
#include "Diagnostics/SystemResourceMonitor.h"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <string>

namespace engine {
class DebugPanel final {
public:
    void draw(double fps,const char* debugText="") {
        drawPanel(fps,debugText);
        drawResources();
    }
    [[nodiscard]] bool wireframe() const noexcept { return wireframe_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
private:
    bool wireframe_=false,paused_=false;
    SystemResourceMonitor resources_;

    void drawPanel(double fps,const char* debugText) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const float width=std::min(300.0f*scale,viewport->WorkSize.x*0.45f);
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x+viewport->WorkSize.x-width,viewport->WorkPos.y),ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(width,viewport->WorkSize.y),ImGuiCond_Once);
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.065f, 0.070f, 0.078f, 0.68f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.20f, 0.22f, 0.24f, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.92f, 0.93f, 0.94f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.045f, 0.050f, 0.058f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.080f, 0.088f, 0.100f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, ImVec4(0.045f, 0.050f, 0.058f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGrip, ImVec4(0.25f, 0.34f, 0.43f, 0.45f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, ImVec4(0.32f, 0.44f, 0.56f, 0.70f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, ImVec4(0.38f, 0.52f, 0.66f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * scale, 10 * scale));
        constexpr ImGuiWindowFlags flags=ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar|
            ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("Debug",nullptr,flags)) {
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
            ImGui::Checkbox("网格显示",&wireframe_);
            ImGui::SameLine();
            ImGui::Checkbox("暂停",&paused_);
        }
        ImGui::End(); ImGui::PopStyleVar(3); ImGui::PopStyleColor(9);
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
