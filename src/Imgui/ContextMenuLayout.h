#pragma once
#include "Core/EditorPresentation.h"
#include <imgui.h>

namespace engine {
// Scope to the popup and its submenus only. Dialogs keep the editor theme.
struct ContextMenuLayout {
    ContextMenuLayout() {
        const float scale=ImGui::GetFontSize()/16.f;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/x/1",7)*scale,EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/y/1",4)*scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/x/2",4)*scale,EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/y/2",4)*scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/x/3",3)*scale,EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/y/3",1)*scale));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize,0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding,4.f*scale);
        // Keep the theme's contrast, with a slight tint to separate the menu from its panel.
        auto bg=ImGui::GetStyleColorVec4(ImGuiCol_PopupBg);
        const auto tint=ImGui::GetStyleColorVec4(ImGuiCol_HeaderHovered);
        bg.x+=(tint.x-bg.x)*.12f;
        bg.y+=(tint.y-bg.y)*.12f;
        bg.z+=(tint.z-bg.z)*.12f;
        ImGui::PushStyleColor(ImGuiCol_PopupBg,bg);
    }
    ContextMenuLayout(const ContextMenuLayout&)=delete;
    ContextMenuLayout& operator=(const ContextMenuLayout&)=delete;
    ~ContextMenuLayout(){ImGui::PopStyleColor();ImGui::PopStyleVar(5);}
};
} // namespace engine
