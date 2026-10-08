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
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        int mode=settings.wireframe?1:0;
        if(ImGui::Combo("显示模式",&mode,"渲染\0线框\0")) settings.wireframe=mode==1;
        ImGui::Checkbox("深度测试",&settings.depthTest);
        ImGui::Checkbox("深度写入",&settings.depthWrite);
        ImGui::Checkbox("背面剔除",&settings.cullBackFaces);
        if(settings.wireframe) {
            GLfloat range[2]={1,1};
            glGetFloatv(0x846E /* GL_ALIASED_LINE_WIDTH_RANGE */,range);
            const float maximum=std::max(1.0f,std::min(range[1],10.0f));
            ImGui::BeginDisabled(maximum<=1.0f);
            ImGui::SliderFloat("线宽",&settings.lineWidth,1.0f,maximum,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
        }
        ImGui::BeginDisabled(settings.skybox);
        ImGui::ColorEdit3("背景颜色",&settings.background.x,ImGuiColorEditFlags_NoInputs);
        ImGui::EndDisabled();
        if(ImGui::Button("恢复默认")) {
            const auto previous=settings;settings=RenderSettings{};
            settings.rayTracing=previous.rayTracing;settings.skybox=previous.skybox;settings.lightingModel=previous.lightingModel;settings.blinnPhong=previous.blinnPhong;settings.cookTorranceGGX=previous.cookTorranceGGX;settings.rayParameters=previous.rayParameters;
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
    static void drawLighting(RenderSettings& settings,bool hardware=false,const std::string& rayStatus={}) {
        if(!ImGui::CollapsingHeader("光照配置")) return;
        ImGui::PushID("LightingConfig");
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        int model=static_cast<int>(settings.lightingModel);
        if(ImGui::Combo("光照模型",&model,"Lambert + Blinn-Phong\0Cook-Torrance GGX\0"))
            settings.lightingModel=static_cast<LightingModel>(model);
        auto& lighting=settings.lighting();
        ImGui::SliderFloat("曝光（EV）",&lighting.exposureEV,-6,6,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("环境光强度",&lighting.environmentStrength,0,4,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("天空盒",&settings.skybox);
        ImGui::Checkbox("光线追踪###RayTracing",&settings.rayTracing);
        if(settings.rayTracing) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!hardware);
            ImGui::Checkbox("硬件优化",&settings.rayParameters.hardware);
            ImGui::EndDisabled();
        }
        if(settings.rayTracing&&!rayStatus.empty())ImGui::TextWrapped("%s",rayStatus.c_str());
        if(settings.rayTracing&&ImGui::TreeNode("光追参数")) {
            auto& parameters=settings.rayParameters;
            ImGui::SliderFloat("分辨率",&parameters.resolution,.25f,1.f,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderInt("采样",&parameters.samples,1,32,"%d",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("间接光采样数量；增加可减少噪点，同时增加开销。");
            ImGui::SliderInt("反弹",&parameters.bounces,1,4,"%d",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("反射、玻璃透射和间接光的最大路径次数。");
            ImGui::Checkbox("降噪",&parameters.denoise);
            ImGui::Checkbox("光照复用",&parameters.reuse);
            ImGui::Checkbox("屏幕探针间接光",&parameters.screenProbeGI);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("共享间接光探针，保留渲染分辨率；不可靠的几何边缘单独追踪。实验功能，可能损失细小光照变化。");
            ImGui::TreePop();
        }
        if(ImGui::Button("恢复默认")) {
            RenderSettings defaults;defaults.lightingModel=settings.lightingModel;
            lighting=defaults.lighting();settings.skybox=defaults.skybox;settings.rayTracing=defaults.rayTracing;settings.rayParameters=defaults.rayParameters;settings.rayParameters.hardware=hardware;
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
};
} // namespace engine
