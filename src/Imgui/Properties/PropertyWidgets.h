#pragma once
#include "Imgui/EditWidgets.h"
#include "Core/EditorCode.h"
#include <glm/glm.hpp>
#include <cmath>
#include <string>

namespace engine {
class PropertyWidgets {
public:
    static void beginReadOnly(const char* label) {
        ImGui::PushID(label);
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*EditorCode::field(label).width);
    }
    static void endReadOnly() {
        ImGui::EndDisabled(); ImGui::PopID();
    }
    static void readOnlyText(const char* label,const char* value) {
        std::string text=value;
        beginReadOnly(label);
        EditWidgets::InputText("##Value",&text,ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine(); ImGui::TextWrapped("%s",EditorCode::field(label).label);
        endReadOnly();
    }
    static void readOnlyVector(const char* label,glm::vec3 value) {
        beginReadOnly(label);
        EditWidgets::DragFloat3("##Value",&value.x,0,0,0,"%.3f",ImGuiSliderFlags_NoInput);
        ImGui::SameLine(); ImGui::TextWrapped("%s",EditorCode::field(label).label);
        endReadOnly();
    }
    static bool editVector(const char* label,glm::vec3& value,float speed=0.05f,glm::vec3 initial=glm::vec3(0)) {
        const auto field=EditorCode::field(label,0,0,speed);
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*field.width);
        const bool changed=EditWidgets::parameter(value,initial,EditWidgets::DragFloat3("##Value",&value.x,field.speed,0,0,"%.3f"));
        ImGui::SameLine(); ImGui::TextWrapped("%s",field.label);
        ImGui::PopID();
        return changed && std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);
    }
    static bool editFloat(const char* label,float& value,auto initial,float minimum,float maximum,float speed=0.01f) {
        const auto field=EditorCode::field(label,minimum,maximum,speed);
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*field.width);
        bool changed=EditWidgets::DragFloat("##Value",&value,field.speed,field.minimum,field.maximum,"%.3f",field.minimum<field.maximum?ImGuiSliderFlags_AlwaysClamp:ImGuiSliderFlags_None);
        if(EditWidgets::resetRequested()){
            // Mass can require walking all collision shapes. Evaluate only on demand.
            float target;
            if constexpr(requires {initial();})target=initial();
            else target=initial;
            if(field.minimum<field.maximum)target=std::clamp(target,field.minimum,field.maximum);
            changed|=EditWidgets::resetOnRightClick(value,target);
        }
        ImGui::SameLine(); ImGui::TextWrapped("%s",field.label);
        ImGui::PopID(); return changed && std::isfinite(value);
    }

};
} // namespace engine
