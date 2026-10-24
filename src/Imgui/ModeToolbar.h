#pragma once
#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace engine {
enum class EditorMode {Edit,Test,Play,Director};
struct ModeToolbarAction {float bottom=0;int mode=-1;bool save=false;};
struct ModeToolbarState {float saveProgress=0;};
inline ModeToolbarAction drawModeToolbar(EditorMode mode,bool dirty,ModeToolbarState& state,bool saving=false){
    ModeToolbarAction action;
    const auto* viewport=ImGui::GetMainViewport();
    const float dpi=ImGui::GetStyle().FontScaleDpi;
    const char* labels[]={"编辑模式","测试模式","游玩模式","导演模式"};
    const char* ids[]={"##ModeEdit","##ModeTest","##ModePlay","##ModeDirector"};
    const float iconSize=20*dpi,gap=4*dpi,padding=4*dpi;
    const float buttonWidth=35*dpi,buttonHeight=32*dpi;
    const bool editing=mode==EditorMode::Edit;
    const bool showSave=editing&&(dirty||saving);
    const float step=std::max(0.f,ImGui::GetIO().DeltaTime)/.18f;
    state.saveProgress=showSave?std::min(1.f,state.saveProgress+step):std::max(0.f,state.saveProgress-step);
    const float eased=state.saveProgress*state.saveProgress*(3-2*state.saveProgress);
    const float saveWidth=buttonWidth;
    const float saveExtension=std::round((saveWidth+gap)*eased);
    const ImVec2 size{4*buttonWidth+3*gap+2*padding+saveExtension,buttonHeight+2*padding};
    // Keep the four mode buttons centered; extend only the left edge for Save.
    ImGui::SetNextWindowPos({viewport->Pos.x+viewport->Size.x*.5f-saveExtension*.5f,viewport->Pos.y},ImGuiCond_Always,{.5f,0});
    ImGui::SetNextWindowSize(size,ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{padding,padding});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{gap,0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,3*dpi);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,2*dpi);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,{0,0,0,.58f});
    ImGui::PushStyleColor(ImGuiCol_Button,{0,0,0,.48f});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,{.22f,.24f,.27f,.82f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,{.31f,.34f,.38f,.92f});
    constexpr auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::Begin("##ModeToolbar",nullptr,flags);
    const auto start=ImGui::GetCursorScreenPos();
    const ImVec2 modeStart{start.x+saveExtension,start.y};
    if(saveExtension>gap){
        const auto p=start;
        ImGui::PushClipRect(start,{modeStart.x-gap,start.y+buttonHeight},true);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha,ImGui::GetStyle().Alpha*eased);
        ImGui::BeginDisabled(!showSave||saving);
        action.save=ImGui::Button("##SaveScene",{buttonWidth,buttonHeight});
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",saving?"正在保存场景…":"保存场景 (Ctrl+S)");
        auto* d=ImGui::GetWindowDrawList();const float x=p.x+(saveWidth-14*dpi)*.5f,y=p.y+(buttonHeight-16*dpi)*.5f;const auto color=IM_COL32(235,239,244,int(255*eased));
        d->AddRect({x,y},{x+14*dpi,y+16*dpi},color,1*dpi,0,1.4f*dpi);d->AddRect({x+3*dpi,y},{x+10*dpi,y+6*dpi},color);d->AddRect({x+3*dpi,y+10*dpi},{x+11*dpi,y+16*dpi},color);
        ImGui::PopStyleVar();ImGui::PopClipRect();
    }
    ImGui::SetCursorScreenPos(modeStart);
    for(int i=0;i<4;++i){
        if(i)ImGui::SameLine();
        const auto p=ImGui::GetCursorScreenPos();
        if(i<2&&static_cast<int>(mode)==i)ImGui::PushStyleColor(ImGuiCol_Button,{.18f,.32f,.43f,.85f});
        ImGui::BeginDisabled(i>=2);
        if(ImGui::Button(ids[i],{buttonWidth,buttonHeight})&&i<2)action.mode=i;
        ImGui::EndDisabled();
        if(i<2&&static_cast<int>(mode)==i)ImGui::PopStyleColor();
        auto* draw=ImGui::GetWindowDrawList();const auto color=IM_COL32(235,239,244,255);
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",labels[i]);
        const float x=p.x+(buttonWidth-iconSize)*.5f,y=p.y+(buttonHeight-iconSize)*.5f;
        const auto pt=[&](float a,float b){return ImVec2(x+a*iconSize/16,y+b*iconSize/16);};
        if(i==0){
            const ImVec2 pencil[]={pt(3,11),pt(11,3),pt(14,6),pt(6,14)};
            draw->AddPolyline(pencil,4,color,ImDrawFlags_Closed,1.5f*dpi);
            draw->AddTriangleFilled(pt(2,15),pt(3,11),pt(6,14),color);
            draw->AddLine(pt(9,5),pt(12,8),color,1.3f*dpi);
        }else if(i==1){
            const ImVec2 flask[]={pt(5,1),pt(11,1),pt(10,1),pt(10,6),pt(15,14),pt(14,15),pt(2,15),pt(1,14),pt(6,6),pt(6,1)};
            draw->AddPolyline(flask,10,color,ImDrawFlags_None,1.4f*dpi);
            draw->AddLine(pt(4,10),pt(12,10),color,1.3f*dpi);
            draw->AddCircleFilled(pt(8,12.5f),1*dpi,color);
        }else if(i==2){
            draw->AddTriangleFilled(pt(4,1),pt(15,8),pt(4,15),color);
        }else{
            draw->AddRect(pt(1,7),pt(15,15),color,0,0,1.4f*dpi);
            const ImVec2 clap[]={pt(1,4),pt(14,1),pt(15,5),pt(2,8)};
            draw->AddPolyline(clap,4,color,ImDrawFlags_Closed,1.4f*dpi);
            draw->AddLine(pt(5,3),pt(7,6),color,1.4f*dpi);
            draw->AddLine(pt(10,2),pt(12,5),color,1.4f*dpi);
        }
    }
    const float bottom=ImGui::GetWindowPos().y+ImGui::GetWindowSize().y;
    ImGui::End();ImGui::PopStyleColor(4);ImGui::PopStyleVar(5);action.bottom=bottom;return action;
}
}
