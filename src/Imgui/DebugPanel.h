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
#include <charconv>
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
        const bool hardwareSupported=hardwareCapability_.value_or(false);
        const auto detectHardware=[this,scene] {
            hardwareCapability_=scene&&scene->rayTracingHardwareSupported();
            return *hardwareCapability_;
        };
        const auto before=captureSettings(imgui);
        EditorState::SceneData sceneBefore;
        debugSceneName_=sceneName;
        drawPanel(fps,debugText,imgui,scene,sceneName);
        settingsPanel_.draw(imgui,renderSettings_,physicsSettings_,hardwareSupported,scene?scene->rayTracingStatus():std::string{},detectHardware);
        mouseTools_.draw(panelPosition_);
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
    std::string combinedDebugText(const Scene* scene,const char* physics,double fps,int width,int height)const {
        std::string text=commonHeader(scene,fps,width,height)+"\n\n物理\n"+(physics?physics:"");
        text+="\n\n光线追踪\n";
        const auto rayText=renderSettings_.rayTracing&&scene?scene->rayTracingDebugText():std::string("光线追踪关闭");
        if(renderSettings_.rayTracing&&renderSettings_.rayParameters.radianceCascades)text+=rcRateSummary(rayText)+"\n";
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
        float fontSize=14*scale;
        auto header=commonHeader(scene,physics.fps(),width,height);
        const bool narrow=viewport->WorkSize.x<1000*scale;
        const auto resourceBounds=drawResources(narrow?fontSize+6*scale:0);
        const float headerSpace=narrow?availableWidth:std::max(1.f,resourceBounds.x-origin.x-8*scale);
        const float headerWidth=font->CalcTextSizeA(fontSize,FLT_MAX,0,header.c_str()).x;
        const float headerFont=std::min(fontSize,fontSize*headerSpace/std::max(1.f,headerWidth));
        const float headerHeight=narrow?resourceBounds.w-origin.y+3*scale:headerFont+5*scale;
        draw->PushClipRect({origin.x-3*scale,origin.y-2*scale},{origin.x+availableWidth,origin.y+availableHeight},true);
        // Background draw order lets ImGui windows cover the overlay normally.
        // The black backing follows only the header's measured text bounds.
        draw->AddRectFilled({origin.x-3*scale,origin.y-2*scale},
            {origin.x+std::min(headerSpace,headerWidth*headerFont/fontSize+3*scale),origin.y+headerFont+2*scale},IM_COL32(0,0,0,150));
        Debuger::DrawText(header,origin,headerFont);
        // Preserve the diagnostic fields instead of maintaining a display whitelist.
        // The first physics row is replaced by the common scene/resolution/FPS row.
        const std::string physicalText=physics.GetText();
        const auto rayText=renderSettings_.rayTracing&&scene?scene->rayTracingDebugText():std::string{};
        const double summaryMs[]={averageField(physicalText,"PhysX scene/step (wall, includes waits)"),averageField(physicalText,"Scene+Flow draw CPU"),averageField(rayText,"RayTracing CPU"),scene&&scene->rayTracingHardwareActive()?averageField(rayText,"Vulkan GPU total"):-1.0};
        auto physical=debugFields(physicalText,true);
        addField(physical,physics.GetText(),"Window ","Window ");
        std::vector<std::string> lighting;
        const auto& parameters=renderSettings_.rayParameters;
        std::string mode=parameters.radianceCascades?"RC":"Screen probes";
        if(parameters.radianceCascades)mode+=" | LOD "+std::string(parameters.spatialProbeLod?"ON":"OFF")+" | Levels "+std::to_string(parameters.cascadeCount);
        lighting=debugFields(renderSettings_.rayTracing?mode+" | "+(scene&&scene->rayTracingHardwareActive()?"Hardware":"Software / preparing"):"Ray tracing OFF",false);
        if(renderSettings_.rayTracing&&scene){
            auto fields=debugFields(rayText,false);lighting.insert(lighting.end(),fields.begin(),fields.end());
            const auto status=scene->rayTracingStatus();if(!status.empty()){auto statusFields=debugFields(status,false);lighting.insert(lighting.end(),statusFields.begin(),statusFields.end());}
        }
        if(scene){const auto fog=scene->volumetricFogStatus();if(!fog.empty())lighting.push_back(fog);}
        const float dockSpace=std::min(availableWidth,panelPosition_.x>origin.x+availableWidth*.5f?panelPosition_.x-origin.x-8*scale:availableWidth);
        const float graphWidth=std::min(390*scale,dockSpace);
        const float plotHeight=52*scale;
        const auto physicalLines=fixedPhysicsLines(physical);
        const auto lightingLines=fixedLightingLines(lighting);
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
        for(int i=0;i<4;++i){char label[96];
            if(summaryMs[i]>=0)std::snprintf(label,sizeof(label),"%s %.2f ms%s",summaryLabels[i],summaryMs[i],i<3?" | ":"");
            else std::snprintf(label,sizeof(label),"%s N/A%s",summaryLabels[i],i<3?" | ":"");
            draw->AddText(font,fontSize,{summaryX,textY},summaryColors[i],label);summaryX+=font->CalcTextSizeA(fontSize,FLT_MAX,0,label).x;
        }
        textY+=fontSize;
        Debuger::DrawText(std::string("Physics ")+(physics.gpuPhysics()?"GPU":"CPU")+" | CPU wall AVG / P95 / MAX ms (overlap)",{origin.x,textY},fontSize);textY+=fontSize;
        drawLines(physicalLines);
        draw->AddText(font,fontSize,{origin.x,textY},IM_COL32(255,255,255,255),"RayTracing | AVG / P95 / MAX ms | CPU includes waits | GPU async");textY+=fontSize;
        if(renderSettings_.rayTracing&&parameters.radianceCascades){
            const auto rates=rcRateSummary(rayText);
            draw->AddText(font,fontSize,{origin.x,textY},IM_COL32(255,180,60,255),rates.c_str());textY+=fontSize;
        }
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
                r.volumetricFog.enabled,r.volumetricFog.density,r.volumetricFog.anisotropy,r.volumetricFog.distance,r.volumetricFog.heightFalloff,r.volumetricFog.baseHeight,r.volumetricFog.albedo,r.skybox,r.rayTracing,r.rayParameters.resolution,r.rayParameters.samples,r.rayParameters.bounces,r.rayParameters.denoise,r.rayParameters.reuse,r.rayParameters.hardware,r.rayParameters.radianceCascades,r.rayParameters.screenProbeGI,r.rayParameters.worldSpaceGI,r.rayParameters.roughReflectionReuse,r.wireframe,r.depthTest,r.depthWrite,r.cullBackFaces,r.lineWidth,r.background,p.collisionGrid,p.useGpu,p.middleLaunch,p.softIterations,p.softResolution,p.softSelfCollision,p.projectile,p.launchSpeed,p.launchSize,p.launchMass,
                m.localSpace,m.dragStrength,m.dragDamping,m.dragForceLimit,int(s.tool),s.theme,t.FontSizeBase,t.WindowRounding,t.ChildRounding,t.PopupRounding,t.FrameRounding,t.ScrollbarRounding,t.GrabRounding,
                t.WindowBorderSize,t.ChildBorderSize,t.PopupBorderSize,t.FrameBorderSize,t.WindowPadding.x,t.WindowPadding.y,t.FramePadding.x,t.FramePadding.y,t.ItemSpacing.x,t.ItemSpacing.y,t.ItemInnerSpacing.x,t.ItemInnerSpacing.y,t.IndentSpacing,t.ScrollbarSize,t.GrabMinSize};
        };
        if(values(a)!=values(b)||a.render.rayParameters.showProbes!=b.render.rayParameters.showProbes)return false;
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
        ImGui::SetNextWindowSizeConstraints(ImVec2(120*scale,60*scale),ImVec2(FLT_MAX,FLT_MAX));
        if(ImGui::Begin("Debug",nullptr,flags)) {
            ImGui::Text("FPS: %.1f",fps);
            ImGui::SameLine();
            if (ImGui::Button("复制调试信息")) {
                const auto* viewport=ImGui::GetMainViewport();const auto pixels=ImGui::GetIO().DisplayFramebufferScale;
                std::string text=combinedDebugText(scene,debugText,fps,int(viewport->Size.x*pixels.x),int(viewport->Size.y*pixels.y));
                ImGui::SetClipboardText(text.c_str());
            }
            if(!history_.error().empty())ImGui::TextWrapped("%s",history_.error().c_str());
            ImGui::Checkbox("暂停",&paused_);
            ImGui::SameLine();
            ImGui::Checkbox("调试信息",&showDebugInfo_);
            ImGui::SameLine();ImGui::Checkbox("显示图标",&showIcons_);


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

    std::string commonHeader(const Scene* scene,double fps,int width,int height)const {
        char resolution[64],rate[64];std::snprintf(resolution,sizeof(resolution)," | %dx%d | Triangles ",width,height);
        std::snprintf(rate,sizeof(rate)," | FPS %.1f",fps);
        return "Scene "+(debugSceneName_.empty()?std::string("N/A"):debugSceneName_)+resolution+(scene?std::to_string(scene->triangleCount()):"N/A")+rate;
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
    static std::vector<std::string> debugFields(const std::string& text,bool skipHeader){
        std::vector<std::string> fields;std::size_t start=skipHeader?text.find('\n')+1:0;
        if(skipHeader&&text.find('\n')==std::string::npos)return fields;
        while(start<text.size()){
            auto end=text.find_first_of("|\n",start);if(end==std::string::npos)end=text.size();
            auto field=text.substr(start,end-start);while(!field.empty()&&field.front()==' ')field.erase(0,1);while(!field.empty()&&field.back()==' ')field.pop_back();
            // These headings are already shown once at the start of each block.
            if(!field.empty()&&!field.starts_with("CPU wall time:")&&!field.starts_with("GPU time (async):")&&!field.starts_with("Vulkan GPU phases:"))fields.push_back(std::move(field));
            start=end+1;
        }
        return fields;
    }
    ImVec4 drawResources(float offsetY)const {
        const auto* viewport=ImGui::GetMainViewport();const float scale=ImGui::GetStyle().FontScaleDpi;
        const auto snapshot=resources_.Read();std::array<std::string,4> labels;
        auto* font=ImGui::GetFont();float size=15*scale,gap=18*scale,totalWidth=0;
        for(std::size_t i=0;i<labels.size();++i){labels[i]=SystemResourceMonitor::Format(i,snapshot[i]);totalWidth+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x;}
        totalWidth+=3*gap;const float available=std::max(1.f,viewport->WorkSize.x-16*scale);
        if(totalWidth>available){const float factor=available/totalWidth;size*=factor;gap*=factor;totalWidth=available;}
        ImVec2 pos{viewport->WorkPos.x+(viewport->WorkSize.x-totalWidth)*.5f,viewport->WorkPos.y+6*scale+offsetY};
        const ImVec4 bounds{pos.x-6*scale,pos.y-3*scale,pos.x+totalWidth+6*scale,pos.y+size+3*scale};
        auto* draw=ImGui::GetBackgroundDrawList();draw->PushClipRect({bounds.x,bounds.y},{bounds.z,bounds.w},true);
        draw->AddRectFilled({bounds.x,bounds.y},{bounds.z,bounds.w},IM_COL32(15,18,23,210),4*scale);
        for(std::size_t i=0;i<labels.size();++i){
            const ImU32 color=snapshot[i].percent<0?IM_COL32(170,170,170,255):SystemResourceMonitor::High(i,snapshot[i])?IM_COL32(255,75,75,255):IM_COL32(90,225,120,255);
            draw->AddText(font,size,pos,color,labels[i].c_str());pos.x+=font->CalcTextSizeA(size,FLT_MAX,0,labels[i].c_str()).x+gap;
        }
        draw->PopClipRect();return bounds;
    }
    // Keep the default window's original row groups; no text-width wrapping.
    static void appendDebugField(std::string& line,const std::string& field){
        if(!line.empty())line+=" | ";line+=field;
    }
    static std::vector<std::string> fixedPhysicsLines(const std::vector<std::string>& fields){
        std::array<std::string,8> rows;std::vector<std::string> extra;
        for(const auto& field:fields){
            const std::string_view f=field;int row=-1;
            if(f.starts_with("Rigid ")||f.starts_with("Soft ")||f.starts_with("Water ")||f.starts_with("Frame ")||f.starts_with(">"))row=0;
            if(f.starts_with("Blast "))row=f.find("Chunks")!=f.npos?0:7;
            if(f.starts_with("Frame with step")||f.starts_with("without step")||f.starts_with("CPU before Present")||f.starts_with("Present "))row=1;
            if(f.starts_with("Scene update")||f.starts_with("Scene+Flow draw CPU")||f.starts_with("PhysX scene/step"))row=2;
            if(f.starts_with("Particle GPU draw")||f.starts_with("excludes CUDA")||f.starts_with("PhysX ")||f.starts_with("Render "))row=3;
            if(f.starts_with("PhysX scene/step"))row=2;
            if(f.starts_with("Pre-PhysX")||f.starts_with("Water GPU passes")||f.starts_with("Sand GPU")||f.starts_with("Shade "))row=4;
            if(f.starts_with("Steps/s")||f.starts_with("Sim/wall")||f.starts_with("Submit/step")||f.starts_with("Fetch/step"))row=5;
            if(f.starts_with("Particle fetch/step")||f.starts_with("Soft upload")||f.starts_with("Soft sync"))row=6;
            if(f.starts_with("F1 UI")||f.starts_with("Window "))row=7;
            if(row>=0)appendDebugField(rows[row],field);else extra.push_back(field);
        }
        std::vector<std::string> lines;
        for(auto& row:rows)if(!row.empty())lines.push_back(std::move(row));
        lines.insert(lines.end(),extra.begin(),extra.end());return lines;
    }
    static std::vector<std::string> fixedLightingLines(const std::vector<std::string>& fields){
        // These are the reference screenshot's rows, not width-based wrapping.
        const std::vector<std::vector<std::string_view>> groups={
            {"Screen probes","RC","LOD ","Levels ","Hardware","Software / preparing","Ray tracing OFF","RayTracing ON","Scale ","Samples ","Bounces ","Denoise ON","Denoise OFF","Reuse ","Trace ","Instances "},
            {"BVH triangles","Window ","RayTracing CPU","Prepare CPU","Inputs "},
            {"HardwareTrace ","Indirect ","Denoise ","CPU includes","GPU timings"},
            {"HardwareTrace includes","Vulkan GPU total","TLAS update"},
            {"Image acquire","Reflection ","GI gather/trace","GI resolve/fallback "},
            {"World cache update","Transmission ","SoftShadow ","Image release","GI classify"},
            {"GI queue arguments","GI queued fallback"},
            {"GI queue last completed"},
            {"GI resolve/fallback includes"},
            {"Vulkan total includes","Denoise:"},
            {"GI NEE","New paths ","RC world probes","Fallback paths ","Rough reflection GI reuse:","GI:"},
            {"Fog "}
        };
        std::vector<bool> used(fields.size(),false);std::vector<std::string> lines;
        for(std::size_t row=0;row<groups.size();++row){
            // Additional RC diagnostics remain complete, immediately above notes.
            if(row==8)for(std::size_t i=0;i<fields.size();++i)
                if(!used[i]&&fields[i].starts_with("RC ")){lines.push_back(fields[i]);used[i]=true;}
            std::string line;
            for(const auto prefix:groups[row])for(std::size_t i=0;i<fields.size();++i){
                if(used[i]||!fields[i].starts_with(prefix))continue;
                // Avoid treating the CPU synchronization note as a GPU scope.
                if(prefix=="HardwareTrace "&&fields[i].starts_with("HardwareTrace includes"))continue;
                if(prefix=="Hardware"&&fields[i]!="Hardware")continue;
                if(prefix=="GI resolve/fallback "&&fields[i].starts_with("GI resolve/fallback includes"))continue;
                if(prefix=="RC"&&fields[i]!="RC")continue;
                appendDebugField(line,fields[i]);used[i]=true;
            }
            if(!line.empty())lines.push_back(std::move(line));
        }
        for(std::size_t i=0;i<fields.size();++i)if(!used[i])lines.push_back(fields[i]);
        return lines;
    }
};
} // namespace engine
