#pragma once
#include "Scene/PrefabParameters.h"
#include "Imgui/EditWidgets.h"
namespace engine {
class PrefabPhysicsEditor final {
public:
    static void draw(PrefabPhysics& p,bool hinge=false) {
        ImGui::BeginDisabled(p.isStatic);
        EditWidgets::DragFloat("密度",&p.density,.05f,.0001f,1e6f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        if(hinge) {
            EditWidgets::DragFloat("最小角度（度）",&p.lowerDegrees,.1f,-179,p.upperDegrees-.01f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            EditWidgets::DragFloat("最大角度（度）",&p.upperDegrees,.1f,p.lowerDegrees+.01f,179,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        }
    }
};
}
