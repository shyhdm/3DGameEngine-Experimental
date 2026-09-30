#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include <imgui.h>
#include <algorithm>

namespace engine {
class RenderConfig final {
public:
    static void draw(RenderSettings& settings) {
        if(!ImGui::CollapsingHeader("渲染配置")) return;
        ImGui::PushID("RenderConfig");
        int mode=settings.wireframe?1:0;
        ImGui::TextUnformatted("显示模式");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##DisplayMode",&mode,"渲染\0线框\0")) settings.wireframe=mode==1;
        ImGui::Checkbox("深度测试",&settings.depthTest);
        ImGui::Checkbox("深度写入",&settings.depthWrite);
        ImGui::Checkbox("背面剔除",&settings.cullBackFaces);
        if(settings.wireframe) {
            GLfloat range[2]={1,1};
            glGetFloatv(0x846E /* GL_ALIASED_LINE_WIDTH_RANGE */,range);
            const float maximum=std::max(1.0f,std::min(range[1],10.0f));
            ImGui::BeginDisabled(maximum<=1.0f);
            ImGui::TextUnformatted("线宽");
            ImGui::SetNextItemWidth(-1);
            ImGui::SliderFloat("##LineWidth",&settings.lineWidth,1.0f,maximum,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
        }
        ImGui::ColorEdit3("背景颜色",&settings.background.x,ImGuiColorEditFlags_NoInputs);
        if(ImGui::Button("恢复默认")) settings=RenderSettings{};
        ImGui::PopID();
    }
};
} // namespace engine
