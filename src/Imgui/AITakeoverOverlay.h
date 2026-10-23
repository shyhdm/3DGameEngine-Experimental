#pragma once
#include <imgui.h>
namespace engine {
inline bool drawAITakeoverOverlay(float topY=-1.f){
 const auto* viewport=ImGui::GetMainViewport();auto* draw=ImGui::GetForegroundDrawList();const auto p=viewport->Pos,s=viewport->Size;
 const float dpi=ImGui::GetStyle().FontScaleDpi;
 // Bright outer stroke with a blue-to-transparent glow fading into the scene.
 for(int i=11;i>=0;--i){const float inset=(2.f+float(i))*dpi;const int alpha=i==0?235:int(65.f*(1.f-float(i)/12.f));draw->AddRect({p.x+inset,p.y+inset},{p.x+s.x-inset,p.y+s.y-inset},IM_COL32(35,133+int((11-i)*6),255,alpha),9.f*dpi,0,(i==0?2.f:1.35f)*dpi);}
 ImGui::SetNextWindowPos({p.x+s.x*.5f,topY>=0?topY:p.y+14.f*dpi},ImGuiCond_Always,{.5f,0});
 ImGui::SetNextWindowBgAlpha(.96f);ImGui::PushStyleColor(ImGuiCol_WindowBg,{.025f,.075f,.16f,1});ImGui::PushStyleColor(ImGuiCol_Border,{.15f,.65f,1,1});
 ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{18.f*dpi,10.f*dpi});ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1.5f*dpi);ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,9.f*dpi);
 ImGui::Begin("##AITakeover",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoFocusOnAppearing);
 ImGui::TextColored({.65f,.88f,1,1},"AI托管中...");ImGui::SameLine(0,18.f*dpi);const bool cancel=ImGui::SmallButton("结束托管");
 ImGui::End();ImGui::PopStyleVar(3);ImGui::PopStyleColor(2);return cancel;
}
}
