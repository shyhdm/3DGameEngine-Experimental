#pragma once
#include <imgui.h>

namespace engine {
class CheckboxFlow final {
public:
    explicit CheckboxFlow(bool enabled=true):enabled_(enabled),right_(ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x){}
    void next(const char* label){
        if(!enabled_)return;
        const auto& style=ImGui::GetStyle();
        const float text=ImGui::CalcTextSize(label,nullptr,true).x;
        const float width=ImGui::GetFrameHeight()+(text>0?style.ItemInnerSpacing.x+text:0);
        if(started_&&ImGui::GetItemRectMax().x+style.ItemSpacing.x+width<=right_+.5f)ImGui::SameLine();
        started_=true;
    }
private:
    bool enabled_=true,started_=false;float right_=0;
};
}
