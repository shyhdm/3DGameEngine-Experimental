#pragma once
#include <imgui.h>
#include <cmath>
#include <cstdio>

namespace engine {
class Debuger final {
public:
    void draw(float deltaTime) {
        if (std::isfinite(deltaTime) && deltaTime>0) {
            elapsed_+=deltaTime; ++frames_;
            if (elapsed_>=0.5) { fps_=static_cast<float>(frames_/elapsed_); elapsed_=0; frames_=0; }
        }
        drawFps(fps_);
    }
    [[nodiscard]] float fps() const noexcept { return fps_; }
private:
    double elapsed_=0;
    unsigned int frames_=0;
    float fps_=0;
    void drawFps(float fps) const {
        char text[64]; std::snprintf(text,sizeof(text),"FPS: %.0f",fps);
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        ImGui::GetBackgroundDrawList()->AddText(ImGui::GetFont(),16*scale,
            ImVec2(viewport->WorkPos.x+2*scale,viewport->WorkPos.y+2*scale),IM_COL32_WHITE,text);
    }
};
} // namespace engine
