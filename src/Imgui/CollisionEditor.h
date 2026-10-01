#pragma once
#include "Physics/ConvexDecomposition.h"
#include <imgui.h>
namespace engine {
class CollisionEditor final {
public:
    static bool draw(CollisionSettings& value,bool primitive=false,bool authored=false) {
        const char* names[]={"无碰撞","单凸包","多凸包分解","基础形状","模型自带碰撞"};
        bool changed=false;
        if(ImGui::BeginCombo("碰撞生成方式",names[static_cast<int>(value.mode)])) {
            for(int i=0;i<5;++i) {
                if((i==3&&!primitive)||(i==4&&!authored))continue;
                if(ImGui::Selectable(names[i],static_cast<int>(value.mode)==i)){value.mode=static_cast<CollisionMode>(i);changed=true;}
            }
            ImGui::EndCombo();
        }
        if(value.mode==CollisionMode::SingleConvex||value.mode==CollisionMode::Decomposition||value.mode==CollisionMode::Authored) {
            ImGui::DragInt("凸包顶点上限",&value.maxVertices,1,4,255,"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
        }
        if(value.mode==CollisionMode::Decomposition) {
            ImGui::DragInt("凸包数量上限",&value.maxHulls,1,1,128,"%d",ImGuiSliderFlags_AlwaysClamp);
            changed|=ImGui::IsItemDeactivatedAfterEdit();
            changed|=ImGui::Combo("精细度",&value.quality,"低\0中\0高\0");
        }
        return changed;
    }
};
}
