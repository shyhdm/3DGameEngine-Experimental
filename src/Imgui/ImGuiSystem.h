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
            ImGui::StyleColorsDark();
            auto& style = ImGui::GetStyle();
            style.WindowRounding = 8; style.FrameRounding = 4;
            style.WindowPadding = ImVec2(12, 10);
            style.ItemSpacing = ImVec2(8, 7);
            style.Colors[ImGuiCol_WindowBg] = ImVec4(0.075f, 0.09f, 0.12f, 0.98f);
            style.Colors[ImGuiCol_Header] = ImVec4(0.13f, 0.23f, 0.30f, 1);
            style.Colors[ImGuiCol_Button] = ImVec4(0.12f, 0.30f, 0.40f, 1);
            style.FontSizeBase = 16;
            baseStyle_=ImGui::GetStyle();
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
    void beginFrame() {
        ImGui::SetCurrentContext(context_);
        float x=1,y=1; glfwGetWindowContentScale(window_.nativeHandle(),&x,&y);
        const float scale=std::clamp(x,0.75f,3.0f);
        if (scale!=scale_) {
            ImGui::GetStyle()=baseStyle_; ImGui::GetStyle().ScaleAllSizes(scale);
            ImGui::GetStyle().FontScaleDpi=scale; scale_=scale;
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
    ImGuiStyle baseStyle_;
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
