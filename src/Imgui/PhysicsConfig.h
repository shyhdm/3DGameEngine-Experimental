#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <imgui.h>

namespace engine {
class PhysicsConfig final {
public:
    static void draw(PhysicsSettings& settings,bool renderWireframe) {
        if(!ImGui::CollapsingHeader("物理配置")) return;
        ImGui::PushID("PhysicsConfig");
        const float scale=ImGui::GetStyle().FontScaleDpi;
        if(ImGui::BeginTable("SimulationControls",2,ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Parameters",ImGuiTableColumnFlags_WidthStretch,1.1f);
            ImGui::TableSetupColumn("Options",ImGuiTableColumnFlags_WidthStretch,1.f);
            const auto row=[&]{ImGui::TableNextRow();ImGui::TableNextColumn();ImGui::SetNextItemWidth(std::max(50.f*scale,ImGui::GetContentRegionAvail().x-40.f*scale));};
            row();int compute=settings.useGpu?1:0;
            if(ImGui::Combo("计算",&compute,"CPU\0GPU\0")){settings.useGpu=compute==1;if(!settings.useGpu)settings.projectileType=0;}
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("切换将重新加载当前场景并清除发射物；软体需要 GPU");
            ImGui::TableNextColumn();ImGui::BeginDisabled(renderWireframe);ImGui::Checkbox("碰撞网格",&settings.collisionGrid);ImGui::EndDisabled();
            row();ImGui::BeginDisabled(!settings.useGpu);choice("迭代",settings.softIterations,4,8,16);ImGui::EndDisabled();
            ImGui::TableNextColumn();ImGui::BeginDisabled(!settings.useGpu);ImGui::Checkbox("自碰撞",&settings.softSelfCollision);ImGui::EndDisabled();
            row();ImGui::BeginDisabled(!settings.useGpu);choice("精度",settings.softResolution,4,6,10);ImGui::EndDisabled();
            if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("控制新建软体的模拟网格精度");
            ImGui::EndTable();
        }
        if(!settings.error.empty()) ImGui::TextWrapped("%s",settings.error.c_str());
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.60f);
        if(ImGui::TreeNode("发射")) {
            ImGui::Checkbox("中键发射",&settings.middleLaunch);
            int projectileKind=0;ImGui::Combo("发射物",&projectileKind,"物体\0");
            if(ImGui::Combo("类型",&settings.projectileType,"刚体\0软体\0")&&settings.projectileType==1)settings.useGpu=true;
            ImGui::Combo("模型",&settings.projectile,"方块\0平面\0球体\0圆柱\0圆锥\0胶囊\0圆环\0三棱柱\0");
            ImGui::DragFloat("速度",&settings.launchSpeed,.25f,0,100,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("发射大小",&settings.launchSize,.05f,.1f,10,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("质量 (kg)",&settings.launchMass,.05f,.01f,10000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
private:
    static void choice(const char* label,unsigned& value,unsigned a,unsigned b,unsigned c) {
        const unsigned values[]={a,b,c};const auto current=std::to_string(value);
        if(ImGui::BeginCombo(label,current.c_str())) {
            for(unsigned option:values){const auto text=std::to_string(option);if(ImGui::Selectable(text.c_str(),value==option))value=option;}
            ImGui::EndCombo();
        }
    }
};
}
