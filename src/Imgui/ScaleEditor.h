#pragma once
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include <imgui.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
namespace engine {
class ScaleEditor final {
public:
    static bool draw(const char* label,glm::vec3& scale,bool uniform,bool ground=false,bool* editing=nullptr,glm::vec3 initial=glm::vec3(1)) {
        ImGui::PushID(label);
        auto* storage=ImGui::GetStateStorage();
        const auto modeId=ImGui::GetID("UniformScale");
        const bool linked=storage->GetBool(modeId,uniform);
        const float buttonSize=ImGui::GetFrameHeight()*.55f;
        ImGui::SetNextItemWidth(std::max(EditorPresentation::number("presentation/ScaleEditor/SetNextItemWidth/layout/width/1",1.f),ImGui::CalcItemWidth()-buttonSize-ImGui::GetStyle().ItemInnerSpacing.x));
        auto next=scale;
        bool changed=false;
        if(ground) {
            float values[]{scale.x,scale.z};
            changed=EditWidgets::DragFloat2("##Value",values,std::max(.1f,std::max(scale.x,scale.z)*.005f),EditorPresentation::number<float>("presentation/ScaleEditor/DragFloat2/##Value/minimum/1",.001f),EditorPresentation::number<float>("presentation/ScaleEditor/DragFloat2/##Value/maximum/1",10000.f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
            next={values[0],scale.y,values[1]};
        } else changed=EditWidgets::DragFloat3("##Value",&next.x,EditorPresentation::number<float>("presentation/ScaleEditor/DragFloat3/##Value/speed/1",.01f),EditorPresentation::number<float>("presentation/ScaleEditor/DragFloat3/##Value/minimum/1",.001f),EditorPresentation::number<float>("presentation/ScaleEditor/DragFloat3/##Value/maximum/1",10000.f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
        const bool reset=EditWidgets::resetRequested();
        if(ground)initial.y=scale.y;
        changed|=EditWidgets::resetOnRightClick(next,initial);
        if(editing)*editing=ImGui::IsItemActive();
        ImGui::SameLine(0,ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY()+(ImGui::GetFrameHeight()-buttonSize)*EditorPresentation::number("presentation/ScaleEditor/SetCursorPosY/layout/y/1",.5f));
        if(linked)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if(ImGui::Button("##Uniform",ImVec2(buttonSize,buttonSize)))storage->SetBool(modeId,!linked);
        if(EditWidgets::resetRequested())storage->SetBool(modeId,uniform);
        if(linked)ImGui::PopStyleColor();
        if(ImGui::IsItemHovered())ImGui::SetTooltip(ground?"锁定宽长比例":"切换等比缩放");
        ImGui::SameLine(0,ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextUnformatted(label);
        ImGui::PopID();
        if(!changed||!std::isfinite(next.x)||!std::isfinite(next.y)||!std::isfinite(next.z))return false;
        if(linked&&!reset) {
            float factor=1,minimum=0,maximum=10000000.f;
            for(int axis=0;axis<3;++axis) {
                if(ground&&axis==1)continue;
                if(next[axis]!=scale[axis])factor=next[axis]/scale[axis];
                minimum=std::max(minimum,.001f/scale[axis]);
                maximum=std::min(maximum,10000.f/scale[axis]);
            }
            factor=std::clamp(factor,minimum,maximum);
            next=scale*factor;
            if(ground)next.y=scale.y;
        }
        scale=glm::clamp(next,glm::vec3(.001f),glm::vec3(10000.f));
        return true;
    }
};
}
