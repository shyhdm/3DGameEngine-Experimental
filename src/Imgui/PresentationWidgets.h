#pragma once
#include "Core/EditorPresentation.h"
#include <imgui.h>
#include <map>
#include <string>
namespace engine {
class PresentationWidgets {
public:
    static void initialSize(const char* key,ImVec2 size) {
        // Compare configured logical dimensions, not a user's dragged window size.
        // A saved rule changes the size once; subsequent frames preserve user sizing.
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        const ImVec2 logical{size.x/dpi,size.y/dpi};
        static std::map<std::string,ImVec2> previous;
        const auto [it,inserted]=previous.try_emplace(key,logical);
        const bool changed=!inserted&&(it->second.x!=logical.x||it->second.y!=logical.y);
        it->second=logical;
        ImGui::SetNextWindowSize(size,changed?ImGuiCond_Always:ImGuiCond_FirstUseEver);
    }
};
}
