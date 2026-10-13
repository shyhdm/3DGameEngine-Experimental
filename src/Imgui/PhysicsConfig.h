#pragma once
#include "Physics/PhysicsWorld.h"
#include <imgui.h>

namespace engine {
class PhysicsConfig final {
public:
    static void draw(PhysicsSettings& settings,bool renderWireframe) {
        if(!ImGui::CollapsingHeader("物理配置")) return;
        ImGui::PushID("PhysicsConfig");
        ImGui::BeginDisabled(renderWireframe);
        ImGui::Checkbox("碰撞网格",&settings.collisionGrid);
        ImGui::EndDisabled();
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        int compute=settings.useGpu?1:0;
        if(ImGui::Combo("计算",&compute,"CPU\0GPU\0")) settings.useGpu=compute==1;
        if(ImGui::IsItemHovered()) ImGui::SetTooltip("切换将恢复默认场景，并清除已发射物体");
        ImGui::BeginDisabled();
        choice("迭代",settings.softIterations,4,8,16);
        choice("精度",settings.softResolution,4,6,10);
        ImGui::Checkbox("自碰撞",&settings.softSelfCollision);
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("软体配置尚未接入，不影响刚体");
        if(!settings.error.empty()) ImGui::TextWrapped("%s",settings.error.c_str());
        if(ImGui::TreeNode("发射")) {
            ImGui::Checkbox("中键发射",&settings.middleLaunch);
            ImGui::Combo("发射物",&settings.projectile,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0");
            ImGui::DragFloat("速度",&settings.launchSpeed,0.25f,0.0f,100.0f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("发射大小",&settings.launchSize,0.05f,0.1f,10.0f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("质量 (kg)",&settings.launchMass,0.05f,0.01f,10000.0f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
private:
    static void choice(const char* label,unsigned& value,unsigned a,unsigned b,unsigned c) {
        const unsigned values[]={a,b,c};
        const auto current=std::to_string(value);
        if(ImGui::BeginCombo(label,current.c_str())) {
            for(unsigned option:values) {
                const auto text=std::to_string(option);
                if(ImGui::Selectable(text.c_str(),value==option)) value=option;
            }
            ImGui::EndCombo();
        }
    }
};
} // namespace engine
