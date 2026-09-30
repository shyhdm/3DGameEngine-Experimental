#pragma once
#include "Core/Window.h"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <vector>

namespace engine {
class ImGuiSystem final {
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
            if (!ImGui_ImplOpenGL3_Init("#version 330 core"))
                throw std::runtime_error("Cannot initialize ImGui OpenGL backend.");
            rendererReady_=true;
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
    void beginFrame() {
        ImGui::SetCurrentContext(context_);
        float x=1,y=1; glfwGetWindowContentScale(window_.nativeHandle(),&x,&y);
        const float scale=std::clamp(x,0.75f,3.0f);
        if (styleDirty_ || scale!=scale_) {
            ImGui::GetStyle()=baseStyle_; ImGui::GetStyle().ScaleAllSizes(scale);
            ImGui::GetStyle().FontScaleDpi=scale; scale_=scale;
            styleDirty_=false;
        }
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame();
        frameActive_=true;
    }
    [[nodiscard]] bool capturesMouse() const {
        return ImGui::GetIO().WantCaptureMouse || ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
    }
    [[nodiscard]] bool capturesKeyboard() const { return ImGui::GetIO().WantCaptureKeyboard; }
    void render() {
        ImGui::Render(); frameActive_=false;
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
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
        if (rendererReady_) ImGui_ImplOpenGL3_Shutdown();
        if (platformReady_) ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext(context_); context_=nullptr;
    }
};
} // namespace engine
