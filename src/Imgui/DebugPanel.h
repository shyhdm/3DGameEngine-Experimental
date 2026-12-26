#pragma once
#include "Imgui/ParameterReset.h"
#include "Core/EditorPresentation.h"
#include "Diagnostics/SystemResourceMonitor.h"
#include "Diagnostics/Debuger.h"
#include "Diagnostics/DebugOverlaySummary.h"
#include "Editor/EditorHistory.h"
#include "Imgui/SettingsPanel.h"
#include "Imgui/ObjectPanels.h"
#include "Imgui/PrefabPanel.h"
#include "Imgui/MouseTools.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <charconv>
#include <string>

namespace engine {
class DebugPanel final {
public:
    void syncSceneRenderDefaults(const Scene& scene) {
        if(renderSceneIdentity_==scene.editorIdentity()&&renderLayers_.overrides==scene.renderOverrides())return;
        if(renderSceneIdentity_!=scene.editorIdentity()){
            if(overrideSolver_)physicsSettings_.solver=previousSceneSolver_;
            overrideSolver_=scene.hasSolverOverride();
            if(overrideSolver_){
                previousSceneSolver_=physicsSettings_.solver;
                physicsSettings_.solver=scene.physicsSettings().solver;
            }
        }
        renderSceneIdentity_=scene.editorIdentity();
        renderLayers_.activate(scene.renderOverrides());
    }
    void draw(double fps,const char* debugText,ImGuiSystem& imgui,WorldSettings& world,Scene* scene=nullptr,const std::string& sceneName={},std::uint64_t activationRevision=0,const EnvironmentLighting* environment=nullptr,const std::shared_ptr<Shader>& lighting={}) {
        if(scene)syncSceneRenderDefaults(*scene);
        if(scene&&namedScene_!=scene->editorIdentity()) {
            for(const auto& object:scene->objects()) {
                const char* base=object->pointLight?"PointLight":object->spotLight?"SpotLight":nullptr;
                if(base&&object->name==std::string(base)+" #"+std::to_string(object->id()))object->name=base;
            }
            namedScene_=scene->editorIdentity();
        }
        if(historyActivationRevision_!=activationRevision){history_.clearScene();historyActivationRevision_=activationRevision;}
        history_.beginFrame(scene);
        history_.shortcuts(scene&&scene->manipulatingObject(),imgui.historyShortcut());
        ObjectPanels::deleteSelectedShortcut(scene);
        const bool hardwareSupported=hardwareCapability_.value_or(false);
        const auto detectHardware=[this,scene] {
            hardwareCapability_=scene&&scene->rayTracingHardwareSupported();
            return *hardwareCapability_;
        };
        const bool previousGpu=physicsSettings_.useGpu;
        const auto previousSolver=physicsSettings_.solver;
        const bool previousPomShadows=renderLayers_.effective.terrainPomShadows;
        drawPanel(fps,debugText,imgui,scene,sceneName);
        settingsPanel_.draw(imgui,renderLayers_.effective,physicsSettings_,world,hardwareSupported,scene?scene->rayTracingStatus():std::string{},detectHardware);
        if(previousPomShadows!=renderLayers_.effective.terrainPomShadows)EditorHistory::record("render:terrain-pom-shadows",previousPomShadows,renderLayers_.effective.terrainPomShadows,[this](bool restored){renderLayers_.effective.terrainPomShadows=restored;});
        renderLayers_.commitEdits();
        if(scene&&scene->renderOverrides()!=renderLayers_.overrides)scene->setRenderOverrides(renderLayers_.overrides);
        mouseTools_.draw(panelPosition_);
        prefabs_.drawPreview(renderLayers_.effective,PreviewIllumination::from(scene,environment,lighting));
        prefabs_.drop(scene);
        // Inherited settings are session preferences; explicit overrides belong to the scene. A compute-mode
        // switch rebuilds the world, so invalidate history tied to its old objects.
        if(scene&&(previousGpu!=physicsSettings_.useGpu||previousSolver!=physicsSettings_.solver)){
            const auto* previousWorld=scene->editorPhysicsWorld();
            scene->configurePhysics(physicsSettings_);
            if(previousWorld!=scene->editorPhysicsWorld()){history_.clearScene();history_.resetSceneTracking();}
        }
        history_.endFrame();
    }
    EditorHistory& history(){return history_;}
    [[nodiscard]] bool wireframe() const noexcept { return physicsSettings_.collisionGrid; }
    [[nodiscard]] const Scene::MouseOptions& mouseOptions() const noexcept { return mouseTools_.options(); }
    [[nodiscard]] Scene::MouseTool mouseTool() const noexcept { return mouseTools_.selected(); }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    void setPaused(bool paused)noexcept{paused_=paused;}
    void setDebugSceneName(const std::string& name){debugSceneName_=name;}
    [[nodiscard]] bool showDebugInfo() const noexcept { return showDebugInfo_; }
    std::string combinedDebugText(const Scene* scene,const char* physics,double fps,int width,int height)const {
        std::string text=commonHeader(scene,fps,width,height,true)+"\n\n物理\n"+(physics?physics:"");
        if(scene)text+="\n\n普通渲染\n"+scene->rasterDebugText();
        text+="\n\n光线追踪\n";
        const auto rayText=renderLayers_.effective.rayTracing&&scene?scene->rayTracingDebugText():std::string("光线追踪关闭");
        if(renderLayers_.effective.rayTracing&&renderLayers_.effective.rayParameters.radianceCascades)text+=rcRateSummary(rayText)+"\n";
        text+=rayText;
        if(scene){const auto fog=scene->volumetricFogStatus();if(!fog.empty())text+="\n"+fog;}
        text+="\n\n系统资源（整个系统／显卡）\n";
        const auto snapshot=resources_.Read();for(std::size_t i=0;i<snapshot.size();++i)text+=SystemResourceMonitor::Format(i,snapshot[i])+"\n";
        return text;
    }
    void drawCombinedDebug(const Scene* scene,const Debuger& physics,int width,int height)const {
        const auto* viewport=ImGui::GetMainViewport();const float scale=ImGui::GetStyle().FontScaleDpi;
        const ImVec2 origin{viewport->WorkPos.x+8*scale,viewport->WorkPos.y+6*scale};
        const float availableWidth=std::max(1.f,viewport->WorkSize.x-16*scale);
        const float availableHeight=std::max(1.f,viewport->WorkSize.y-6*scale);
        auto* draw=ImGui::GetBackgroundDrawList();auto* font=ImGui::GetFont();
        const float fontSize=14*scale;
        const auto header=commonHeader(scene,physics.fps(),width,height);
        const auto snapshot=resources_.Read();std::array<std::string,4> resourceLabels;
        const float resourceGap=8*scale,padding=3*scale;
        float resourceWidth=3*resourceGap;
        for(std::size_t i=0;i<resourceLabels.size();++i){
            resourceLabels[i]=SystemResourceMonitor::Format(i,snapshot[i]);
            resourceWidth+=font->CalcTextSizeA(fontSize,FLT_MAX,0,resourceLabels[i].c_str()).x;
        }
        const float headerWidth=font->CalcTextSizeA(fontSize,FLT_MAX,0,header.c_str()).x;
        // Scene and hardware rows share a font and left edge; neither reserves toolbar space.
        const float fixedWidth=2*padding;
        const float factor=std::min(1.f,std::max(1.f,availableWidth-fixedWidth)/std::max(1.f,std::max(headerWidth,resourceWidth)));
        const float headerFont=fontSize*factor;
        const float rowHeight=headerFont+6*scale;
        const float headerHeight=2*rowHeight;
        draw->PushClipRect({origin.x-padding,origin.y-2*scale},{origin.x+availableWidth,origin.y+availableHeight},true);
        const float headerRight=origin.x+headerWidth*factor+padding;
        draw->AddRectFilled({origin.x-padding,origin.y-2*scale},
            {headerRight,origin.y+headerFont+2*scale},IM_COL32(0,0,0,150));
        Debuger::DrawText(header,origin,headerFont);
        drawResources({origin.x,origin.y+rowHeight},headerFont,resourceGap*factor,resourceWidth*factor,snapshot,resourceLabels);
        const std::string physicalText=physics.GetText();
        const auto rayText=renderLayers_.effective.rayTracing&&scene?scene->rayTracingDebugText():std::string{};
        const double summaryMs[]={averageField(physicalText,"PhysX scene/step (wall, includes waits)"),averageField(physicalText,"Scene+Flow draw CPU"),averageField(rayText,"RayTracing CPU"),scene&&scene->rayTracingHardwareActive()?averageField(rayText,"Vulkan GPU total"):-1.0};
        const auto& parameters=renderLayers_.effective.rayParameters;
        char mode[200];
        if(renderLayers_.effective.rayTracing)std::snprintf(mode,sizeof(mode),"RT %s | GI %s | Scale %.2fx | Samples %d | Bounces %d | Denoise %s | Reuse %s",scene&&scene->rayTracingHardwareActive()?"Hardware":"Software / preparing",parameters.radianceCascades?"RC":"Per-pixel",parameters.resolution,parameters.samples,parameters.bounces,parameters.denoise?"ON":"OFF",parameters.reuse?"ON":"OFF");
        else std::snprintf(mode,sizeof(mode),"Ray tracing OFF");
        const auto physicalLines=DebugOverlaySummary::physics(physicalText,physics.gpuPhysics());
        std::string configuration=mode;
        if(renderLayers_.effective.rayTracing&&parameters.radianceCascades)configuration+=" | Levels "+std::to_string(parameters.cascadeCount)+" | LOD "+(parameters.spatialProbeLod?"ON":"OFF");
        auto lightingLines=DebugOverlaySummary::lighting(rayText,std::move(configuration),scene?scene->rayTracingStatus():std::string{});
        if(scene){const auto fog=scene->volumetricFogStatus();if(fog.starts_with("体积光未启用："))lightingLines.push_back(fog.substr(0,180));}
        const float dockSpace=std::min(availableWidth,panelPosition_.x>origin.x+availableWidth*.5f?panelPosition_.x-origin.x-8*scale:availableWidth);
        const float graphWidth=std::min(390*scale,dockSpace);
        const float plotHeight=52*scale;
        // Fixed font and vertical order, independent of diagnostic row count.
        float textY=origin.y+headerHeight;
        const auto drawLines=[&](const std::vector<std::string>& lines){
            for(const auto& line:lines){
                Debuger::DrawText(line,{origin.x,textY},fontSize);textY+=fontSize;
            }
        };
        float summaryX=origin.x;
        const char* summaryLabels[]={"PhysX CPU/step","Draw CPU/frame","RTX CPU","RTX GPU"};
        const ImU32 summaryColors[]={IM_COL32(255,180,60,255),IM_COL32(90,200,255,255),IM_COL32(195,140,255,255),IM_COL32(195,140,255,255)};
        const int summaryCount=renderLayers_.effective.rayTracing?4:2;
        for(int i=0;i<summaryCount;++i){char label[96];
            if(summaryMs[i]>=0)std::snprintf(label,sizeof(label),"%s %.2f ms%s",summaryLabels[i],summaryMs[i],i+1<summaryCount?" | ":"");
            else std::snprintf(label,sizeof(label),"%s N/A%s",summaryLabels[i],i+1<summaryCount?" | ":"");
            draw->AddText(font,fontSize,{summaryX,textY},summaryColors[i],label);summaryX+=font->CalcTextSizeA(fontSize,FLT_MAX,0,label).x;
        }
        textY+=fontSize;
        drawLines(physicalLines);
        drawLines(lightingLines);
        // Keep the original compact graph dimensions, immediately below text.
        const float plotY=textY;
        draw->AddRectFilled({origin.x,plotY},{origin.x+graphWidth,plotY+plotHeight},IM_COL32(0,0,0,150));
        draw->AddLine({origin.x,plotY+plotHeight*(1-16.667f/50)},{origin.x+graphWidth,plotY+plotHeight*(1-16.667f/50)},IM_COL32(100,180,100,220));
        float legendX=origin.x;const float legendSize=fontSize;
        const std::pair<const char*,ImU32> legend[]={
            {"240 frames | 0-50ms | ",IM_COL32(235,235,235,255)},
            {"Frame ",IM_COL32(90,200,255,255)},{"PhysX ",IM_COL32(255,180,60,255)},
            {"RT CPU ",IM_COL32(195,140,255,255)},{"16.67ms",IM_COL32(100,180,100,255)}};
        for(const auto& item:legend){draw->AddText(font,legendSize,{legendX,plotY+plotHeight},item.second,item.first);legendX+=font->CalcTextSizeA(legendSize,FLT_MAX,0,item.first).x;}
        const auto samples=physics.graphSamples();
        const ImU32 colors[]={IM_COL32(90,200,255,255),IM_COL32(255,180,60,255),IM_COL32(195,140,255,255)};
        for(std::size_t i=1;i<samples.size();++i){const double a[]={samples[i-1].frame,samples[i-1].physics,samples[i-1].rayCpu},b[]={samples[i].frame,samples[i].physics,samples[i].rayCpu};
            for(int channel=0;channel<3;++channel){if(a[channel]<0||b[channel]<0)continue;
                draw->AddLine({origin.x+graphWidth*float(i-1)/float(samples.size()-1),plotY+plotHeight*(1-float(std::min(a[channel],50.0))/50)},
                    {origin.x+graphWidth*float(i)/float(samples.size()-1),plotY+plotHeight*(1-float(std::min(b[channel],50.0))/50)},colors[channel]);}
        }
        draw->PopClipRect();
    }
    [[nodiscard]] bool showIcons() const noexcept { return showIcons_; }
    [[nodiscard]] PhysicsSettings& physicsSettings() noexcept { return physicsSettings_; }
    [[nodiscard]] const RenderSettings& renderSettings() const noexcept { return renderLayers_.effective; }
private:
    EditorHistory history_;
    std::uint64_t historyActivationRevision_=0;
    std::uint64_t namedScene_=0;
    SettingsPanel settingsPanel_;
    PrefabPanel prefabs_;
    MouseTools mouseTools_;
    ImVec2 panelPosition_{0,0};
    bool paused_=false;
    std::optional<bool> hardwareCapability_;
    bool showDebugInfo_=true;
    std::string debugSceneName_;
    bool showIcons_=true;
    bool dockInitialized_=false;
    PhysicsSettings physicsSettings_;
    bool overrideSolver_=false;
    PhysicsSolver previousSceneSolver_=defaultPhysicsSolver;
    SystemResourceMonitor resources_;
    std::uint64_t renderSceneIdentity_=0;
    RenderSettingsLayers renderLayers_;

    void drawPanel(double fps,const char* debugText,ImGuiSystem& imgui,Scene* scene,const std::string& sceneName) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const float width=std::min(312.0f*scale,viewport->WorkSize.x*0.45f);
        const bool initialize=!dockInitialized_;
        if(initialize) {
            const ImGuiID dockId=ImHashStr("EngineEditorDock");
            ImGui::DockBuilderRemoveNode(dockId);
            ImGui::DockBuilderAddNode(dockId);
            ImGui::DockBuilderSetNodePos(dockId,ImVec2(viewport->WorkPos.x+viewport->WorkSize.x-width,viewport->WorkPos.y));
            ImGui::DockBuilderSetNodeSize(dockId,ImVec2(width,viewport->WorkSize.y));
            ImGuiID mainDock=0;
            const float sceneHeight=std::min(260.f*scale/viewport->WorkSize.y,.35f);
            const ImGuiID sceneDock=ImGui::DockBuilderSplitNode(dockId,ImGuiDir_Down,sceneHeight,nullptr,&mainDock);
            ImGui::DockBuilderDockWindow("Debug",mainDock);
            ImGui::DockBuilderDockWindow("Hierarchy",mainDock);
            ImGui::DockBuilderDockWindow("Properties",mainDock);
            ImGui::DockBuilderDockWindow("Prefabs",mainDock);
            ImGui::DockBuilderDockWindow("Scene",sceneDock);
            ImGui::DockBuilderFinish(dockId);
            dockInitialized_=true;
        }
        // Initialize once: later undocking, splitting and docking belong to the user.
        constexpr ImGuiWindowFlags flags=ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav;
        ImGui::PushStyleVar(ImGuiStyleVar_TabBarBorderSize,0.0f);
        if(initialize) ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/x/1",120)*scale,EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/y/1",60)*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin(EditorPresentation::label("presentation/DebugPanel/text/Debug","Debug").c_str(),nullptr,flags)) {
            ImGui::Text("FPS: %.1f",fps);
            ImGui::SameLine();
            if (ImGui::Button(EditorPresentation::label("presentation/DebugPanel/text/复制调试信息","复制调试信息").c_str())) {
                const auto* viewport=ImGui::GetMainViewport();const auto pixels=ImGui::GetIO().DisplayFramebufferScale;
                std::string text=combinedDebugText(scene,debugText,fps,int(viewport->Size.x*pixels.x),int(viewport->Size.y*pixels.y));
                ImGui::SetClipboardText(text.c_str());
            }
            if(!history_.error().empty())ImGui::TextWrapped("%s",history_.error().c_str());
            ParameterReset::edit(paused_,false,ImGui::Checkbox(EditorPresentation::label("presentation/DebugPanel/text/暂停","暂停").c_str(),&paused_));
            ImGui::SameLine();
            ParameterReset::edit(showDebugInfo_,true,ImGui::Checkbox(EditorPresentation::label("presentation/DebugPanel/text/调试信息","调试信息").c_str(),&showDebugInfo_));
            ImGui::SameLine();ParameterReset::edit(showIcons_,true,ImGui::Checkbox(EditorPresentation::label("presentation/DebugPanel/text/显示图标","显示图标").c_str(),&showIcons_));


        }
        // Anchor beside the docking panel itself, including its top tab bar.
        const auto* panelDock=ImGui::GetWindowDockNode();
        panelPosition_=panelDock?panelDock->Pos:ImGui::GetWindowPos();
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/x/2",120)*scale,EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/y/2",60)*scale),ImVec2(FLT_MAX,FLT_MAX));
        bool openProperties=false;
        if(ImGui::Begin(EditorPresentation::label("presentation/DebugPanel/text/Hierarchy","Hierarchy").c_str(),nullptr,flags)) openProperties=ObjectPanels::drawHierarchy(scene,sceneName);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/x/3",120)*scale,EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/y/3",60)*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(openProperties) ImGui::SetNextWindowFocus();
        if(ImGui::Begin(EditorPresentation::label("presentation/DebugPanel/text/Properties","Properties").c_str(),nullptr,flags)) ObjectPanels::drawProperties(scene,&renderLayers_.effective.terrainPomShadows);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/x/4",120)*scale,EditorPresentation::number("presentation/DebugPanel/ImVec2/layout/y/4",60)*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin(EditorPresentation::label("presentation/DebugPanel/text/Prefabs","Prefabs").c_str(),nullptr,flags)) prefabs_.draw(scene);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    std::string commonHeader(const Scene* scene,double fps,int width,int height,bool includeShadowCount=false)const {
        char resolution[64],rate[64];std::snprintf(resolution,sizeof(resolution)," | %dx%d | Triangles ",width,height);
        std::snprintf(rate,sizeof(rate)," | FPS %.1f",fps);
        return "Scene "+(debugSceneName_.empty()?std::string("N/A"):debugSceneName_)+resolution+(scene?std::to_string(scene->triangleCount())+(includeShadowCount?" | Shadow Triangles "+std::to_string(scene->shadowTriangleCount()):""):"N/A")+rate;
    }
    static void addField(std::vector<std::string>& result,const std::string& text,std::string_view prefix,std::string_view label){
        std::size_t start=0;
        while(start<text.size()){
            auto end=text.find_first_of("|\n",start);if(end==std::string::npos)end=text.size();
            auto field=std::string_view(text).substr(start,end-start);while(!field.empty()&&field.front()==' ')field.remove_prefix(1);
            if(field.starts_with(prefix)){result.emplace_back(std::string(label)+std::string(field.substr(prefix.size())));return;}
            start=end+1;
        }
    }
    static std::string rcRateSummary(const std::string& text){
        const double fallback=averageField(text,"RC GI fallback: ");double shared=-1;
        std::vector<std::string> fields;addField(fields,text,"RC resolve evaluations:","");
        if(!fields.empty()){
            const auto& field=fields.front();const char* begin=field.data();const char* end=begin+field.size();
            while(begin<end&&*begin==' ')++begin;
            std::uint64_t evaluations=0,visible=0;const auto first=std::from_chars(begin,end,evaluations);
            const auto slash=field.find('/');
            if(first.ec==std::errc{}&&slash!=std::string::npos){
                begin=field.data()+slash+1;while(begin<end&&*begin==' ')++begin;
                const auto second=std::from_chars(begin,end,visible);
                if(second.ec==std::errc{}&&visible>0&&evaluations<=visible)shared=100.0*double(visible-evaluations)/double(visible);
            }
        }
        char fallbackText[32],sharedText[32],line[160];
        if(fallback>=0)std::snprintf(fallbackText,sizeof(fallbackText),"%.2f%%",fallback);else std::snprintf(fallbackText,sizeof(fallbackText),"N/A");
        if(shared>=0)std::snprintf(sharedText,sizeof(sharedText),"%.2f%%",shared);else std::snprintf(sharedText,sizeof(sharedText),"N/A");
        std::snprintf(line,sizeof(line),"GI fallback rate %s | RC sharing rate %s",fallbackText,sharedText);return line;
    }
    static double averageField(const std::string& text,std::string_view prefix){
        std::vector<std::string> fields;addField(fields,text,prefix,"");if(fields.empty())return -1;
        const auto& field=fields.front();const char* begin=field.data();const char* end=begin+field.size();
        while(begin<end&&*begin==' ')++begin;double value=0;
        const auto result=std::from_chars(begin,end,value);return result.ec==std::errc{}?value:-1;
    }
    void drawResources(ImVec2 pos,float size,float gap,float width,const SystemResourceMonitor::Snapshot& snapshot,const std::array<std::string,4>& labels)const {
        const float scale=ImGui::GetStyle().FontScaleDpi;
        auto* font=ImGui::GetFont();auto* draw=ImGui::GetBackgroundDrawList();
        draw->AddRectFilled({pos.x-3*scale,pos.y-2*scale},{pos.x+width+3*scale,pos.y+size+2*scale},IM_COL32(15,18,23,210),3*scale);
        for(std::size_t i=0;i<labels.size();++i){
            const ImU32 color=snapshot[i].percent<0?IM_COL32(170,170,170,255):SystemResourceMonitor::High(i,snapshot[i])?IM_COL32(255,75,75,255):IM_COL32(90,225,120,255);
            draw->AddText(font,size,pos,color,labels[i].c_str());pos.x+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x+gap;
        }
    }
};
} // namespace engine
