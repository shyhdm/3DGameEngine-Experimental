#pragma once

#include "Core/Window.h"
#include "Scene/SceneManager.h"
#include "Tools/Camera.h"
#include "Tools/Input.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/DebugPanel.h"
#include "Diagnostics/Debuger.h"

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
    explicit Application(const WindowConfig& config = {}) : window_(config),input_(window_),imgui_(window_) {}

    ~Application() { window_.makeCurrent(); scenes_.clear(); }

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
            input_.beginFrame();
            window_.pollEvents();
            if (window_.shouldClose()) {
                break;
            }

            const auto [width, height] = window_.framebufferSize();
            if (window_.minimized() || width <= 0 || height <= 0) {
                releaseActiveCamera();
                window_.waitEvents();
                previousTime=glfwGetTime();
                continue;
            }

            // Framebuffer pixels (rather than window coordinates) handle DPI and resizing.
            glViewport(0, 0, width, height);
            glClearColor(color_.red, color_.green, color_.blue, color_.alpha);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const double now=glfwGetTime();
            const float deltaTime=static_cast<float>(now-previousTime);
            previousTime=now;

            imgui_.beginFrame();
            try {
                debuger_.draw(deltaTime);
                debugPanel_.draw(debuger_.fps());
                if (!scenes_.current()) releaseActiveCamera();
                scenes_.frame(deltaTime,static_cast<float>(now),width,height,
                    [this](Scene& scene,float dt) { updateSceneCamera(scene,dt); });
                if (render) render(static_cast<float>(now), width, height);
                imgui_.render();
            } catch (...) { imgui_.cancelFrame(); releaseActiveCamera(); throw; }
            window_.swapBuffers();

        }
        releaseActiveCamera();
        return 0;
    }

    [[nodiscard]] SceneManager& scenes() noexcept { return scenes_; }
    void setClearColor(ClearColor color) { color_ = color; }
    [[nodiscard]] Window& window() { return window_; }
    [[nodiscard]] Input& input() noexcept { return input_; }

private:
    Window window_;
    Input input_;
    ImGuiSystem imgui_;
    Debuger debuger_;
    DebugPanel debugPanel_;
    SceneCamera* activeCamera_=nullptr;
    ClearColor color_;
    // Scene GPU resources are destroyed before the window/context.
    SceneManager scenes_;
    void updateSceneCamera(Scene& scene,float deltaTime) {
        SceneCamera* camera=scene.camera();
        if (camera!=activeCamera_) { releaseActiveCamera(); activeCamera_=camera; }
        if (camera) camera->update(input_,deltaTime,imgui_.capturesMouse(),imgui_.capturesKeyboard());
        else releaseActiveCamera();
    }
    void releaseActiveCamera() noexcept {
        if (activeCamera_) activeCamera_->releaseInput(input_);
        else input_.releaseCursor();
        activeCamera_=nullptr;
    }
};

} // namespace engine
