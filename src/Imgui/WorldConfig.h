#pragma once
#include "Scene/WorldSettings.h"
#include "Imgui/ParameterReset.h"
#include <imgui.h>

namespace engine {
class WorldConfig final {
public:
    static void draw(WorldSettings& world){
        if(!ImGui::CollapsingHeader("世界配置"))return;
        ImGui::PushID("WorldConfig");
        const WorldSettings defaults{};
        ParameterReset::edit(world.autoCleanup,defaults.autoCleanup,
            ImGui::Checkbox("场景自动清理",&world.autoCleanup));
        if(ImGui::IsItemHovered())ImGui::SetTooltip("模拟运行时，世界坐标 Y 低于最小值时销毁对象及其子对象。当前场景相机除外。");
        if(world.autoCleanup&&ImGui::TreeNodeEx("清理参数",ImGuiTreeNodeFlags_DefaultOpen)){
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*.55f);
            ParameterReset::edit(world.minimumY,defaults.minimumY,
                ImGui::DragFloat("Y 轴最小值（米）",&world.minimumY,1.f,0.f,0.f,"%.2f"));
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
};
}
