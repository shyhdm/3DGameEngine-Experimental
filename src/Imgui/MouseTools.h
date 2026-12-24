#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Scene/Scene.h"
#include <imgui.h>
#include <cfloat>

namespace engine {
class MouseTools final {
public:
    const Scene::MouseOptions& options() const noexcept { return options_; }
    Scene::MouseTool selected() const noexcept { return selected_; }
    void restore(const Scene::MouseOptions& options,Scene::MouseTool tool){options_=options;selected_=tool;}
    void draw(ImVec2 panelPosition) {
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        ImGui::SetNextWindowPos(ImVec2(panelPosition.x,ImGui::GetMainViewport()->WorkPos.y),ImGuiCond_FirstUseEver,ImVec2(1,0));
        ImGui::SetNextWindowSizeConstraints(ImVec2(192.f*dpi,0),ImVec2(FLT_MAX,FLT_MAX));
        constexpr auto flags=ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings;
        if(ImGui::Begin(EditorPresentation::label("presentation/MouseTools/text/MouseTools","MouseTools").c_str(),nullptr,flags)) {
            icon(Scene::MouseTool::Drag,"拖拽工具",dpi);
            ImGui::SameLine();
            icon(Scene::MouseTool::Move,"移动工具",dpi);
            ImGui::SameLine();icon(Scene::MouseTool::Rotate,"旋转工具",dpi);
            ImGui::SameLine();icon(Scene::MouseTool::Scale,"缩放工具",dpi);
            icon(Scene::MouseTool::BoxSelect,"框选工具",dpi);
            ImGui::PushItemWidth(EditorPresentation::number("presentation/MouseTools/PushItemWidth/layout/width/1",105)*dpi);

            const Scene::MouseOptions defaults{};
            int scope=options_.selectParts?1:0;
            if(ParameterReset::edit(scope,int(defaults.selectParts),ImGui::Combo(EditorPresentation::label("presentation/MouseTools/text/选取","选取").c_str(),&scope,"整体\0部件\0")))options_.selectParts=scope==1;
            if(ImGui::IsItemHovered())ImGui::SetTooltip(selected_==Scene::MouseTool::Drag?"整体对预置件主体施力；部件对命中的刚体或体积软体施力。静态物体请使用移动工具调整位置。":"整体选取对象组；部件选取命中的模型节点或子对象。");
            if(selected_==Scene::MouseTool::Drag) {
                ParameterReset::edit(options_.dragStrength,defaults.dragStrength,ImGui::DragFloat(EditorPresentation::label("presentation/MouseTools/text/强度","强度").c_str(),&options_.dragStrength,EditorPresentation::number<float>("presentation/MouseTools/DragFloat/强度/speed/1",1.0f),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/强度/minimum/1",0),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/强度/maximum/1",2000),"%.1f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",EditorPresentation::text("presentation/MouseTools/text/弹簧强度系数，越大越贴近鼠标；实际刚度按物体质量缩放","弹簧强度系数，越大越贴近鼠标；实际刚度按物体质量缩放").c_str());
                ParameterReset::edit(options_.dragDamping,defaults.dragDamping,ImGui::DragFloat(EditorPresentation::label("presentation/MouseTools/text/阻尼","阻尼").c_str(),&options_.dragDamping,EditorPresentation::number<float>("presentation/MouseTools/DragFloat/阻尼/speed/1",0.1f),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/阻尼/minimum/1",0),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/阻尼/maximum/1",200),"%.1f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",EditorPresentation::text("presentation/MouseTools/text/抑制拖拽振荡；实际阻尼按物体质量缩放","抑制拖拽振荡；实际阻尼按物体质量缩放").c_str());
                ParameterReset::edit(options_.dragForceLimit,defaults.dragForceLimit,ImGui::DragFloat(EditorPresentation::label("presentation/MouseTools/text/拉力上限","拉力上限").c_str(),&options_.dragForceLimit,EditorPresentation::number<float>("presentation/MouseTools/DragFloat/拉力上限/speed/1",1.0f),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/拉力上限/minimum/1",0),EditorPresentation::number<float>("presentation/MouseTools/DragFloat/拉力上限/maximum/1",10000),"%.1f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",EditorPresentation::text("presentation/MouseTools/text/每个轴的驱动力上限系数；实际力上限为该值乘以物体质量","每个轴的驱动力上限系数；实际力上限为该值乘以物体质量").c_str());
            } else {
                int space=options_.localSpace?1:0;
                if(ParameterReset::edit(space,int(defaults.localSpace),ImGui::Combo(EditorPresentation::label("presentation/MouseTools/text/坐标系","坐标系").c_str(),&space,"全局\0局部\0"))) options_.localSpace=space==1;
            }
            ImGui::PopItemWidth();
        }
        ImGui::End();
    }
private:
    Scene::MouseOptions options_;
    Scene::MouseTool selected_=Scene::MouseTool::Drag;
    void icon(Scene::MouseTool tool,const char* tip,float dpi) {
        ImGui::PushID(static_cast<int>(tool));
        const auto p=ImGui::GetCursorScreenPos();
        if(tool==selected_) ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool pressed=ImGui::Button("##Tool",ImVec2(EditorPresentation::number("presentation/MouseTools/ImVec2/layout/x/1",36)*dpi,EditorPresentation::number("presentation/MouseTools/ImVec2/layout/y/1",32)*dpi));
        if(tool==selected_) ImGui::PopStyleColor();
        // ImGui reports a double-click on the second press, before Button returns true.
        if(ImGui::IsItemClicked(ImGuiMouseButton_Left)&&ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)){
            selected_=tool;
            const Scene::MouseOptions defaults{};
            options_.selectParts=defaults.selectParts;
            if(tool==Scene::MouseTool::Drag){
                options_.dragStrength=defaults.dragStrength;
                options_.dragDamping=defaults.dragDamping;
                options_.dragForceLimit=defaults.dragForceLimit;
            }else options_.localSpace=defaults.localSpace;
        }else if(pressed)selected_=tool;
        auto* draw=ImGui::GetWindowDrawList();
        const auto pt=[p,dpi](float x,float y){ return ImVec2(p.x+x*dpi,p.y+y*dpi); };
        const auto color=ImGui::GetColorU32(ImGuiCol_Text);
        if(tool==Scene::MouseTool::BoxSelect) {
            const auto white=IM_COL32(255,255,255,255);
            const auto background=ImGui::GetColorU32(tool==selected_?ImGuiCol_ButtonActive:ImGui::IsItemHovered()?ImGuiCol_ButtonHovered:ImGuiCol_Button);
            draw->AddRect(pt(7.5f,6.5f),pt(23.5f,21.5f),white,.8f*dpi,0,1.f*dpi);
            const ImVec2 cursor[]={pt(18,13.5f),pt(27.6f,21.9f),pt(23,21.9f),pt(25.6f,27.1f),pt(23.8f,28),pt(21.2f,22.8f),pt(18,26)};
            draw->AddPolyline(cursor,IM_ARRAYSIZE(cursor),background,ImDrawFlags_Closed,3.f*dpi);
            draw->AddConcavePolyFilled(cursor,IM_ARRAYSIZE(cursor),white);
        } else if(tool==Scene::MouseTool::Drag) {
            // Hand outline, drawn without a font icon or texture dependency.
            const ImVec2 hand[]={pt(12,25),pt(7,17),pt(8,15),pt(12,18),pt(12,8),pt(15,7),pt(16,16),
                pt(16,5),pt(19,5),pt(20,16),pt(20,7),pt(23,8),pt(23,17),pt(24,11),pt(27,12),pt(27,22),pt(23,27),pt(14,27)};
            draw->AddPolyline(hand,IM_ARRAYSIZE(hand),color,ImDrawFlags_Closed,1.5f*dpi);
        } else if(tool==Scene::MouseTool::Rotate) {
            draw->AddCircle(pt(18,16),10*dpi,IM_COL32(70,150,245,255),24,2*dpi);
            draw->AddTriangleFilled(pt(28,8),pt(28,16),pt(21,11),IM_COL32(70,150,245,255));
            draw->AddLine(pt(9,22),pt(26,12),IM_COL32(235,70,75,255),2*dpi);
        } else if(tool==Scene::MouseTool::Scale) {
            const auto center=pt(17,19);
            draw->AddLine(center,pt(17,7),IM_COL32(70,150,245,255),2*dpi);
            draw->AddRectFilled(pt(14,4),pt(20,10),IM_COL32(70,150,245,255));
            draw->AddLine(center,pt(6,26),IM_COL32(235,70,75,255),2*dpi);
            draw->AddRectFilled(pt(3,23),pt(9,29),IM_COL32(235,70,75,255));
            draw->AddLine(center,pt(29,24),IM_COL32(115,205,65,255),2*dpi);
            draw->AddRectFilled(pt(26,21),pt(32,27),IM_COL32(115,205,65,255));
            draw->AddRectFilled(pt(14,16),pt(20,22),color);
        } else {
            const auto center=pt(18,19);
            draw->AddLine(center,pt(18,7),IM_COL32(70,150,245,255),2*dpi);
            draw->AddTriangleFilled(pt(18,4),pt(14,10),pt(22,10),IM_COL32(70,150,245,255));
            draw->AddLine(center,pt(7,25),IM_COL32(235,70,75,255),2*dpi);
            draw->AddTriangleFilled(pt(4,27),pt(12,26),pt(8,21),IM_COL32(235,70,75,255));
            draw->AddLine(center,pt(28,24),IM_COL32(115,205,65,255),2*dpi);
            draw->AddTriangleFilled(pt(32,26),pt(26,20),pt(24,26),IM_COL32(115,205,65,255));
        }
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",tip);
        ImGui::PopID();
    }
};
} // namespace engine
