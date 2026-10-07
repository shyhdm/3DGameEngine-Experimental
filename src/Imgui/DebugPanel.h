#pragma once
#include "Diagnostics/SystemResourceMonitor.h"
#include "Diagnostics/Debuger.h"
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
#include <string>
#include <tuple>

namespace engine {
class DebugPanel final {
public:
    void draw(double fps,const char* debugText,ImGuiSystem& imgui,Scene* scene=nullptr,const std::string& sceneName={},std::uint64_t activationRevision=0) {
        if(scene&&namedScene_!=scene->editorIdentity()) {
            for(const auto& object:scene->objects()) {
                const char* base=object->pointLight?"PointLight":object->spotLight?"SpotLight":nullptr;
                if(base&&object->name==std::string(base)+" #"+std::to_string(object->id()))object->name=base;
            }
            namedScene_=scene->editorIdentity();
        }
        if(historyActivationRevision_!=activationRevision){history_.clear();historyActivationRevision_=activationRevision;}
        history_.beginFrame(scene);
        history_.shortcuts(scene&&scene->manipulatingObject(),imgui.historyShortcut());
        ObjectPanels::deleteSelectedShortcut(scene);
        const bool hardwareSupported=scene?scene->rayTracingHardwareSupported():hardwareCapability_.value_or(false);
        if(scene) {
            // No active scene means not detected yet, rather than unsupported.
            if(!hardwareCapability_.has_value()||*hardwareCapability_!=hardwareSupported) {
                hardwareCapability_=hardwareSupported;
                renderSettings_.rayParameters.hardware=hardwareSupported;
            }
            if(!hardwareSupported)renderSettings_.rayParameters.hardware=false;
        }
        const auto before=captureSettings(imgui);
        EditorState::SceneData sceneBefore;
        debugSceneName_=sceneName;
        drawPanel(fps,debugText,imgui,scene,sceneName);
        settingsPanel_.draw(imgui,renderSettings_,physicsSettings_,hardwareSupported,scene?scene->rayTracingStatus():std::string{});
        mouseTools_.draw(panelPosition_);
        if(showDebugInfo_) drawResources();
        prefabs_.drawPreview(renderSettings_);
        prefabs_.drop(scene);
        // Compute-mode changes rebuild the world; include that lifecycle change in this edit.
        if(scene&&before.physics.useGpu!=physicsSettings_.useGpu){sceneBefore=EditorState::scene(*scene);scene->configurePhysics(physicsSettings_);}
        const auto after=captureSettings(imgui);
        const auto sceneAfter=scene&&before.physics.useGpu!=physicsSettings_.useGpu?EditorState::scene(*scene):EditorState::SceneData{};
        const bool worldChanged=scene&&before.physics.useGpu!=after.physics.useGpu;
        using Worlds=std::pair<EditorState::SceneData,EditorState::SceneData>;
        const auto worlds=worldChanged?std::make_shared<Worlds>(sceneBefore,sceneAfter):nullptr;
        if(!sameSettings(before,after))EditorHistory::record("panel-settings",before,after,[this,&imgui,scene,worlds,originalGpu=before.physics.useGpu](const Settings& s){
            const bool rebuild=physicsSettings_.useGpu!=s.physics.useGpu;
            paused_=s.paused;showDebugInfo_=s.debug;showIcons_=s.icons;renderSettings_=s.render;physicsSettings_=s.physics;
            mouseTools_.restore(s.mouse,s.tool);imgui.setEditorStyle(s.style);EditorConfig::selectedTheme=s.theme;
            if(rebuild&&scene) {
                scene->configurePhysics(physicsSettings_);
                // World configuration runs the script and allocates fresh IDs; replace those defaults with the checkpoint.
                if(worlds)EditorState::restoreScene(*scene,s.physics.useGpu==originalGpu?worlds->first:worlds->second);
            }
        },0);

        if(worldChanged)history_.resetSceneTracking();
        history_.endFrame();
    }
    [[nodiscard]] bool wireframe() const noexcept { return physicsSettings_.collisionGrid; }
    [[nodiscard]] const Scene::MouseOptions& mouseOptions() const noexcept { return mouseTools_.options(); }
    [[nodiscard]] Scene::MouseTool mouseTool() const noexcept { return mouseTools_.selected(); }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] bool showDebugInfo() const noexcept { return showDebugInfo_; }
    [[nodiscard]] bool showRayTracingDebug()const noexcept{return showDebugInfo_&&debugInformation_==1;}
    std::string rayTracingDebugText(const Scene* scene,double fps)const {
        char line[160];std::snprintf(line,sizeof(line),"Scene %s | FPS %.1f\n",debugSceneName_.c_str(),fps);
        return std::string(line)+(scene?scene->rayTracingDebugText():"没有活动场景");
    }
    void drawRayTracingDebug(const Scene* scene,double fps)const {
        const auto* viewport=ImGui::GetMainViewport();const float scale=ImGui::GetStyle().FontScaleDpi;
        const auto text=rayTracingDebugText(scene,fps);
        ImVec2 position{viewport->WorkPos.x+8*scale,viewport->WorkPos.y+6*scale};
        if(const auto* setting=ImGui::FindWindowByName("Setting###Settings");setting&&setting->Active&&setting->Collapsed&&
            setting->Pos.x<=position.x&&setting->Pos.x+setting->Size.x>position.x&&
            setting->Pos.y<=position.y&&setting->Pos.y+setting->Size.y>position.y)position.y=setting->Pos.y+setting->Size.y+6*scale;
        Debuger::DrawText(text,position,15*scale);
        const auto samples=scene?scene->rayTracingDebugSamples():std::vector<double>{};
        if(samples.empty())return;
        position.y+=17*scale*static_cast<float>(std::count(text.begin(),text.end(),'\n')+1);
        const float width=390*scale,height=52*scale;
        auto* draw=ImGui::GetBackgroundDrawList();draw->AddRectFilled(position,{position.x+width,position.y+height},IM_COL32(0,0,0,160));
        const float budgetY=position.y+height*(1-16.667f/50.f);
        draw->AddLine({position.x,budgetY},{position.x+width,budgetY},IM_COL32(100,160,100,180));
        for(std::size_t i=1;i<samples.size();++i)draw->AddLine(
            {position.x+width*float(i-1)/float(samples.size()-1),position.y+height*(1-float(std::min(samples[i-1],50.0))/50)},
            {position.x+width*float(i)/float(samples.size()-1),position.y+height*(1-float(std::min(samples[i],50.0))/50)},IM_COL32(255,180,60,255));
        draw->AddText(ImGui::GetFont(),14*scale,{position.x,position.y+height},IM_COL32(255,255,255,255),"Last 240 RT frames | 0-50 ms | green: 16.67 ms | orange: RT CPU");
    }
    [[nodiscard]] bool showIcons() const noexcept { return showIcons_; }
    [[nodiscard]] PhysicsSettings& physicsSettings() noexcept { return physicsSettings_; }
    [[nodiscard]] const RenderSettings& renderSettings() const noexcept { return renderSettings_; }
private:
    EditorHistory history_;
    std::uint64_t historyActivationRevision_=0;
    std::uint64_t namedScene_=0;
    struct Settings {
        bool paused,debug,icons;RenderSettings render;PhysicsSettings physics;
        Scene::MouseOptions mouse;Scene::MouseTool tool;ImGuiStyle style;int theme;
    };
    Settings captureSettings(const ImGuiSystem& imgui) const {return {paused_,showDebugInfo_,showIcons_,renderSettings_,physicsSettings_,mouseTools_.options(),mouseTools_.selected(),imgui.editorStyle(),EditorConfig::selectedTheme};}
    static bool sameSettings(const Settings& a,const Settings& b) {
        const auto values=[](const Settings& s) {
            const auto& r=s.render;const auto& p=s.physics;const auto& m=s.mouse;const auto& t=s.style;
            return std::tuple{s.paused,s.debug,s.icons,int(r.lightingModel),r.blinnPhong.exposureEV,r.blinnPhong.environmentStrength,r.cookTorranceGGX.exposureEV,r.cookTorranceGGX.environmentStrength,
                r.skybox,r.rayTracing,r.rayParameters.resolution,r.rayParameters.samples,r.rayParameters.bounces,r.rayParameters.denoise,r.rayParameters.reuse,r.rayParameters.hardware,r.wireframe,r.depthTest,r.depthWrite,r.cullBackFaces,r.lineWidth,r.background,p.collisionGrid,p.useGpu,p.middleLaunch,p.softIterations,p.softResolution,p.softSelfCollision,p.projectile,p.launchSpeed,p.launchSize,p.launchMass,
                m.localSpace,m.dragStrength,m.dragDamping,m.dragForceLimit,int(s.tool),s.theme,t.FontSizeBase,t.WindowRounding,t.ChildRounding,t.PopupRounding,t.FrameRounding,t.ScrollbarRounding,t.GrabRounding,
                t.WindowBorderSize,t.ChildBorderSize,t.PopupBorderSize,t.FrameBorderSize,t.WindowPadding.x,t.WindowPadding.y,t.FramePadding.x,t.FramePadding.y,t.ItemSpacing.x,t.ItemSpacing.y,t.ItemInnerSpacing.x,t.ItemInnerSpacing.y,t.IndentSpacing,t.ScrollbarSize,t.GrabMinSize};
        };
        if(values(a)!=values(b))return false;
        for(int i=0;i<ImGuiCol_COUNT;++i){const auto& x=a.style.Colors[i];const auto& y=b.style.Colors[i];if(x.x!=y.x||x.y!=y.y||x.z!=y.z||x.w!=y.w)return false;}
        return true;
    }
    SettingsPanel settingsPanel_;
    PrefabPanel prefabs_;
    MouseTools mouseTools_;
    ImVec2 panelPosition_{0,0};
    bool paused_=false;
    std::optional<bool> hardwareCapability_;
    bool showDebugInfo_=true;
    int debugInformation_=0;
    std::string debugSceneName_;
    bool showIcons_=true;
    bool dockInitialized_=false;
    PhysicsSettings physicsSettings_;
    SystemResourceMonitor resources_;
    RenderSettings renderSettings_;

    void drawPanel(double fps,const char* debugText,ImGuiSystem& imgui,Scene* scene,const std::string& sceneName) {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const float width=std::min(300.0f*scale,viewport->WorkSize.x*0.45f);
        const bool initialize=!dockInitialized_;
        if(initialize) {
            const ImGuiID dockId=ImHashStr("EngineEditorDock");
            ImGui::DockBuilderRemoveNode(dockId);
            ImGui::DockBuilderAddNode(dockId);
            ImGui::DockBuilderSetNodePos(dockId,ImVec2(viewport->WorkPos.x+viewport->WorkSize.x-width,viewport->WorkPos.y));
            ImGui::DockBuilderSetNodeSize(dockId,ImVec2(width,viewport->WorkSize.y));
            ImGuiID mainDock=0;
            const float sceneHeight=std::min(100.f*scale/viewport->WorkSize.y,.35f);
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
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Debug",nullptr,flags)) {
            ImGui::Text("FPS: %.1f",fps);
            ImGui::SameLine();
            if (ImGui::Button("复制调试信息")) {
                std::string text=debugInformation_==1?rayTracingDebugText(scene,fps):debugText?debugText:"";
                text+="\nSystem resources (whole system / adapter, not this process):\n";
                const auto snapshot=resources_.Read();
                for(size_t i=0;i<snapshot.size();++i) {
                    text+=SystemResourceMonitor::Format(i,snapshot[i]); text+='\n';
                }
                ImGui::SetClipboardText(text.c_str());
            }
            if(!history_.error().empty())ImGui::TextWrapped("%s",history_.error().c_str());
            ImGui::Checkbox("暂停",&paused_);
            ImGui::SameLine();
            ImGui::Checkbox("调试信息",&showDebugInfo_);
            ImGui::SameLine();ImGui::Checkbox("显示图标",&showIcons_);
            if(showDebugInfo_) {
                ImGui::SetNextItemWidth(130*scale);
                ImGui::Combo("调试类型",&debugInformation_,"物理\0光线追踪\0");
            }

        }
        // Anchor beside the docking panel itself, including its top tab bar.
        const auto* panelDock=ImGui::GetWindowDockNode();
        panelPosition_=panelDock?panelDock->Pos:ImGui::GetWindowPos();
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        bool openProperties=false;
        if(ImGui::Begin("Hierarchy",nullptr,flags)) openProperties=ObjectPanels::drawHierarchy(scene,sceneName);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(openProperties) ImGui::SetNextWindowFocus();
        if(ImGui::Begin("Properties",nullptr,flags)) ObjectPanels::drawProperties(scene);
        ImGui::End();
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Prefabs",nullptr,flags)) prefabs_.draw(scene);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void drawResources() const {
        const auto* viewport=ImGui::GetMainViewport();
        const float scale=ImGui::GetStyle().FontScaleDpi;
        const auto snapshot=resources_.Read();
        std::array<std::string,4> labels;
        auto* font=ImGui::GetFont();
        float size=15*scale,gap=18*scale,totalWidth=0;
        for (size_t i=0;i<labels.size();++i) {
            labels[i]=SystemResourceMonitor::Format(i,snapshot[i]);
            totalWidth+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x;
        }
        totalWidth+=3*gap;
        const float available=std::max(1.0f,viewport->WorkSize.x-16*scale);
        if (totalWidth>available) {
            const float factor=available/totalWidth;
            size*=factor; gap*=factor; totalWidth=available;
        }
        ImVec2 pos(viewport->WorkPos.x+(viewport->WorkSize.x-totalWidth)*.5f,viewport->WorkPos.y+6*scale);
        auto* draw=ImGui::GetForegroundDrawList();
        draw->AddRectFilled(ImVec2(pos.x-6*scale,pos.y-3*scale),
            ImVec2(pos.x+totalWidth+6*scale,pos.y+size+3*scale),IM_COL32(15,18,23,210),4*scale);
        for (size_t i=0;i<labels.size();++i) {
            const ImU32 color=snapshot[i].percent<0 ? IM_COL32(170,170,170,255) :
                SystemResourceMonitor::High(i,snapshot[i]) ? IM_COL32(255,75,75,255) : IM_COL32(90,225,120,255);
            draw->AddText(font,size,pos,color,labels[i].c_str());
            pos.x+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x+gap;
        }
    }
};
} // namespace engine
