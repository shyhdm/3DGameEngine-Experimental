#pragma once
#include "Core/EditorPresentation.h"
#include "Scene/PrefabParameters.h"
#include "Imgui/EditWidgets.h"
namespace engine {
class PrefabPhysicsEditor final {
public:
    static void draw(PrefabPhysics& p,bool hinge=false,PrefabPhysics defaults={}) {
        ImGui::BeginDisabled(p.isStatic);
        EditWidgets::parameter(p.density,defaults.density,EditWidgets::DragFloat(EditorPresentation::label("presentation/PrefabPhysicsEditor/text/密度","密度").c_str(),&p.density,EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/密度/speed/1",.05f),EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/密度/minimum/1",.0001f),EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/密度/maximum/1",1e6f),"%.3f",ImGuiSliderFlags_AlwaysClamp));
        ImGui::EndDisabled();
        if(hinge) {
            EditWidgets::parameter(p.lowerDegrees,std::min(defaults.lowerDegrees,p.upperDegrees-.01f),EditWidgets::DragFloat(EditorPresentation::label("presentation/PrefabPhysicsEditor/text/最小角度（度）","最小角度（度）").c_str(),&p.lowerDegrees,EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/最小角度（度）/speed/1",.1f),EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/最小角度（度）/minimum/1",-179),p.upperDegrees-.01f,"%.3f",ImGuiSliderFlags_AlwaysClamp));
            EditWidgets::parameter(p.upperDegrees,std::max(defaults.upperDegrees,p.lowerDegrees+.01f),EditWidgets::DragFloat(EditorPresentation::label("presentation/PrefabPhysicsEditor/text/最大角度（度）","最大角度（度）").c_str(),&p.upperDegrees,EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/最大角度（度）/speed/1",.1f),p.lowerDegrees+.01f,EditorPresentation::number<float>("presentation/PrefabPhysicsEditor/DragFloat/最大角度（度）/maximum/1",179),"%.3f",ImGuiSliderFlags_AlwaysClamp));
        }
    }
};
}
