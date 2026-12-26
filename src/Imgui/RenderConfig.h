#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Core/EditorRenderPanelApi.h"
#include <imgui.h>
#include <algorithm>
#include <functional>

namespace engine {
class RenderConfig final {
public:
    static void draw(RenderSettings& settings,float maximumLineWidth=1.f,bool hardware=false,const std::string& rayStatus={},const std::function<bool()>& detectHardware={},EditorRenderPanelState* state=nullptr) {
        if(!ImGui::CollapsingHeader(EditorPresentation::label("presentation/RenderConfig/text/渲染配置","渲染配置").c_str()))return;
        ImGui::PushID("RenderConfig");
        if(ImGui::BeginTabBar("ConfigurationTabs")){
            if(ImGui::BeginTabItem("渲染")){drawRendering(settings,maximumLineWidth);ImGui::EndTabItem();}
            if(ImGui::BeginTabItem("光照")){drawLighting(settings,hardware,rayStatus,detectHardware,state);ImGui::EndTabItem();}
            if(ImGui::BeginTabItem("图形")){drawGraphics(settings);ImGui::EndTabItem();}
            ImGui::EndTabBar();
        }
        ImGui::PopID();
    }
private:
    inline static const RenderSettings initial{};
    static void drawRendering(RenderSettings& settings,float maximumLineWidth){
        ImGui::PushID("Rendering");ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.6f);
        int mode=settings.wireframe?1:settings.particleVoxels?2:0;
        if(ParameterReset::edit(mode,int(initial.wireframe),ImGui::Combo(EditorPresentation::label("presentation/RenderConfig/text/显示模式","显示模式").c_str(),&mode,"渲染\0线框\0粒子体素\0"))){
            settings.wireframe=mode==1;
            settings.particleVoxels=mode==2;
        }
        ParameterReset::edit(settings.depthTest,initial.depthTest,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/深度测试","深度测试").c_str(),&settings.depthTest));
        ParameterReset::edit(settings.depthWrite,initial.depthWrite,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/深度写入","深度写入").c_str(),&settings.depthWrite));
        ParameterReset::edit(settings.cullBackFaces,initial.cullBackFaces,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/背面剔除","背面剔除").c_str(),&settings.cullBackFaces));
        if(settings.wireframe) {
            const float maximum=std::clamp(maximumLineWidth,1.f,10.f);
            ImGui::BeginDisabled(maximum<=1.0f);
            ParameterReset::edit(settings.lineWidth,initial.lineWidth,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/线宽","线宽").c_str(),&settings.lineWidth,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/线宽/minimum/1",1.0f),maximum,"%.1f",ImGuiSliderFlags_AlwaysClamp));
            ImGui::EndDisabled();
        }
        ImGui::BeginDisabled(settings.skybox);
        ParameterReset::edit(settings.background,initial.background,ImGui::ColorEdit3(EditorPresentation::label("presentation/RenderConfig/text/背景颜色","背景颜色").c_str(),&settings.background.x,ImGuiColorEditFlags_NoInputs|ImGuiColorEditFlags_NoOptions));
        ImGui::EndDisabled();
        if(ImGui::Button("恢复默认")){
            RenderSettings defaults;settings.wireframe=defaults.wireframe;settings.particleVoxels=defaults.particleVoxels;settings.depthTest=defaults.depthTest;settings.depthWrite=defaults.depthWrite;settings.cullBackFaces=defaults.cullBackFaces;settings.lineWidth=defaults.lineWidth;settings.background=defaults.background;
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
    static void drawLighting(RenderSettings& settings,bool hardware,const std::string& rayStatus,const std::function<bool()>& detectHardware,EditorRenderPanelState* state){
        ImGui::PushID("LightingConfig");ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.6f);
        int model=static_cast<int>(settings.lightingModel);
        if(ParameterReset::edit(model,int(initial.lightingModel),ImGui::Combo(EditorPresentation::label("presentation/RenderConfig/text/光照模型","光照模型").c_str(),&model,"Lambert + Blinn-Phong\0PBR+GGX\0")))
            settings.lightingModel=static_cast<LightingModel>(model);
        if(settings.lightingModel!=LightingModel::CookTorranceGGX)settings.rayTracing=false;
        auto& lighting=settings.lighting();
        const auto& defaultLight=settings.lightingModel==LightingModel::BlinnPhong?initial.blinnPhong:initial.cookTorranceGGX;
        ParameterReset::edit(lighting.exposureEV,defaultLight.exposureEV,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/曝光（EV）","曝光（EV）").c_str(),&lighting.exposureEV,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/曝光（EV）/minimum/1",-6),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/曝光（EV）/maximum/1",6),"%.2f",ImGuiSliderFlags_AlwaysClamp));
        ParameterReset::edit(lighting.environmentStrength,defaultLight.environmentStrength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/环境光强度","环境光强度").c_str(),&lighting.environmentStrength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/环境光强度/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/环境光强度/maximum/1",4),"%.2f",ImGuiSliderFlags_AlwaysClamp));
        if(settings.lightingModel==LightingModel::CookTorranceGGX){
        if(ParameterReset::edit(settings.rayTracing,initial.rayTracing,ImGui::Checkbox(settings.rayTracing&&hardware?"光线追踪(硬件)###RayTracing":"光线追踪###RayTracing",&settings.rayTracing))&&settings.rayTracing) {
            hardware=detectHardware?detectHardware():hardware;
            settings.rayParameters.hardware=hardware;
        }
        if(settings.rayTracing&&!rayStatus.empty())ImGui::TextWrapped("%s",rayStatus.c_str());
        if(settings.rayTracing&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/光追参数","光追参数").c_str())) {
            auto& parameters=settings.rayParameters;
            const char* giNames[]={"逐像素光追","辐射级联 RC"};
            int giMode=parameters.radianceCascades?1:0;
            if(ImGui::BeginCombo(EditorPresentation::label("presentation/RenderConfig/text/全局光照","全局光照").c_str(),giNames[giMode])){
                for(int mode=0;mode<2;++mode){
                    ImGui::BeginDisabled(mode!=0&&(!hardware||settings.lightingModel==LightingModel::BlinnPhong));
                    if(ImGui::Selectable(giNames[mode],giMode==mode)){
                        parameters.radianceCascades=mode==1;
                    }
                    if(mode!=0&&ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/需要硬件光线追踪和 PBR 光照。","需要硬件光线追踪和 PBR 光照。").c_str());
                    if(giMode==mode)ImGui::SetItemDefaultFocus();
                    ImGui::EndDisabled();
                }
                ImGui::EndCombo();
            }else ParameterReset::edit(parameters.radianceCascades,initial.rayParameters.radianceCascades);
            ParameterReset::edit(parameters.sceneRadius,initial.rayParameters.sceneRadius,ImGui::DragFloat(EditorPresentation::label("presentation/RenderConfig/text/光追范围（米）","光追范围（米）").c_str(),&parameters.sceneRadius,1.f,10.f,10000.f,"%.0f",ImGuiSliderFlags_AlwaysClamp));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("仅摄像机附近的物体参与光追；远景继续正常显示。范围外的物体不会贡献反射、间接光或光追遮挡。");
            ParameterReset::edit(parameters.resolution,initial.rayParameters.resolution,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/光追分辨率","光追分辨率").c_str(),&parameters.resolution,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光追分辨率/minimum/1",.25f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光追分辨率/maximum/1",1.f),"%.2fx",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(parameters.samples,initial.rayParameters.samples,ImGui::SliderInt(EditorPresentation::label("presentation/RenderConfig/text/采样","采样").c_str(),&parameters.samples,EditorPresentation::number("presentation/RenderConfig/SliderInt/采样/minimum/1",1),EditorPresentation::number("presentation/RenderConfig/SliderInt/采样/maximum/1",32),"%d",ImGuiSliderFlags_AlwaysClamp));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/用于玻璃透射路径；间接光采样单独设置。","用于玻璃透射路径；间接光采样单独设置。").c_str());
            ParameterReset::edit(parameters.giSamples,initial.rayParameters.giSamples,ImGui::SliderInt(parameters.radianceCascades?"回退采样":"间接光采样",&parameters.giSamples,EditorPresentation::number("presentation/RenderConfig/SliderInt/layout/minimum/1",1),EditorPresentation::number("presentation/RenderConfig/SliderInt/layout/maximum/1",32),"%d",ImGuiSliderFlags_AlwaysClamp));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",parameters.radianceCascades?"表面附近没有可见的世界空间探针时，用于回退追踪的新路径数。":"逐像素模式每个像素的新路径数。");
            ParameterReset::edit(parameters.bounces,initial.rayParameters.bounces,ImGui::SliderInt(EditorPresentation::label("presentation/RenderConfig/text/反弹","反弹").c_str(),&parameters.bounces,EditorPresentation::number("presentation/RenderConfig/SliderInt/反弹/minimum/1",1),EditorPresentation::number("presentation/RenderConfig/SliderInt/反弹/maximum/1",4),"%d",ImGuiSliderFlags_AlwaysClamp));
            if(ImGui::IsItemHovered())ImGui::SetTooltip(parameters.radianceCascades?"玻璃等路径最多4次反弹；辐射级联目前为1次漫反射反弹，设置2及以上启用第2次，不会继续增加级联反弹。":"反射、玻璃透射和间接光的最大路径次数。");
            if(parameters.radianceCascades&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/辐射级联参数","辐射级联参数").c_str())){
                ImGui::BeginDisabled(!hardware);
                ParameterReset::edit(parameters.showProbes,initial.rayParameters.showProbes,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/显示探针","显示探针").c_str(),&parameters.showProbes));
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/RC 按层级着色显示采样位置；遮挡位置不显示。","RC 按层级着色显示采样位置；遮挡位置不显示。").c_str());
                ParameterReset::edit(parameters.probeLodDebug,initial.rayParameters.probeLodDebug,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/LOD 彩色图块调试","LOD 彩色图块调试").c_str(),&parameters.probeLodDebug));
                static EditorRenderPanelState localState;
                auto& editState=state?*state:localState;
                auto& pendingCascadeCount=editState.pendingCascadeCount;
                auto& editingCascadeCount=editState.editingCascadeCount;
                if(!editingCascadeCount)pendingCascadeCount=parameters.cascadeCount;
                bool cascadeCountChanged=ParameterReset::edit(pendingCascadeCount,initial.rayParameters.cascadeCount,ImGui::SliderInt(EditorPresentation::label("presentation/RenderConfig/text/级联层数","级联层数").c_str(),&pendingCascadeCount,EditorPresentation::number("presentation/RenderConfig/SliderInt/级联层数/minimum/1",1),EditorPresentation::number("presentation/RenderConfig/SliderInt/级联层数/maximum/1",7),"%d",ImGuiSliderFlags_AlwaysClamp));
                editingCascadeCount=ImGui::IsItemActive();
                if(ImGui::IsItemDeactivatedAfterEdit()||(cascadeCountChanged&&!editingCascadeCount))parameters.cascadeCount=pendingCascadeCount;
                parameters.gatherCascade=std::clamp(parameters.gatherCascade,0,parameters.cascadeCount-1);
                ParameterReset::edit(parameters.gatherCascade,initial.rayParameters.gatherCascade,ImGui::SliderInt(EditorPresentation::label("presentation/RenderConfig/text/重建层级","重建层级").c_str(),&parameters.gatherCascade,EditorPresentation::number("presentation/RenderConfig/SliderInt/重建层级/minimum/1",0),parameters.cascadeCount-1,"%d",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/选择输出间接光的级联层：0为最细层，较高层更粗；每层均使用稀疏哈希，空间分辨率LOD按照到相机的直线距离选择图块，呈球形分布。","选择输出间接光的级联层：0为最细层，较高层更粗；每层均使用稀疏哈希，空间分辨率LOD按照到相机的直线距离选择图块，呈球形分布。").c_str());
                ParameterReset::edit(parameters.cascadeDistanceMultiplier,initial.rayParameters.cascadeDistanceMultiplier,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/距离倍率","距离倍率").c_str(),&parameters.cascadeDistanceMultiplier,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/距离倍率/minimum/1",.05f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/距离倍率/maximum/1",4.f),"%.3f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/缩放级联追踪的距离区间，不改变探针间距；最后一层仍负责远距离光照。","缩放级联追踪的距离区间，不改变探针间距；最后一层仍负责远距离光照。").c_str());
                ParameterReset::edit(parameters.probeStepMultiplier,initial.rayParameters.probeStepMultiplier,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/探针间距倍率","探针间距倍率").c_str(),&parameters.probeStepMultiplier,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/探针间距倍率/minimum/1",.25f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/探针间距倍率/maximum/1",4.f),"%.3f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/世界空间探针间距倍率：小于1更密，大于1更疏。启用空间LOD后，远处平坦区域按2×2或4×4像素共享GI重建及回退；深度、法线和对象边界保持精细计算。","世界空间探针间距倍率：小于1更密，大于1更疏。启用空间LOD后，远处平坦区域按2×2或4×4像素共享GI重建及回退；深度、法线和对象边界保持精细计算。").c_str());
                ImGui::EndDisabled();
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        if(settings.rayTracing&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/光追效果","光追效果").c_str())) {
            ParameterReset::edit(settings.caustics.enabled,initial.caustics.enabled,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/玻璃焦散","玻璃焦散").c_str(),&settings.caustics.enabled));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/太阳穿过光滑玻璃后聚集到表面的光照；需要开启光线追踪并使用 PBR 光照。","太阳穿过光滑玻璃后聚集到表面的光照；需要开启光线追踪并使用 PBR 光照。").c_str());
            if(settings.caustics.enabled&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/焦散参数","焦散参数").c_str())){
                ParameterReset::edit(settings.caustics.photonResolution,initial.caustics.photonResolution,ImGui::SliderInt(EditorPresentation::label("presentation/RenderConfig/text/光子分辨率","光子分辨率").c_str(),&settings.caustics.photonResolution,EditorPresentation::number("presentation/RenderConfig/SliderInt/光子分辨率/minimum/1",64),EditorPresentation::number("presentation/RenderConfig/SliderInt/光子分辨率/maximum/1",512),"%d",ImGuiSliderFlags_AlwaysClamp));
                float smoothing=settings.caustics.radius/.035f*2.f;
                if(ParameterReset::edit(smoothing,initial.caustics.radius/.035f*2.f,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/焦散平滑度","焦散平滑度").c_str(),&smoothing,.005f/.035f*2.f,.5f/.035f*2.f,"%.2f",ImGuiSliderFlags_AlwaysClamp)))settings.caustics.radius=smoothing*.035f*.5f;
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/调整光束椭圆的覆盖范围，默认 2。增大可减少颗粒，但会模糊细节；不改变光子的总能量。","调整光束椭圆的覆盖范围，默认 2。增大可减少颗粒，但会模糊细节；不改变光子的总能量。").c_str());
                ParameterReset::edit(settings.caustics.maxDistance,initial.caustics.maxDistance,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/焦散作用距离","焦散作用距离").c_str(),&settings.caustics.maxDistance,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/焦散作用距离/minimum/1",.1f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/焦散作用距离/maximum/1",10.f),"%.2f",ImGuiSliderFlags_AlwaysClamp));
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/限制光离开玻璃后到接收面的距离（世界单位），边缘渐隐。减小可让焦散集中在玻璃附近。","限制光离开玻璃后到接收面的距离（世界单位），边缘渐隐。减小可让焦散集中在玻璃附近。").c_str());
                ParameterReset::edit(settings.caustics.strength,initial.caustics.strength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/强度","强度").c_str(),&settings.caustics.strength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/minimum/3",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/maximum/3",2),"%.2f",ImGuiSliderFlags_AlwaysClamp));
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        }
        if(ImGui::Button("恢复默认")){
            RenderSettings defaults;defaults.lightingModel=settings.lightingModel;
            lighting=defaults.lighting();settings.caustics=defaults.caustics;settings.rayTracing=defaults.rayTracing;settings.rayParameters=defaults.rayParameters;settings.rayParameters.hardware=hardware;
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
    static void drawGraphics(RenderSettings& settings){
        ImGui::PushID("Graphics");ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.6f);
        const auto filterIndex=[](int level){return level>=16?4:level>=8?3:level>=4?2:level>=2?1:0;};
        int filtering=filterIndex(settings.anisotropicFiltering);
        if(ParameterReset::edit(filtering,filterIndex(initial.anisotropicFiltering),ImGui::Combo("各向异性过滤",&filtering,"关闭\0" "2×\0" "4×\0" "8×\0" "16×\0"))){constexpr int levels[]={1,2,4,8,16};settings.anisotropicFiltering=levels[filtering];}
        int antiAliasing=std::clamp(static_cast<int>(settings.antiAliasing.mode),0,3);
        if(ParameterReset::edit(antiAliasing,int(initial.antiAliasing.mode),ImGui::Combo("抗锯齿",&antiAliasing,"关闭\0FXAA\0SMAA\0TAA\0")))settings.antiAliasing.mode=static_cast<AntiAliasingMode>(antiAliasing);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("FXAA：快速平滑边缘；SMAA：更精细的单帧边缘处理；TAA：结合多帧降低边缘闪烁，转动和遮挡变化时校验历史。");
        if(settings.antiAliasing.mode==AntiAliasingMode::TAA){ParameterReset::edit(settings.antiAliasing.historyWeight,initial.antiAliasing.historyWeight,ImGui::SliderFloat("TAA 稳定程度",&settings.antiAliasing.historyWeight,.5f,.97f,"%.2f",ImGuiSliderFlags_AlwaysClamp));if(ImGui::IsItemHovered())ImGui::SetTooltip("较高值更稳定，较低值对画面变化响应更快。");}
        int skybox=settings.skybox?int(settings.skyEnvironment)+1:0;
        if(ParameterReset::edit(skybox,initial.skybox?int(initial.skyEnvironment)+1:0,ImGui::Combo(EditorPresentation::label("presentation/RenderConfig/text/天空盒","天空盒").c_str(),&skybox,"无\0天空\0海绵宝宝\0博物馆\0"))){settings.skybox=skybox!=0;if(skybox)settings.skyEnvironment=static_cast<SkyEnvironment>(skybox-1);}
        settings.directionalShadows.cascaded=true; // Normal rendering always selects cascaded sun shadows.
        {ParameterReset::edit(settings.directionalShadows.distance,initial.directionalShadows.distance,ImGui::SliderFloat("阴影距离（米）",&settings.directionalShadows.distance,10.f,20000.f,"%.0f",ImGuiSliderFlags_Logarithmic|ImGuiSliderFlags_AlwaysClamp));if(ImGui::IsItemHovered())ImGui::SetTooltip("四层太阳阴影，覆盖距离受相机远裁剪面限制。扩大距离会增加远处投影物的绘制开销。");}
        ParameterReset::edit(settings.bloom.enabled,initial.bloom.enabled,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/Bloom 泛光","Bloom 泛光").c_str(),&settings.bloom.enabled));
        if(settings.bloom.enabled&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/泛光参数","泛光参数").c_str())){
            ParameterReset::edit(settings.bloom.strength,initial.bloom.strength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/强度","强度").c_str(),&settings.bloom.strength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/maximum/1",2),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.bloom.threshold,initial.bloom.threshold,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/阈值","阈值").c_str(),&settings.bloom.threshold,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/阈值/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/阈值/maximum/1",20),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.bloom.radius,initial.bloom.radius,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/扩散范围","扩散范围").c_str(),&settings.bloom.radius,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/扩散范围/minimum/1",.5f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/扩散范围/maximum/1",3),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ImGui::TreePop();
        }
        ParameterReset::edit(settings.lensFlare.enabled,initial.lensFlare.enabled,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/镜头耀斑","镜头耀斑").c_str(),&settings.lensFlare.enabled));
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/可见太阳和明亮表面的镜头光斑与光环；独立于 Bloom，屏幕外光源不生成耀斑。","可见太阳和明亮表面的镜头光斑与光环；独立于 Bloom，屏幕外光源不生成耀斑。").c_str());
        if(settings.lensFlare.enabled&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/耀斑参数","耀斑参数").c_str())){
            auto& flare=settings.lensFlare;
            ParameterReset::edit(flare.strength,initial.lensFlare.strength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/强度","强度").c_str(),&flare.strength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/minimum/2",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/强度/maximum/2",2),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.threshold,initial.lensFlare.threshold,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/阈值","阈值").c_str(),&flare.threshold,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/阈值/minimum/2",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/阈值/maximum/2",30),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.ghostSpacing,initial.lensFlare.ghostSpacing,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/光斑间距","光斑间距").c_str(),&flare.ghostSpacing,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光斑间距/minimum/1",.1f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光斑间距/maximum/1",1),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.haloRadius,initial.lensFlare.haloRadius,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/光环半径","光环半径").c_str(),&flare.haloRadius,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光环半径/minimum/1",.05f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光环半径/maximum/1",.6f),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.chromaticAberration,initial.lensFlare.chromaticAberration,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/色散","色散").c_str(),&flare.chromaticAberration,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/色散/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/色散/maximum/1",.02f),"%.4f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.starStrength,initial.lensFlare.starStrength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/星芒强度","星芒强度").c_str(),&flare.starStrength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/星芒强度/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/星芒强度/maximum/1",2),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.starLength,initial.lensFlare.starLength,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/星芒长度","星芒长度").c_str(),&flare.starLength,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/星芒长度/minimum/1",.02f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/星芒长度/maximum/1",.3f),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.rotation,initial.lensFlare.rotation,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/旋转角度","旋转角度").c_str(),&flare.rotation,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/旋转角度/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/旋转角度/maximum/1",180),"%.1f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(flare.apertureShape,initial.lensFlare.apertureShape,ImGui::Combo(EditorPresentation::label("presentation/RenderConfig/text/光斑形状","光斑形状").c_str(),&flare.apertureShape,"圆形\0六边形\0"));
            ParameterReset::edit(flare.apertureSoftness,initial.lensFlare.apertureSoftness,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/光斑柔化","光斑柔化").c_str(),&flare.apertureSoftness,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光斑柔化/minimum/1",.05f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/光斑柔化/maximum/1",1),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ImGui::TreePop();
        }
        ParameterReset::edit(settings.volumetricFog.enabled,initial.volumetricFog.enabled,ImGui::Checkbox(EditorPresentation::label("presentation/RenderConfig/text/体积光","体积光").c_str(),&settings.volumetricFog.enabled));
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",EditorPresentation::text("presentation/RenderConfig/text/太阳、点光源和聚光灯在空气中的散射与光束；复用阴影遮挡。增加渲染开销，独立于光追开关。","太阳、点光源和聚光灯在空气中的散射与光束；复用阴影遮挡。增加渲染开销，独立于光追开关。").c_str());
        if(settings.volumetricFog.enabled&&ImGui::TreeNode(EditorPresentation::label("presentation/RenderConfig/text/体积光参数","体积光参数").c_str())) {
            auto& fog=settings.volumetricFog;
            ParameterReset::edit(fog.density,initial.volumetricFog.density,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/雾密度","雾密度").c_str(),&fog.density,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/雾密度/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/雾密度/maximum/1",.2f),"%.3f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.sunScatter,initial.volumetricFog.sunScatter,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/方向光散射","方向光散射").c_str(),&fog.sunScatter,0.f,128.f,"%.2f",ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_Logarithmic));
            ParameterReset::edit(fog.localScatter,initial.volumetricFog.localScatter,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/局部光散射","局部光散射").c_str(),&fog.localScatter,0.f,128.f,"%.2f",ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_Logarithmic));
            ParameterReset::edit(fog.ambientScatter,initial.volumetricFog.ambientScatter,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/环境光散射","环境光散射").c_str(),&fog.ambientScatter,0.f,4.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.skyInfluence,initial.volumetricFog.skyInfluence,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/天空雾影响","天空雾影响").c_str(),&fog.skyInfluence,0.f,1.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.anisotropy,initial.volumetricFog.anisotropy,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/前向散射","前向散射").c_str(),&fog.anisotropy,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/前向散射/minimum/1",-.9f),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/前向散射/maximum/1",.9f),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.distance,initial.volumetricFog.distance,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/雾范围","雾范围").c_str(),&fog.distance,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/雾范围/minimum/1",1),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/雾范围/maximum/1",100),"%.1f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.heightFalloff,initial.volumetricFog.heightFalloff,ImGui::SliderFloat(EditorPresentation::label("presentation/RenderConfig/text/高度衰减","高度衰减").c_str(),&fog.heightFalloff,EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/高度衰减/minimum/1",0),EditorPresentation::number<float>("presentation/RenderConfig/SliderFloat/高度衰减/maximum/1",2),"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(fog.albedo,initial.volumetricFog.albedo,ImGui::ColorEdit3(EditorPresentation::label("presentation/RenderConfig/text/雾散射颜色","雾散射颜色").c_str(),&fog.albedo.x,ImGuiColorEditFlags_NoInputs|ImGuiColorEditFlags_NoOptions));
            ImGui::TreePop();
        }
        ImGui::BeginDisabled(settings.lightingModel!=LightingModel::CookTorranceGGX);
        ParameterReset::edit(settings.screenSpaceReflections.enabled,initial.screenSpaceReflections.enabled,ImGui::Checkbox("局部反射（SSR）",&settings.screenSpaceReflections.enabled));
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("PBR 不透明光滑表面反射屏幕内物体；未命中、屏幕边缘及粗糙表面回退环境贴图。光追生效时自动停用；不改变材质粗糙度。");
        if(settings.screenSpaceReflections.enabled&&ImGui::TreeNode("局部反射参数")){
            ParameterReset::edit(settings.screenSpaceReflections.distance,initial.screenSpaceReflections.distance,ImGui::SliderFloat("反射距离（米）",&settings.screenSpaceReflections.distance,.25f,100.f,"%.1f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.screenSpaceReflections.strength,initial.screenSpaceReflections.strength,ImGui::SliderFloat("反射混合强度",&settings.screenSpaceReflections.strength,0.f,1.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.screenSpaceReflections.maxRoughness,initial.screenSpaceReflections.maxRoughness,ImGui::SliderFloat("最大反射粗糙度",&settings.screenSpaceReflections.maxRoughness,.1f,.9f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.screenSpaceReflections.quality,initial.screenSpaceReflections.quality,ImGui::Combo("反射质量",&settings.screenSpaceReflections.quality,"低\0中\0高\0"));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("所有质量均使用半分辨率计算；质量仅调整采样数量或追踪精度。");
            ImGui::TreePop();
        }
        ParameterReset::edit(settings.screenSpaceGI.enabled,initial.screenSpaceGI.enabled,ImGui::Checkbox("局部间接光（SSGI）",&settings.screenSpaceGI.enabled));
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("PBR 下可见表面之间的单次漫反射反弹，包含颜色渗透。屏幕外信息由环境光补底；光追有效运行时自动停用。透明材质不参与。");
        if(settings.screenSpaceGI.enabled&&ImGui::TreeNode("局部间接光参数")){
            ParameterReset::edit(settings.screenSpaceGI.radius,initial.screenSpaceGI.radius,ImGui::SliderFloat("反弹范围（米）",&settings.screenSpaceGI.radius,.25f,20.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.screenSpaceGI.strength,initial.screenSpaceGI.strength,ImGui::SliderFloat("反弹强度",&settings.screenSpaceGI.strength,0.f,3.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.screenSpaceGI.quality,initial.screenSpaceGI.quality,ImGui::Combo("反弹质量",&settings.screenSpaceGI.quality,"低\0中\0高\0"));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("所有质量均使用半分辨率计算；质量仅调整采样数量或追踪精度。");
            ImGui::TreePop();
        }
        ImGui::EndDisabled();
        ParameterReset::edit(settings.ambientOcclusion.enabled,initial.ambientOcclusion.enabled,ImGui::Checkbox("环境光遮蔽（AO）",&settings.ambientOcclusion.enabled));
        if(ImGui::IsItemHovered())ImGui::SetTooltip("压暗柱脚、墙角和物体间的接触处，仅影响环境照明。光追有效运行时自动停用，避免重复遮蔽。");
        if(settings.ambientOcclusion.enabled&&ImGui::TreeNode("环境光遮蔽参数")){
            ParameterReset::edit(settings.ambientOcclusion.radius,initial.ambientOcclusion.radius,ImGui::SliderFloat("遮蔽半径（米）",&settings.ambientOcclusion.radius,.05f,5.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.ambientOcclusion.strength,initial.ambientOcclusion.strength,ImGui::SliderFloat("遮蔽强度",&settings.ambientOcclusion.strength,0.f,3.f,"%.2f",ImGuiSliderFlags_AlwaysClamp));
            ParameterReset::edit(settings.ambientOcclusion.quality,initial.ambientOcclusion.quality,ImGui::Combo("遮蔽质量",&settings.ambientOcclusion.quality,"低\0中\0高\0"));
            if(ImGui::IsItemHovered())ImGui::SetTooltip("所有质量均使用半分辨率计算；质量仅调整采样数量或追踪精度。");
            ImGui::TreePop();
        }
        if(ImGui::Button("恢复默认")){
            RenderSettings defaults;settings.antiAliasing=defaults.antiAliasing;settings.anisotropicFiltering=defaults.anisotropicFiltering;settings.directionalShadows=defaults.directionalShadows;settings.terrainPomShadows=defaults.terrainPomShadows;settings.skybox=defaults.skybox;settings.skyEnvironment=defaults.skyEnvironment;settings.bloom=defaults.bloom;settings.lensFlare=defaults.lensFlare;settings.volumetricFog=defaults.volumetricFog;settings.screenSpaceReflections=defaults.screenSpaceReflections;settings.screenSpaceGI=defaults.screenSpaceGI;settings.ambientOcclusion=defaults.ambientOcclusion;
        }
        ImGui::PopItemWidth();ImGui::PopID();
    }
};
} // namespace engine
