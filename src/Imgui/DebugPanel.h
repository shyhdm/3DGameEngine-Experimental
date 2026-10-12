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
        text+=renderSettings_.rayTracing&&scene?scene->rayTracingDebugText():"光线追踪关闭";
        if(scene){const auto fog=scene->volumetricFogStatus();if(!fog.empty())text+="\n"+fog;}
        text+="\n\n系统资源（整个系统／显卡）\n";
        const auto snapshot=resources_.Read();for(std::size_t i=0;i<snapshot.size();++i)text+=SystemResourceMonitor::Format(i,snapshot[i])+"\n";
        return text;
    }
    void drawCombinedDebug(const Scene* scene,const Debuger& physics,int width,int height)const {
        const auto* viewport=ImGui::GetMainViewport();const float scale=ImGui::GetStyle().FontScaleDpi;
        const ImVec2 origin{viewport->WorkPos.x+8*scale,viewport->WorkPos.y+6*scale};
        const float availableWidth=std::max(1.f,viewport->WorkSize.x-16*scale);
        const float availableHeight=std::max(1.f,viewport->WorkSize.y*.5f-6*scale);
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
        lighting.push_back(renderSettings_.rayTracing?mode+" | "+(scene&&scene->rayTracingHardwareActive()?"Hardware":"Software / preparing"):"Ray tracing OFF");
        if(renderSettings_.rayTracing&&scene){
            auto fields=debugFields(rayText,false);lighting.insert(lighting.end(),fields.begin(),fields.end());
            const auto status=scene->rayTracingStatus();if(!status.empty())lighting.insert(lighting.begin()+1,status);
        }
        if(scene){const auto fog=scene->volumetricFogStatus();if(!fog.empty())lighting.push_back(fog);}
        const float dockSpace=std::min(availableWidth,panelPosition_.x>origin.x+availableWidth*.5f?panelPosition_.x-origin.x-8*scale:availableWidth);
        const float graphWidth=std::min(390*scale,dockSpace);
        const float plotHeight=std::min(52*scale,availableHeight*.18f);
        const float legendHeight=16*scale,graphHeight=plotHeight+legendHeight;
        const float bodyBudget=std::max(0.f,availableHeight-headerHeight-graphHeight);
        std::vector<std::string> physicalLines,lightingLines;
        float columnWidth=std::min(dockSpace,780*scale);int columns=1;bool fitted=false;
        // Use adjacent compact columns only when the full text would exceed
        // half the viewport. No measured fields are discarded or shortened.
        for(int candidate=1;candidate<=2&&!fitted;++candidate){
            if(candidate==2&&dockSpace<600*scale)break;
            columns=candidate;columnWidth=std::min(780*scale,(dockSpace-(columns-1)*12*scale)/columns);
            for(fontSize=14*scale;fontSize>=11*scale;fontSize-=scale){
                physicalLines=compactLines(physical,columnWidth,fontSize);
                lightingLines=compactLines(lighting,columnWidth,fontSize);
                const auto rows=(physicalLines.size()+columns-1)/columns+(lightingLines.size()+columns-1)/columns+3;
                if(fontSize*float(rows)<=bodyBudget){fitted=true;break;}
            }
            if(!fitted)fontSize=11*scale;
        }
        if(!fitted){physicalLines=compactLines(physical,columnWidth,fontSize);lightingLines=compactLines(lighting,columnWidth,fontSize);}
        const float bodyWidth=columnWidth*columns+(columns-1)*12*scale;
        float textY=origin.y+headerHeight;
        const float bodyLimit=textY+bodyBudget;
        const float bodyBottom=bodyLimit-(fitted?0:fontSize);
        draw->PushClipRect({origin.x,textY},{origin.x+bodyWidth,bodyBottom},true);
        const auto drawLines=[&](const std::vector<std::string>& lines){
            const auto rows=(lines.size()+columns-1)/columns;
            for(std::size_t i=0;i<lines.size();++i){const auto column=i/rows,row=i%rows;
                Debuger::DrawText(lines[i],{origin.x+float(column)*(columnWidth+12*scale),textY+float(row)*fontSize},fontSize);}
            textY+=float(rows)*fontSize;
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
        const float physicalTop=textY,physicalBottom=fitted?bodyBottom:physicalTop+(bodyBottom-physicalTop)*.4f;
        if(!fitted)draw->PushClipRect({origin.x,physicalTop},{origin.x+bodyWidth,physicalBottom},true);
        Debuger::DrawText(std::string("Physics ")+(physics.gpuPhysics()?"GPU":"CPU")+" | CPU wall AVG / P95 / MAX ms (overlap)",{origin.x,textY},fontSize);textY+=fontSize;
        drawLines(physicalLines);
        if(!fitted){draw->PopClipRect();textY=physicalBottom;draw->PushClipRect({origin.x,textY},{origin.x+bodyWidth,bodyBottom},true);}
        Debuger::DrawText("RayTracing | AVG / P95 / MAX ms | CPU includes waits | GPU async",{origin.x,textY},fontSize);textY+=fontSize;
        drawLines(lightingLines);
        if(!fitted)draw->PopClipRect();
        draw->PopClipRect();
        if(!fitted){Debuger::DrawText("Window too small: copy full debug information",{origin.x,bodyBottom},fontSize);textY=bodyLimit;}
        // Keep the original compact graph dimensions, immediately below text.
        const float plotY=std::min(textY,bodyBottom);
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
    static std::vector<std::string> compactLines(const std::vector<std::string>& fields,float width,float size){
        std::vector<std::string> lines;auto* font=ImGui::GetFont();std::string line;
        for(const auto& field:fields){
            auto combined=line.empty()?field:line+" | "+field;
            if(font->CalcTextSizeA(size,FLT_MAX,0,combined.c_str()).x<=width){line=std::move(combined);continue;}
            if(!line.empty()){lines.push_back(std::move(line));line.clear();}
            // Wrap long queue/RC diagnostics at word boundaries, retaining all values.
            std::size_t start=0;
            while(start<field.size()){
                auto end=field.find(' ',start);if(end==std::string::npos)end=field.size();const auto word=field.substr(start,end-start);
                auto next=line.empty()?word:line+" "+word;
                if(!line.empty()&&font->CalcTextSizeA(size,FLT_MAX,0,next.c_str()).x>width){lines.push_back(std::move(line));line=word;}
                else line=std::move(next);
                start=end+1;
            }
        }
        if(!line.empty())lines.push_back(std::move(line));return lines;
    }
};
} // namespace engine
