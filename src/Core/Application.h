#pragma once

#include "Core/Window.h"
#include "Scene/SceneManager.h"
#include "Tools/Camera.h"
#include "Tools/Input.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/DebugPanel.h"
#include "Imgui/ScenePanel.h"
#include "Imgui/ProfilerPanel.h"
#include "Imgui/DrawCallsPanel.h"
#include "Diagnostics/Profiler.h"
#include "Diagnostics/Debuger.h"
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include <chrono>
#include "Core/LiveFiles.h"
#include "Editor/SceneScriptMirror.h"
#include "Editor/SceneDocumentTitle.h"
#include "Core/EngineHostBridge.h"
#include "Core/EditorCode.h"
#include "Core/RuntimeProbe.h"
#include "Imgui/AITakeoverOverlay.h"
#include "Imgui/ModeToolbar.h"
#ifdef _WIN32
#include "Core/ErrorText.h"
#include "Core/CenteredDialog.h"
#endif

#include <cstdio>
#include <stdexcept>
#include <functional>

namespace engine {

struct ClearColor {
    float red = 0.08f;
    float green = 0.11f;
    float blue = 0.17f;
    float alpha = 1.0f;
};

class Application final {
public:
    explicit Application(const WindowConfig& config = {}) : window_(config),input_(window_),imgui_(window_) {
        scenes_.leaveGuard=[this]{return confirmSceneLeave();};scenePanel_.setLeaveGuard([this]{return confirmSceneLeave();});
        window_.closeGuard=[this]{closeRequested_=true;return false;};
        window_.escapeHandler=[this]{return consumePlayerEscape();};
    }

    ~Application() { releaseDocumentWindow();LiveFiles::forget(this);window_.makeCurrent(); ObjectPanels::releaseSoftScaleEdits();scenes_.clear(); }

    void setHost(const EngineHostBridge* host){host_=host;installDocumentWindow();EditorCode::owner=host?host->user:nullptr;EditorCode::configure=host?host->configureEditorField:nullptr;EditorCode::draw=host?host->drawEditorPanel:nullptr;}
    void requestModuleReload(){reloadRequested_=true;}
    void enableSceneFiles(const std::filesystem::path& config,std::function<std::unique_ptr<Scene>(const std::filesystem::path&)> factory,const std::filesystem::path& deployedScripts={}){
        sceneConfig_=config;sceneFactory_=std::move(factory);
        scenePanel_.configure(config,[this](const std::string& next,const std::string& from,const std::string& to){syncSceneFiles(next,from,to);},
            [this](std::string key,std::function<void()> undo,std::function<void()> redo){debugPanel_.history().pushPersistent(std::move(key),std::move(undo),std::move(redo));});
#ifdef _WIN32
        scenePanel_.setDeleteConfirmation([this](const std::string& name){releaseActiveCamera();return confirmSceneDelete(documentWindow_,name);});
#endif
        for(const auto& entry:LuaGameConfig::load(config).scenes){const auto data=SceneDataFiles::folder(entry.script);SceneDataFiles::check(data,SceneDataFiles::root(entry.script));std::filesystem::create_directories(data);}
        if(!deployedScripts.empty()){sceneMirror_=std::make_unique<SceneScriptMirror>(LuaPaths::scripts(config),deployedScripts);syncSceneMirror();}
    }
    void syncSceneMirror(){
        if(!sceneMirror_)return;
        try{sceneMirror_->sync();scenePanel_.setSyncError({});}
        catch(const std::exception& e){scenePanel_.setSyncError(std::string("运行目录场景副本同步失败：")+e.what());}
    }
    void syncSceneFiles(const std::string& preferred={},const std::string& from={},const std::string& to={}){
        const auto game=LuaGameConfig::load(sceneConfig_);auto target=preferred.empty()?scenes_.currentName():preferred;
        if(!from.empty()&&target==from)target=to;
        if(std::none_of(game.scenes.begin(),game.scenes.end(),[&](const auto& e){return e.name==target;}))target=game.startup;
        scenes_.syncCatalog(game.scenes,sceneFactory_,target,from,to);LiveFiles::accept(this,sceneConfig_);syncSceneMirror();
        if(host_)host_->rememberScene(host_->user,scenes_.currentName().c_str());
    }
    void enableAutomation(const std::filesystem::path& directory){probe_=std::make_unique<RuntimeProbe>(directory);}
    using FrameCallback = std::function<void(float, int, int)>;
    int run(const FrameCallback& render = {}) {
        window_.makeCurrent();
        const auto* version = glGetString(GL_VERSION);
        if (!version) {
            throw std::runtime_error("OpenGL context is not available.");
        }
        std::printf("3DGameEngine | OpenGL %s\n", reinterpret_cast<const char*>(version));

        double previousTime=glfwGetTime();
        while (!window_.shouldClose()) {
            if(reloadRequested_){if(!confirmSceneLeave()){reloadRequested_=false;continue;}if(host_)host_->beginReload(host_->user);return 1;}
            if(probe_)try{probe_->poll(scenes_,debugPanel_.renderSettings(),frameError_.empty()?LiveFiles::error():frameError_);}catch(const std::exception& e){probe_->fail(scenes_,e.what());}
            const auto frameBegin=std::chrono::steady_clock::now();
            // The host also dispatches native input. Clear transient state before either event pump.
            input_.beginFrame();
            if(host_){if(!scenes_.currentName().empty())host_->rememberScene(host_->user,scenes_.currentName().c_str());const char* error=nullptr;const int action=host_->poll(host_->user,&error);hostError_=error?error:"";if(action&&!(action==1&&deferredHostReload_&&documentDirty_)){if(!confirmSceneLeave())deferredHostReload_=action==1;else{if(action==1)host_->beginReload(host_->user);return action;}}}
            const auto oldRevision=LiveFiles::revision();LiveFiles::poll();if(LiveFiles::revision()!=oldRevision)frameError_.clear();
            textures_.pump();
            window_.pollEvents();
            if (window_.shouldClose()) {
                break;
            }

            const auto [width, height] = window_.framebufferSize();
            if (window_.minimized() || width <= 0 || height <= 0) {
                releaseActiveCamera();
                ObjectPanels::releaseSoftScaleEdits();
                window_.waitEvents();
                previousTime=glfwGetTime();
                debuger_.Reset();
                previousRecordMs_=0;
                continue;
            }

            drawCalls_.beginFrame();
            // Framebuffer pixels (rather than window coordinates) handle DPI and resizing.
            PhysicsWorld::ResetFrameTiming();
            SoftGpuBuffer::resetFrameTiming();
            glViewport(0, 0, width, height);
            glClearColor(color_.red, color_.green, color_.blue, color_.alpha);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const double now=glfwGetTime();
            const float deltaTime=static_cast<float>(now-previousTime);
            previousTime=now;

            const auto editorBegin=std::chrono::steady_clock::now();
            auto sceneBegin=editorBegin,sceneEnd=editorBegin;
            const auto* inputScene=scenes_.current();
            imgui_.beginFrame(inputScene&&inputScene->playerMouseCaptured()&&input_.focused());
            const bool queuedSave=std::exchange(saveRequested_,false);
            if(imgui_.saveShortcut()){
                input_.consumeKeyUntilRelease(GLFW_KEY_S);
                if(mode_==EditorMode::Edit)saveRequested_=true;
            }
            input_.reserveEditorShortcuts(ImGui::GetIO().KeyCtrl||ImGui::GetIO().KeySuper);
            ObjectPanels::beginSoftScaleFrame();
            bool editorUiVisible=false;
            try {
                std::string error=hostError_;if(error.empty())error=LiveFiles::error();if(error.empty())error=frameError_;
                if(error.empty()&&scenes_.current())error=scenes_.current()->scriptError();
                if(error.empty()) {
                if(!(probe_&&probe_->active())&&ImGui::IsKeyPressed(ImGuiKey_F1,false)) showEditorUi_=!showEditorUi_;
                editorUiVisible=showEditorUi_&&!(probe_&&probe_->active());
                debugPanel_.setDebugSceneName(scenes_.currentName());
                if(editorUiVisible) {
                    debugPanel_.draw(debuger_.fps(),debuger_.GetText(),imgui_,scenes_.worldSettings,scenes_.current(),scenes_.currentName(),scenes_.activationRevision(),scenes_.renderResources()->environment.get(),scenes_.renderResources()->lighting);
                    scenePanel_.draw(scenes_,documentDirty_);
                }
                if(!(probe_&&probe_->active())&&debugPanel_.showDebugInfo())
                    debugPanel_.drawCombinedDebug(scenes_.current(),debuger_,width,height);
                if(editorUiVisible&&profilerOpen_) profilerPanel_.draw(profilerOpen_,profiler_,debuger_.fps());
                if(editorUiVisible&&drawCallsOpen_)drawCallsPanel_.draw(drawCallsOpen_,drawCalls_);
                ObjectPanels::endSoftScaleFrame(input_.focused()?scenes_.current():nullptr);
                sceneBegin=std::chrono::steady_clock::now();
                if (!showEditorUi_ && scenes_.current()) scenes_.current()->cancelPrefabPreview();
                if (!scenes_.current()) releaseActiveCamera();
                scenes_.frame(probe_?probe_->frameDelta(deltaTime):deltaTime,probe_?probe_->renderTime(static_cast<float>(now)):static_cast<float>(now),width,height,
                    [this](Scene& scene,float dt) {
                        if(!preparedPreview_){
                            preparedPreview_=true;
                            try{warmPreviewPrograms();}
                            catch(const std::exception& e){std::fprintf(stderr,"Preview prewarm: %s\n",e.what());}
                        }
                        debugPanel_.syncSceneRenderDefaults(scene);
                        if(probe_)try{
                            const bool wasTesting=probe_->testingPhysics();
                            probe_->beforeScene(scene,scenes_,debugPanel_.physicsSettings());
                            if(!wasTesting&&probe_->testingPhysics()){
                                debugPanel_.history().clearScene();
                                // beginFrame rebinds history after takeover; its previous scene may already be gone.
                            }
                        }catch(const std::exception& e){probe_->fail(scenes_,e.what());}
                        const bool testing=probe_&&probe_->active();
                        scene.setMouseTool(debugPanel_.mouseTool(),showEditorUi_&&!testing);
                        scene.setMouseOptions(debugPanel_.mouseOptions());
                        if(!scene.documentLeaveGuard)scene.documentLeaveGuard=[this]{return confirmSceneLeave();};
                        scene.setEditing(mode_==EditorMode::Edit&&!testing);
                        scene.setDebugOptions(testing?false:debugPanel_.wireframe(),testing?probe_->paused():debugPanel_.paused());
                        scene.setShowIcons(showEditorUi_&&!testing&&debugPanel_.showIcons());
                        scene.setRenderSettings(testing?probe_->settings():debugPanel_.renderSettings());
                        scene.setRayTracingDiagnostics(testing?probe_->rayDiagnostics():debugPanel_.showDebugInfo()&&debugPanel_.renderSettings().rayTracing);
                        if(!testing||!probe_->testingPhysics())scene.configurePhysics(debugPanel_.physicsSettings());
                        if(!testing){if(scene.playerView())scene.handlePlayerInput(input_,dt,imgui_.capturesMouse(),ImGui::GetIO().WantTextInput);else updateSceneCamera(scene,dt);scene.handleInput(input_,imgui_.capturesMouse());}
                        else{activeCamera_=scene.camera();input_.releaseCursor();}
                    });
                sceneEnd=std::chrono::steady_clock::now();
                if(probe_)try{probe_->afterScene(scenes_,width,height);}catch(const std::exception& e){probe_->fail(scenes_,e.what());}
                if (render) {DrawCalls::Scope callbackScope(DrawCalls::Stage::Other,"Callback","FrameCallback");render(static_cast<float>(now), width, height);}
                if(auto* scene=scenes_.current();showEditorUi_ && !(probe_&&probe_->active()) && scene && scene->camera()) {
                    const auto* viewport=ImGui::GetMainViewport();
                    const ImVec2 center{viewport->Pos.x+viewport->Size.x*.5f,viewport->Pos.y+viewport->Size.y*.5f};
                    const float dpi=ImGui::GetStyle().FontScaleDpi;
                    auto* draw=ImGui::GetBackgroundDrawList();
                    draw->AddCircleFilled(center,2.f*dpi,IM_COL32(255,255,255,110),16);
                }
                } else {
                    releaseActiveCamera();
                    if(auto* scene=scenes_.current()){scene->cancelPrefabPreview();try{scene->render(static_cast<float>(now),width,height);}catch(...) {}}
                    const auto* view=ImGui::GetMainViewport();
                    ImGui::SetNextWindowPos(view->Pos);ImGui::SetNextWindowSize(view->Size);ImGui::SetNextWindowBgAlpha(.65f);
                    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(.35f,.35f,.35f,.65f));
                    ImGui::Begin("##ReloadErrorVeil",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
#ifdef _WIN32
                    error=ErrorText::decode(error);
#endif
                    const float wrapWidth=std::max(1.f,view->Size.x-80.f);
                    const auto textSize=ImGui::CalcTextSize(error.c_str(),nullptr,false,wrapWidth);
                    ImGui::SetCursorScreenPos({view->Pos.x+std::max(40.f,(view->Size.x-textSize.x)*.5f),view->Pos.y+80.f});
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+wrapWidth);
                    ImGui::TextUnformatted(error.c_str());
                    ImGui::PopTextWrapPos();ImGui::End();ImGui::PopStyleColor();
                }
                refreshDocument();
                if(queuedSave&&mode_==EditorMode::Edit)saveSceneDocument(true);
                const auto modeToolbar=editorUiVisible?drawModeToolbar(mode_):ModeToolbarAction{};
                if(modeToolbar.mode>=0&&!(probe_&&probe_->active())){
                    const auto next=static_cast<EditorMode>(modeToolbar.mode);
                    if(confirmSceneLeave()&&!scenes_.currentName().empty()){
                        mode_=next;debugPanel_.setPaused(next==EditorMode::Edit);documentDirty_=false;documentIdentity_=0;
                        scenes_.requestSwitch(scenes_.currentName(),true);
                    }
                }
                if(probe_&&probe_->active()&&drawAITakeoverOverlay())probe_->fail(scenes_,"Cancelled by user");
                imgui_.render();
                scenePanel_.processPendingDialogs(scenes_);
                if(closeRequested_){closeRequested_=false;refreshDocument(true);const bool dirty=documentDirty_;if(confirmSceneLeave()){
#ifdef _WIN32
                    if(dirty||centeredConfirmExit(documentWindow_))window_.close();
#else
                    window_.close();
#endif
                }}
                if(probe_)try{probe_->afterOverlay(width,height);}catch(const std::exception& e){probe_->fail(scenes_,e.what());}
            } catch (const std::exception& error) { ObjectPanels::releaseSoftScaleEdits();drawCalls_.cancelFrame();imgui_.cancelFrame();releaseActiveCamera();frameError_=error.what();if(probe_)probe_->fail(scenes_,frameError_);continue; }
            drawCalls_.endFrame();
            const auto presentBegin=std::chrono::steady_clock::now();
            window_.swapBuffers();
            if(host_)host_->frameReady(host_->user);
            const auto frameEnd=std::chrono::steady_clock::now();
            const auto physics=PhysicsWorld::CurrentFrameTiming();

            const auto milliseconds=[](auto duration) { return std::chrono::duration<double,std::milli>(duration).count(); };
            // Include the preceding sampling overhead in the next frame's total,
            // matching start-to-start FPS while retaining each frame's own steps.
            const double frameMs=milliseconds(frameEnd-frameBegin)+previousRecordMs_;
            const auto recordBegin=std::chrono::steady_clock::now();
            double rayCpuMs=-1;
            if(auto* scene=scenes_.current();scene&&!(probe_&&probe_->active())&&debugPanel_.showDebugInfo()&&debugPanel_.renderSettings().rayTracing){
                const auto samples=scene->rayTracingDebugSamples();if(!samples.empty())rayCpuMs=samples.back();
            }
            const auto softTiming=SoftGpuBuffer::frameTiming();
            const auto soft=scenes_.current()?scenes_.current()->softStatistics():Scene::SoftStatistics{};
            Debuger::Sample sample;
            sample.ms={frameMs,milliseconds(presentBegin-frameBegin),scenes_.updateMilliseconds(),scenes_.drawMilliseconds(),
                milliseconds(frameEnd-presentBegin),physics.milliseconds,physics.submit,physics.fetch,physics.particleFetch,
                softTiming.uploadMs,softTiming.syncMs,0,0};
            if(auto* active=scenes_.current())sample.particles=active->particleStats();
            sample.steps=physics.steps;sample.rayCpuMs=rayCpuMs;
            sample.softBodies=soft.bodies;sample.softTetrahedra=soft.tetrahedra;
            debuger_.Record(scenes_.currentName(),physics.rigid,width,height,sample,scenes_.currentIndex(),scenes_.renderGpuMilliseconds(),
                physics.worlds>0 && physics.gpuWorlds==physics.worlds);
            if(editorUiVisible&&profilerOpen_) {
                const double update=scenes_.updateMilliseconds()/1000.0;
                const double draw=scenes_.drawMilliseconds()/1000.0;
                const auto seconds=[](auto duration) { return std::chrono::duration<double>(duration).count(); };
                profiler_.record({seconds(editorBegin-frameBegin),seconds(sceneBegin-editorBegin),update,draw,
                    std::max(0.0,seconds(sceneEnd-sceneBegin)-update-draw),seconds(presentBegin-sceneEnd),
                    seconds(frameEnd-presentBegin)},scenes_.freshRenderGpuMilliseconds()/1000.0,frameMs/1000.0);
            }
            if(probe_)try{probe_->afterFrame(scenes_,drawCalls_,frameMs,milliseconds(presentBegin-frameBegin),scenes_.updateMilliseconds(),scenes_.drawMilliseconds(),milliseconds(frameEnd-presentBegin),scenes_.freshRenderGpuMilliseconds());}catch(const std::exception& e){probe_->fail(scenes_,e.what());}
            previousRecordMs_=milliseconds(std::chrono::steady_clock::now()-recordBegin);

        }
        releaseActiveCamera();
        return 0;
    }

    [[nodiscard]] SceneManager& scenes() noexcept { return scenes_; }
    void setClearColor(ClearColor color) { color_ = color; }
    [[nodiscard]] Window& window() { return window_; }
    [[nodiscard]] Input& input() noexcept { return input_; }

private:
    EditorMode mode_=EditorMode::Test;
    bool documentDirty_=false,saveRequested_=false,documentPrompt_=false,deferredHostReload_=false,closeRequested_=false;
    std::uint64_t documentIdentity_=0,documentRevision_=0;
    std::string savedDocumentFingerprint_,pendingDocumentFingerprint_;
    std::uint64_t pendingDocumentIdentity_=0;
    std::chrono::steady_clock::time_point documentCheck_{};
#ifdef _WIN32
    SceneDocumentTitle documentTitle_;
    HWND documentWindow_=nullptr;WNDPROC documentWindowProc_=nullptr;
    static constexpr const wchar_t* documentWindowProperty_=L"3DGameEngine.SceneDocument";
    static LRESULT CALLBACK documentWindowProc(HWND hwnd,UINT message,WPARAM w,LPARAM l){
        auto* self=static_cast<Application*>(GetPropW(hwnd,documentWindowProperty_));
        if(!self)return DefWindowProcW(hwnd,message,w,l);
        if(message==WM_CLOSE){self->closeRequested_=true;return 0;}
        if(message==WM_KEYDOWN&&w==VK_ESCAPE&&!(l&(1LL<<30))){
            if(!self->consumePlayerEscape())self->closeRequested_=true;return 0;
        }
        return CallWindowProcW(self->documentWindowProc_,hwnd,message,w,l);
    }
#endif
    bool consumePlayerEscape(){
        auto* scene=scenes_.current();if(!scene||!scene->playerView()||!scene->releasePlayerCursor())return false;
        input_.releaseCursor();input_.consumeKeyUntilRelease(GLFW_KEY_ESCAPE);return true;
    }
    void installDocumentWindow(){
#ifdef _WIN32
        if(!host_||!host_->window)return;
        documentWindow_=static_cast<HWND>(host_->window);
        if(!SetPropW(documentWindow_,documentWindowProperty_,this))throw std::runtime_error("Cannot install scene save guard.");
        SetLastError(0);documentWindowProc_=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(documentWindow_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(documentWindowProc)));
        if(!documentWindowProc_&&GetLastError()){RemovePropW(documentWindow_,documentWindowProperty_);documentWindow_=nullptr;throw std::runtime_error("Cannot install scene save guard.");}
#endif
    }
    void releaseDocumentWindow()noexcept{
#ifdef _WIN32
        if(!documentWindow_)return;
        if(reinterpret_cast<WNDPROC>(GetWindowLongPtrW(documentWindow_,GWLP_WNDPROC))==documentWindowProc)SetWindowLongPtrW(documentWindow_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(documentWindowProc_));
        RemovePropW(documentWindow_,documentWindowProperty_);updateDocumentTitle(false);documentWindow_=nullptr;
#endif
    }
    void refreshDocument(bool force=false){
        pollSceneDocumentSave();
        auto* scene=scenes_.current();if(mode_!=EditorMode::Edit||!scene){documentDirty_=false;documentIdentity_=0;updateDocumentTitle(documentDirty_);return;}
        const auto now=std::chrono::steady_clock::now();
        if(documentIdentity_!=scene->editorIdentity()||documentRevision_!=scene->documentRevision()){
            documentIdentity_=scene->editorIdentity();documentRevision_=scene->documentRevision();savedDocumentFingerprint_=scene->documentFingerprint();documentDirty_=false;documentCheck_=now;
        }else if(force||now-documentCheck_>=std::chrono::milliseconds(100)){
            documentDirty_=scene->documentFingerprint()!=savedDocumentFingerprint_;documentCheck_=now;
        }
        updateDocumentTitle(documentDirty_);
    }
    void updateDocumentTitle(bool dirty){
#ifdef _WIN32
        const auto hwnd=host_?static_cast<HWND>(host_->window):GetAncestor(glfwGetWin32Window(window_.nativeHandle()),GA_ROOT);
        if(!hwnd||!IsWindow(hwnd))return;
        std::wstring current(std::size_t(GetWindowTextLengthW(hwnd))+1,L'\0');
        current.resize(std::size_t(GetWindowTextW(hwnd,current.data(),int(current.size()))));
        const auto title=documentTitle_.update(current,dirty);
        if(current!=title)SetWindowTextW(hwnd,title.c_str());
#endif
    }
    void reportSceneSaveError(const std::exception& e){
#ifdef _WIN32
            const auto decoded=ErrorText::decode(e.what());const int n=MultiByteToWideChar(CP_UTF8,0,decoded.data(),int(decoded.size()),nullptr,0);std::wstring text(n,L'\0');MultiByteToWideChar(CP_UTF8,0,decoded.data(),int(decoded.size()),text.data(),n);
            centeredMessageBox(documentWindow_,text.c_str(),L"场景保存失败",MB_OK|MB_ICONERROR|MB_APPLMODAL);
#else
            frameError_=e.what();
#endif
    }
    void pollSceneDocumentSave(){
        auto* scene=scenes_.current();if(!pendingDocumentIdentity_)return;
        if(!scene||scene->editorIdentity()!=pendingDocumentIdentity_){pendingDocumentIdentity_=0;return;}
        try{if(!scene->finishDocumentSave())return;savedDocumentFingerprint_=pendingDocumentFingerprint_;pendingDocumentIdentity_=0;syncSceneMirror();documentDirty_=scene->documentFingerprint()!=savedDocumentFingerprint_;updateDocumentTitle(documentDirty_);}
        catch(const std::exception& e){pendingDocumentIdentity_=0;documentDirty_=true;reportSceneSaveError(e);}
    }
    bool saveSceneDocument(bool background=false){
        auto* scene=scenes_.current();if(mode_!=EditorMode::Edit||!scene)return false;
        try{
            if(background&&scene->documentSavePending())return true;
            if(!background&&scene->documentSavePending()){scene->finishDocumentSave(true);savedDocumentFingerprint_=pendingDocumentFingerprint_;pendingDocumentIdentity_=0;syncSceneMirror();}
            const auto fingerprint=scene->documentFingerprint();
            if(background&&scene->beginDocumentSave()){pendingDocumentIdentity_=scene->editorIdentity();pendingDocumentFingerprint_=fingerprint;return true;}
            scene->saveDocument();syncSceneMirror();savedDocumentFingerprint_=scene->documentFingerprint();documentDirty_=false;documentIdentity_=scene->editorIdentity();updateDocumentTitle(documentDirty_);return true;
        }
        catch(const std::exception& e){reportSceneSaveError(e);
            return false;
        }
    }
    bool confirmSceneLeave(){
        if(documentPrompt_)return false;
        refreshDocument(true);if(!documentDirty_)return true;
        documentPrompt_=true;releaseActiveCamera();bool proceed=false;
#ifdef _WIN32
        const int answer=centeredMessageBox(documentWindow_,L"当前场景有未保存的更改。\n是否保存当前场景？",L"保存当前场景",MB_YESNOCANCEL|MB_ICONQUESTION|MB_DEFBUTTON3|MB_APPLMODAL);
        if(answer==IDYES)proceed=saveSceneDocument();else if(answer==IDNO)proceed=true;
#endif
        documentPrompt_=false;if(proceed){documentDirty_=false;savedDocumentFingerprint_=scenes_.current()?scenes_.current()->documentFingerprint():std::string{};updateDocumentTitle(documentDirty_);}
        return proceed;
    }
    bool reloadRequested_=false;
    std::filesystem::path sceneConfig_;
    std::unique_ptr<SceneScriptMirror> sceneMirror_;
    std::function<std::unique_ptr<Scene>(const std::filesystem::path&)> sceneFactory_;
    const EngineHostBridge* host_=nullptr;std::string hostError_,frameError_;
    Window window_;
    // Reverse destruction order: renderers, transfers and compilers, then GL.
    bool preparedPreview_=false;
    // First draw can trigger driver specialization even after glProgramBinary.
    // Use the same HDR targets, texture layout and pass state as the real panel,
    // once during initial scene setup, without loading the referenced models.
    void warmPreviewPrograms(){
        auto resources=scenes_.renderResources();
        auto shader=resources->lighting;
        if(!shader||!shader->supportsSurfaces()||Prefab::all().empty())return;
        const auto start=std::chrono::steady_clock::now();
        std::map<unsigned,const MaterialSettings*> candidates;
        auto collect=[&](const MaterialSettings& m){
            const auto mask=Material::surfaceMask(m,true,m.diamond);
            if(mask)candidates.try_emplace(mask,&m);
        };
        for(const auto& p:Prefab::all()){
            collect(p.material);
            for(const auto& slot:p.materialSlots)collect(slot.material);
            if(p.materialSlots.empty()&&p.imported)for(const auto& part:p.imported->parts)collect(part.material);
        }
        for(const auto& m:MaterialLibrary::all())collect(m.settings);
        // Never wait for a cold compile. Already linked variants can be tried
        // safely before the first interactive frame. No scene objects are added.
        PrefabPreviewRenderer panel(Prefab::assetsDirectory(),shader);
        Prefab sample;sample.modelName="Cube";sample.name="Warmup";
        panel.setModel(sample);
        const auto lights=PreviewIllumination::from(scenes_.current(),resources->environment.get(),shader);
        for(auto mask:SurfaceProgram::common){
            for(size_t i=0;i<std::size(SurfaceProgram::common);++i)shader->pollSurfaces();
            const auto it=candidates.find(mask);
            if(it==candidates.end()||!shader->passes().contains(SurfaceProgram::pass(mask)))continue;
            auto& m=sample.material;
            m=*it->second;m.declaredEffects=m.effects();
            m.texture.clear();m.normalTexture.clear();m.metallicTexture.clear();m.roughnessTexture.clear();
            m.aoTexture.clear();m.emissiveTexture.clear();m.images={};m.extraTextures={};
            panel.render(sample,64,64,.6f,.3f,1.f,LightingModel::CookTorranceGGX,.76f,.6f,
                true,false,false,false,false,false,{},{},BloomSettings{},lights);
            ++programs_.drawVariants;
            window_.pollEvents();
            if(window_.shouldClose())break;
        }
        programs_.drawWarmupMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    ProgramResources programs_;
    TextureResources textures_;
    std::unique_ptr<RuntimeProbe> probe_;
    Input input_;
    ImGuiSystem imgui_;
    Debuger debuger_;
    DebugPanel debugPanel_;
    ScenePanel scenePanel_;
    Profiler profiler_;
    ProfilerPanel profilerPanel_;
    bool profilerOpen_=true;
    DrawCalls drawCalls_;
    DrawCallsPanel drawCallsPanel_;
    bool drawCallsOpen_=true;
    bool showEditorUi_=true;
    double previousRecordMs_=0;
    SceneCamera* activeCamera_=nullptr;
    ClearColor color_;
    // Scene GPU resources are destroyed before the window/context.
    SceneManager scenes_;
    void updateSceneCamera(Scene& scene,float deltaTime) {
        SceneCamera* camera=scene.camera();
        if (camera!=activeCamera_) { releaseActiveCamera(); activeCamera_=camera; }
        if (camera) camera->update(input_,deltaTime,imgui_.capturesMouse()||scene.manipulatingObject(),imgui_.capturesKeyboard(),!debugPanel_.physicsSettings().middleLaunch,[&scene,camera] {
            float distance=camera->farPlane;
            return scene.raycastSurface(camera->position,camera->forward(),distance)?distance:0.f;
        });
        else releaseActiveCamera();
    }
    void releaseActiveCamera() noexcept {
        // 相机组件可能已被脚本删除；先从当前场景确认其仍然存活。
        if(auto* scene=scenes_.current();scene&&activeCamera_) {
            if(scene->camera()==activeCamera_) activeCamera_->reset();
            else for(std::size_t i=0;i<scene->objectCount();++i) {
                auto* object=scene->objectAt(i);
                if(object&&object->camera.get()==activeCamera_) {object->camera->reset();break;}
            }
        }
        input_.releaseCursor();
        activeCamera_=nullptr;
    }
};

} // namespace engine
