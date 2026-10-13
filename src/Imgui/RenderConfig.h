#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include <imgui.h>
#include <algorithm>
#include <functional>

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
            settings.rayTracing=previous.rayTracing;settings.skybox=previous.skybox;settings.lightingModel=previous.lightingModel;settings.blinnPhong=previous.blinnPhong;settings.cookTorranceGGX=previous.cookTorranceGGX;settings.rayParameters=previous.rayParameters;settings.volumetricFog=previous.volumetricFog;settings.bloom=previous.bloom;settings.lensFlare=previous.lensFlare;settings.caustics=previous.caustics;
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
    static void drawLighting(RenderSettings& settings,bool hardware=false,const std::string& rayStatus={},const std::function<bool()>& detectHardware={}) {
        if(!ImGui::CollapsingHeader("光照配置")) return;
        ImGui::PushID("LightingConfig");
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*0.60f);
        int model=static_cast<int>(settings.lightingModel);
        if(ImGui::Combo("光照模型",&model,"Lambert + Blinn-Phong\0PBR+GGX\0"))
            settings.lightingModel=static_cast<LightingModel>(model);
        if(settings.lightingModel!=LightingModel::CookTorranceGGX)settings.rayTracing=false;
        auto& lighting=settings.lighting();
        ImGui::SliderFloat("曝光（EV）",&lighting.exposureEV,-6,6,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("环境光强度",&lighting.environmentStrength,0,4,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("天空盒",&settings.skybox);
        ImGui::Checkbox("Bloom 泛光",&settings.bloom.enabled);
        if(settings.bloom.enabled&&ImGui::TreeNode("泛光参数")){
            ImGui::SliderFloat("强度",&settings.bloom.strength,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("阈值",&settings.bloom.threshold,0,20,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("扩散范围",&settings.bloom.radius,.5f,3,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
        ImGui::Checkbox("镜头耀斑",&settings.lensFlare.enabled);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("可见太阳和明亮表面的镜头光斑与光环；独立于 Bloom，屏幕外光源不生成耀斑。");
        if(settings.lensFlare.enabled&&ImGui::TreeNode("耀斑参数")){
            auto& flare=settings.lensFlare;
            ImGui::SliderFloat("强度",&flare.strength,0,2,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("阈值",&flare.threshold,0,30,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("光斑间距",&flare.ghostSpacing,.1f,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("光环半径",&flare.haloRadius,.05f,.6f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("色散",&flare.chromaticAberration,0,.02f,"%.4f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("星芒强度",&flare.starStrength,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("星芒长度",&flare.starLength,.02f,.3f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("旋转角度",&flare.rotation,0,180,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::Combo("光斑形状",&flare.apertureShape,"圆形\0六边形\0");
            ImGui::SliderFloat("光斑柔化",&flare.apertureSoftness,.05f,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::TreePop();
        }
        ImGui::Checkbox("体积光",&settings.volumetricFog.enabled);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("太阳、点光源和聚光灯在空气中的散射与光束；复用阴影遮挡。增加渲染开销，独立于光追开关。");
        if(settings.volumetricFog.enabled&&ImGui::TreeNode("体积光参数")) {
            auto& fog=settings.volumetricFog;
            ImGui::SliderFloat("雾密度",&fog.density,0,.2f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("前向散射",&fog.anisotropy,-.9f,.9f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("雾范围",&fog.distance,1,100,"%.1f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("高度衰减",&fog.heightFalloff,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::ColorEdit3("雾散射颜色",&fog.albedo.x,ImGuiColorEditFlags_NoInputs);
            ImGui::TreePop();
        }
        if(settings.lightingModel==LightingModel::CookTorranceGGX){
        if(ImGui::Checkbox(settings.rayTracing&&hardware?"光线追踪(硬件)###RayTracing":"光线追踪###RayTracing",&settings.rayTracing)&&settings.rayTracing) {
            hardware=detectHardware?detectHardware():hardware;
            settings.rayParameters.hardware=hardware;
        }
        if(settings.rayTracing&&!rayStatus.empty())ImGui::TextWrapped("%s",rayStatus.c_str());
        if(settings.rayTracing&&ImGui::TreeNode("光追参数")) {
            auto& parameters=settings.rayParameters;
            const char* giNames[]={"屏幕探针","辐射级联"};
            int giMode=parameters.radianceCascades?1:0;
            parameters.screenProbeGI=!parameters.radianceCascades;
            if(ImGui::BeginCombo("全局光照",giNames[giMode])){
                for(int mode=0;mode<2;++mode){
                    ImGui::BeginDisabled(mode==1&&!hardware);
                    if(ImGui::Selectable(giNames[mode],giMode==mode)){
                        if(mode==1&&giMode!=mode)parameters.spatialProbeLod=true;
                        parameters.radianceCascades=mode==1;parameters.screenProbeGI=mode==0;
                    }
                    if(mode==1&&ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("世界空间辐射级联，需要硬件光线追踪支持。");
                    if(giMode==mode)ImGui::SetItemDefaultFocus();
                    ImGui::EndDisabled();
                }
                ImGui::EndCombo();
            }
            ImGui::Checkbox("显示探针",&parameters.showProbes);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("显示实际GI探针位置：屏幕探针为黄色小点，辐射级联按层级着色；被物体遮挡的探针不显示。");
            ImGui::SliderFloat("光追分辨率",&parameters.resolution,.25f,1.f,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderInt("采样",&parameters.samples,1,32,"%d",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("用于玻璃透射及保留的间接光路径。");
            if(parameters.screenProbeGI||parameters.radianceCascades){ImGui::SliderInt(parameters.radianceCascades?"回退采样":"间接光采样",&parameters.giSamples,1,32,"%d",ImGuiSliderFlags_AlwaysClamp);if(ImGui::IsItemHovered())ImGui::SetTooltip(parameters.radianceCascades?"表面附近没有可见的世界空间探针时，用于回退追踪的新路径数。":"用于普通PBR材质场景的间接光。包含玻璃等特殊材质时使用原采样设置。");}
            ImGui::SliderInt("反弹",&parameters.bounces,1,4,"%d",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::IsItemHovered())ImGui::SetTooltip(parameters.radianceCascades?"玻璃等路径最多4次反弹；辐射级联目前为1次漫反射反弹，设置2及以上启用第2次，不会继续增加级联反弹。":"反射、玻璃透射和间接光的最大路径次数。");
            ImGui::Checkbox("降噪",&parameters.denoise);
            ImGui::Checkbox("光照复用",&parameters.reuse);
            ImGui::Checkbox("粗糙反射复用",&parameters.roughReflectionReuse);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("普通粗糙非金属表面复用间接光，减少反射追踪；光滑、金属与特殊材质保留精确反射。宽泛反射是近似值，可关闭对比。");
            if(parameters.radianceCascades){
                ImGui::BeginDisabled(!hardware);
                ImGui::Checkbox("空间分辨率 LOD",&parameters.spatialProbeLod);
                ImGui::Checkbox("LOD 彩色图块调试",&parameters.probeLodDebug);
                static int pendingCascadeCount=3;
                static bool editingCascadeCount=false;
                if(!editingCascadeCount)pendingCascadeCount=parameters.cascadeCount;
                bool cascadeCountChanged=ImGui::SliderInt("级联层数",&pendingCascadeCount,1,7,"%d",ImGuiSliderFlags_AlwaysClamp);
                editingCascadeCount=ImGui::IsItemActive();
                if(ImGui::IsItemDeactivatedAfterEdit()||(cascadeCountChanged&&!editingCascadeCount))parameters.cascadeCount=pendingCascadeCount;
                parameters.gatherCascade=std::clamp(parameters.gatherCascade,0,parameters.cascadeCount-1);
                ImGui::SliderInt("重建层级",&parameters.gatherCascade,0,parameters.cascadeCount-1,"%d",ImGuiSliderFlags_AlwaysClamp);
                if(ImGui::IsItemHovered())ImGui::SetTooltip("选择输出间接光的级联层：0为最细层，较高层更粗；每层均使用稀疏哈希，空间分辨率LOD按照到相机的直线距离选择图块，呈球形分布。");
                ImGui::SliderFloat("距离倍率",&parameters.cascadeDistanceMultiplier,.05f,4.f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                if(ImGui::IsItemHovered())ImGui::SetTooltip("缩放级联追踪的距离区间，不改变探针间距；最后一层仍负责远距离光照。");
                ImGui::BeginDisabled(!parameters.spatialProbeLod);
                ImGui::SliderFloat("探针间距倍率",&parameters.probeStepMultiplier,.25f,4.f,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("世界空间探针间距倍率：小于1更密，大于1更疏。启用空间LOD后，远处平坦区域按2×2或4×4像素共享GI重建及回退；深度、法线和对象边界保持精细计算。");
                ImGui::EndDisabled();
                ImGui::EndDisabled();
            }
            if(!parameters.radianceCascades&&parameters.screenProbeGI){
            ImGui::BeginDisabled(!parameters.reuse);
            ImGui::Checkbox("世界空间光照缓存",&parameters.worldSpaceGI);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("相机移动后复用有效的表面间接光；场景或光照变化时重新更新。");
            ImGui::EndDisabled();
            }
            ImGui::TreePop();
        }
        if(settings.rayTracing) {
            ImGui::Checkbox("玻璃焦散",&settings.caustics.enabled);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("太阳穿过光滑玻璃后聚集到表面的光照；需要开启光线追踪并使用 PBR 光照。");
            if(settings.caustics.enabled&&ImGui::TreeNode("焦散参数")){
                ImGui::SliderInt("光子分辨率",&settings.caustics.photonResolution,64,512,"%d",ImGuiSliderFlags_AlwaysClamp);
                float smoothing=settings.caustics.radius/.035f*2.f;
                if(ImGui::SliderFloat("焦散平滑度",&smoothing,.005f/.035f*2.f,.5f/.035f*2.f,"%.2f",ImGuiSliderFlags_AlwaysClamp))settings.caustics.radius=smoothing*.035f*.5f;
                if(ImGui::IsItemHovered())ImGui::SetTooltip("调整光束椭圆的覆盖范围，默认 2。增大可减少颗粒，但会模糊细节；不改变光子的总能量。");
                ImGui::SliderFloat("焦散作用距离",&settings.caustics.maxDistance,.1f,10.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                if(ImGui::IsItemHovered())ImGui::SetTooltip("限制光离开玻璃后到接收面的距离（世界单位），边缘渐隐。减小可让焦散集中在玻璃附近。");
                ImGui::SliderFloat("强度",&settings.caustics.strength,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                ImGui::TreePop();
            }
        }
        }
        if(ImGui::Button("恢复默认")) {
            RenderSettings defaults;defaults.lightingModel=settings.lightingModel;
            lighting=defaults.lighting();settings.volumetricFog=defaults.volumetricFog;settings.bloom=defaults.bloom;settings.lensFlare=defaults.lensFlare;settings.caustics=defaults.caustics;settings.skybox=defaults.skybox;settings.rayTracing=defaults.rayTracing;settings.rayParameters=defaults.rayParameters;settings.rayParameters.hardware=hardware;
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
};
} // namespace engine
