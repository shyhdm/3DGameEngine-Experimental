#pragma once
#include "Physics/SoftBody/SurfaceBody.h"
#include <imgui.h>

namespace engine {
template<class Edit> inline void drawClothParameters(Edit edit){
    for(bool air:{false,true}){
        if(!ImGui::TreeNodeEx(air?"空气动力学":"织物属性",ImGuiTreeNodeFlags_DefaultOpen))continue;
        for(const auto& field:clothFields)
            if(field.showInInspector&&field.air==air)edit(field);
        ImGui::TreePop();
    }
}
}
