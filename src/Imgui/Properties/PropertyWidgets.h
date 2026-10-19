#pragma once
#include "Imgui/EditWidgets.h"
#include <glm/glm.hpp>
#include <cmath>
#include <string>

namespace engine {
class PropertyWidgets {
public:
    static void beginReadOnly(const char* label) {
        ImGui::PushID(label);
        ImGui::BeginDisabled();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
    }
    static void endReadOnly() {
        ImGui::EndDisabled(); ImGui::PopID();
    }
    static void readOnlyText(const char* label,const char* value) {
        std::string text=value;
        beginReadOnly(label);
        EditWidgets::InputText("##Value",&text,ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static void readOnlyVector(const char* label,glm::vec3 value) {
        beginReadOnly(label);
        EditWidgets::DragFloat3("##Value",&value.x,0,0,0,"%.3f",ImGuiSliderFlags_NoInput);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        endReadOnly();
    }
    static bool editVector(const char* label,glm::vec3& value,float speed=0.05f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=EditWidgets::DragFloat3("##Value",&value.x,speed,0,0,"%.3f");
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID();
        return changed && std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);
    }
    static bool editFloat(const char* label,float& value,float minimum,float maximum,float speed=0.01f) {
        ImGui::PushID(label); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        const bool changed=EditWidgets::DragFloat("##Value",&value,speed,minimum,maximum,"%.3f",minimum<maximum?ImGuiSliderFlags_AlwaysClamp:ImGuiSliderFlags_None);
        ImGui::SameLine(); ImGui::TextWrapped("%s",label);
        ImGui::PopID(); return changed && std::isfinite(value);
    }

};
} // namespace engine
