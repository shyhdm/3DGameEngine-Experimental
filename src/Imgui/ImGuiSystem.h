#pragma once
#include "Core/Window.h"
#include "Imgui/PlayerMouseInput.h"
#include "Imgui/PanelLayout.h"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <vector>
#ifdef _WIN32
#include <imm.h>
#include <cwchar>
#endif

namespace engine {
class ImGuiSystem final {
    PlayerMouseInput playerMouseInput_;
    PanelLayout panelLayout_;
public:
    explicit ImGuiSystem(Window& window):window_(window) {
        IMGUI_CHECKVERSION();
        context_=ImGui::CreateContext();
        try {
            auto& io=ImGui::GetIO();
            io.IniFilename=nullptr; io.LogFilename=nullptr;
            io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
            ImGui::StyleColorsDark();
            auto& style = ImGui::GetStyle();
            style.WindowRounding = 0; style.FrameRounding = 4;
            style.WindowBorderSize = 1;
            style.WindowPadding = ImVec2(12, 10);
            style.ItemSpacing = ImVec2(8, 7);
            style.Colors[ImGuiCol_WindowBg] = ImVec4(0.065f, 0.070f, 0.078f, 0.68f);
            style.Colors[ImGuiCol_Border] = ImVec4(0.20f, 0.22f, 0.24f, 0.55f);
            style.Colors[ImGuiCol_Text] = ImVec4(0.92f, 0.93f, 0.94f, 1.0f);
            style.Colors[ImGuiCol_TitleBg] = ImVec4(0.045f, 0.050f, 0.058f, 0.92f);
            style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.080f, 0.088f, 0.100f, 0.96f);
            style.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.045f, 0.050f, 0.058f, 0.90f);
            style.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.25f, 0.34f, 0.43f, 0.45f);
            style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.32f, 0.44f, 0.56f, 0.70f);
            style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.38f, 0.52f, 0.66f, 0.85f);
            style.Colors[ImGuiCol_Header] = ImVec4(0.13f, 0.23f, 0.30f, 1);
            style.Colors[ImGuiCol_Button] = ImVec4(0.12f, 0.30f, 0.40f, 1);
            style.FontSizeBase = 16;
            baseStyle_=ImGui::GetStyle();
            defaultStyle_=baseStyle_;
            loadFont();
            if (!ImGui_ImplGlfw_InitForOpenGL(window_.nativeHandle(),true))
                throw std::runtime_error("Cannot initialize ImGui GLFW backend.");
            platformReady_=true;
#ifdef _WIN32
            ImGui::GetPlatformIO().Platform_SetImeDataFn=setImeData;
#endif
            if (!ImGui_ImplOpenGL3_Init("#version 330 core"))
                throw std::runtime_error("Cannot initialize ImGui OpenGL backend.");
            rendererReady_=true;
#ifdef _WIN32
            installShortcutInput();
#endif
        } catch (...) { shutdown(); throw; }
    }
    ~ImGuiSystem() { shutdown(); }
    ImGuiSystem(const ImGuiSystem&)=delete;
    ImGuiSystem& operator=(const ImGuiSystem&)=delete;
    // Settings use logical pixels; apply them before NewFrame so DPI scaling
    // remains independent and the current frame keeps a consistent layout.
    [[nodiscard]] const ImGuiStyle& editorStyle() const noexcept { return baseStyle_; }
    void setEditorStyle(const ImGuiStyle& style) { baseStyle_=style; styleDirty_=true; }
    void resetEditorStyle() { setEditorStyle(defaultStyle_); }
    [[nodiscard]] const ImGuiStyle& defaultEditorStyle() const noexcept { return defaultStyle_; }
    void beginFrame(bool playerMouseCaptured=false) {
        ImGui::SetCurrentContext(context_);
#ifdef _WIN32
        if(imeCaretWindow_&&GetFocus()!=imeCaretWindow_)releaseImeCaret();
#endif
        float x=1,y=1; glfwGetWindowContentScale(window_.nativeHandle(),&x,&y);
        const float scale=std::clamp(x,0.75f,3.0f);
        if (styleDirty_ || scale!=scale_) {
            ImGui::GetStyle()=baseStyle_; ImGui::GetStyle().ScaleAllSizes(scale);
            ImGui::GetStyle().FontScaleDpi=scale; scale_=scale;
            styleDirty_=false;
        }
        playerMouseInput_.prepare(playerMouseCaptured);
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplGlfw_NewFrame();
        panelLayout_.beforeFrame(ImGui::GetIO().DisplaySize);
        playerMouseInput_.filterEvents();ImGui::NewFrame();playerMouseInput_.finish();
        frameActive_=true;
    }
    [[nodiscard]] bool capturesMouse() const {
        return ImGui::GetIO().WantCaptureMouse || ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
    }
    [[nodiscard]] bool capturesKeyboard() const { return ImGui::GetIO().WantCaptureKeyboard; }
    int historyShortcut() {
#ifdef _WIN32
        const int command=shortcutCommand_;shortcutCommand_=0;return command;
#else
        return -1;
#endif
    }
    bool saveShortcut(){
#ifdef _WIN32
        return std::exchange(saveShortcut_,false);
#else
        return false;
#endif
    }
    void render() {
        ImGui::Render(); frameActive_=false;
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#ifdef _WIN32
        shortcutCommand_=0;
#endif
    }
    void cancelFrame() noexcept { if (frameActive_) { ImGui::EndFrame(); frameActive_=false; } }
private:
    Window& window_;
    ImGuiContext* context_=nullptr;
    ImGuiStyle baseStyle_,defaultStyle_;
    bool styleDirty_=false;
    bool platformReady_=false,rendererReady_=false,frameActive_=false;
    float scale_=0;
    std::vector<char> fontData;
#ifdef _WIN32
    HWND shortcutWindow_=nullptr;
    WNDPROC previousWindowProc_=nullptr;
    bool shortcutZDown_=false,saveShortcut_=false;
    int shortcutCommand_=0;
    static constexpr const wchar_t* shortcutProperty_=L"3DGameEngine.ImGuiShortcuts";
    void installShortcutInput() {
        shortcutWindow_=static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
        if(!shortcutWindow_||!SetPropW(shortcutWindow_,shortcutProperty_,this))throw std::runtime_error("Cannot attach editor shortcut input.");
        SetLastError(0);
        previousWindowProc_=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(shortcutWindow_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(shortcutWindowProc)));
        if(!previousWindowProc_&&GetLastError()!=0){RemovePropW(shortcutWindow_,shortcutProperty_);shortcutWindow_=nullptr;throw std::runtime_error("Cannot attach editor shortcut input.");}
    }
    void releaseShortcutInput() noexcept {
        if(!shortcutWindow_)return;
        if(reinterpret_cast<WNDPROC>(GetWindowLongPtrW(shortcutWindow_,GWLP_WNDPROC))==shortcutWindowProc)
            SetWindowLongPtrW(shortcutWindow_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(previousWindowProc_));
        RemovePropW(shortcutWindow_,shortcutProperty_);shortcutWindow_=nullptr;previousWindowProc_=nullptr;
    }
    static LRESULT CALLBACK shortcutWindowProc(HWND hwnd,UINT message,WPARAM key,LPARAM data) {
        auto* self=static_cast<ImGuiSystem*>(GetPropW(hwnd,shortcutProperty_));
        if(!self)return DefWindowProcW(hwnd,message,key,data);
        const bool down=message==WM_KEYDOWN||message==WM_SYSKEYDOWN||message==WM_IME_KEYDOWN;
        const bool up=message==WM_KEYUP||message==WM_SYSKEYUP||message==WM_IME_KEYUP;
        if(down||up) {
            // An IME may replace the virtual key with VK_PROCESSKEY. The scan code still identifies Z.
            const auto scan=static_cast<UINT>((static_cast<ULONG_PTR>(data)>>16)&0xff);
            const auto physical=scan?MapVirtualKeyW(scan,MAPVK_VSC_TO_VK_EX):static_cast<UINT>(key);
            if(down&&physical=='S'&&(static_cast<ULONG_PTR>(data)&(1u<<30))==0&&(GetKeyState(VK_CONTROL)&0x8000)!=0&&(GetKeyState(VK_MENU)&0x8000)==0)self->saveShortcut_=true;
            if(physical=='Z') {
                if(up)self->shortcutZDown_=false;
                else if(!self->shortcutZDown_&&(static_cast<ULONG_PTR>(data)&(1u<<30))==0) {
                    self->shortcutZDown_=true;
                    if((GetKeyState(VK_CONTROL)&0x8000)!=0&&(GetKeyState(VK_MENU)&0x8000)==0)
                        self->shortcutCommand_=(GetKeyState(VK_SHIFT)&0x8000)!=0?2:1;
                }
            }
        } else if(message==WM_KILLFOCUS) {self->shortcutZDown_=false;self->shortcutCommand_=0;}
        return CallWindowProcW(self->previousWindowProc_,hwnd,message,key,data);
    }
    inline static thread_local HWND imeCaretWindow_=nullptr;
    inline static thread_local LONG imeCaretHeight_=0;
    static void releaseImeCaret() {
        if(imeCaretWindow_)DestroyCaret();
        imeCaretWindow_=nullptr;imeCaretHeight_=0;
    }
    static void setImeData(ImGuiContext*,ImGuiViewport* viewport,ImGuiPlatformImeData* data) {
        const auto hwnd=static_cast<HWND>(viewport->PlatformHandleRaw);
        if(!hwnd)return;
        const auto context=ImmGetContext(hwnd);if(!context)return;
        if(!data->WantTextInput) {
            releaseImeCaret();
            if(ImmGetCompositionStringW(context,GCS_COMPSTR,nullptr,0)>0)
                ImmNotifyIME(context,NI_COMPOSITIONSTR,CPS_CANCEL,0);
            ImmReleaseContext(hwnd,context);return;
        }
        if(!data->WantVisible){ImmReleaseContext(hwnd,context);return;}
        const LONG x=static_cast<LONG>(data->InputPos.x-viewport->Pos.x);
        const LONG y=static_cast<LONG>(data->InputPos.y-viewport->Pos.y);
        const LONG height=std::max<LONG>(1,static_cast<LONG>(data->InputLineHeight));
        // Keep a native caret for IMEs that obtain their text position through Windows.
        // ImGui still draws the visible caret itself.
        if(imeCaretWindow_!=hwnd||imeCaretHeight_!=height) {
            releaseImeCaret();
            if(CreateCaret(hwnd,nullptr,1,height)){imeCaretWindow_=hwnd;imeCaretHeight_=height;}
        }
        if(imeCaretWindow_==hwnd)SetCaretPos(x,y);
        // Reconfiguring composition UI while an IME is composing can disrupt its own UI updates.
        if(ImmGetCompositionStringW(context,GCS_COMPSTR,nullptr,0)<=0) {
            LOGFONTW font{};font.lfHeight=-height;font.lfCharSet=DEFAULT_CHARSET;
            std::wcscpy(font.lfFaceName,L"Microsoft YaHei");
            LOGFONTW currentFont{};
            if(!ImmGetCompositionFontW(context,&currentFont)||currentFont.lfHeight!=font.lfHeight||std::wcscmp(currentFont.lfFaceName,font.lfFaceName)!=0)
                ImmSetCompositionFontW(context,&font);
            COMPOSITIONFORM composition{};composition.dwStyle=CFS_POINT;composition.ptCurrentPos={x,y};
            ImmSetCompositionWindow(context,&composition);
            CANDIDATEFORM candidate{};candidate.dwStyle=CFS_EXCLUDE;candidate.ptCurrentPos={x,y+height};
            candidate.rcArea={x,y,x+1,y+height};ImmSetCandidateWindow(context,&candidate);
        }
        ImmReleaseContext(hwnd,context);
    }
#endif
    void loadFont()
    {
#ifdef _WIN32
        wchar_t folder[MAX_PATH] = {};
        if (!GetWindowsDirectoryW(folder, MAX_PATH)) return;
        for (const wchar_t* name : { L"msyh.ttc",L"simhei.ttf" })
        {
            std::filesystem::path path = std::filesystem::path(folder) / L"Fonts" / name;
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file) continue;
            auto size = file.tellg();
            if (size <= 0 || size > 64 * 1024 * 1024) continue;
            fontData.resize(static_cast<std::size_t>(size));
            file.seekg(0);
            if (!file.read(fontData.data(), static_cast<std::streamsize>(fontData.size()))) continue;
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            const bool chineseFont = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(fontData.data(), static_cast<int>(fontData.size()), 16, &config) != nullptr;
            if (chineseFont) return;
        }
#endif
    }
    void shutdown() noexcept {
        if (!context_) return;
        ImGui::SetCurrentContext(context_); cancelFrame();
#ifdef _WIN32
        releaseShortcutInput();releaseImeCaret();
#endif
        if (rendererReady_) ImGui_ImplOpenGL3_Shutdown();
        if (platformReady_) ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext(context_); context_=nullptr;
    }
};
} // namespace engine
