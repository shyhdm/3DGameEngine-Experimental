#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#endif

#include "Rendering/OpenGL.h"
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include "Core/ExitConfirmation.h"
#endif

#include <cstdio>
#include <functional>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace engine {

struct WindowConfig {
    int width = 1440;
    int height = 900;
    std::string title = "3DGameEngine";
    bool resizable = true;
    bool vsync = false;
    bool visible = true;
    int contextMajor = 3;
    int contextMinor = 3;
};

// Create, use and destroy windows on the main thread (GLFW requirement).
class Window final {
#ifdef _WIN32
    class ComLifetime final {
    public:
        ComLifetime() {
            const HRESULT result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
            if(FAILED(result))throw std::runtime_error("Window UI thread requires a COM single-threaded apartment.");
        }
        ~ComLifetime(){CoUninitialize();}
        ComLifetime(const ComLifetime&)=delete;
        ComLifetime& operator=(const ComLifetime&)=delete;
    };
#endif
    class GlfwLifetime final {
    public:
        GlfwLifetime() {
            if (references_ == 0) {
                glfwSetErrorCallback([](int code, const char* message) {
                    std::fprintf(stderr, "[GLFW %d] %s\n", code, message);
                });
                if (glfwInit() != GLFW_TRUE) {
                    throw std::runtime_error("GLFW initialization failed. See console output.");
                }
            }
            ++references_;
        }

        ~GlfwLifetime() {
            if (--references_ == 0) {
                glfwTerminate();
                glfwSetErrorCallback(nullptr);
            }
        }

        GlfwLifetime(const GlfwLifetime&) = delete;
        GlfwLifetime& operator=(const GlfwLifetime&) = delete;

    private:
        inline static unsigned int references_ = 0;
    };

public:
    explicit Window(const WindowConfig& config = {}) {
        if (config.width <= 0 || config.height <= 0) {
            throw std::invalid_argument("Window width and height must be positive.");
        }
        if (config.contextMajor < 3 || (config.contextMajor == 3 && config.contextMinor < 3) || config.contextMinor < 0) {
            throw std::invalid_argument("The engine requires OpenGL 3.3 or newer.");
        }

#ifdef _WIN32
        POINT cursor{};
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        const bool hasMonitor = GetCursorPos(&cursor) &&
            GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor);
#endif
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, config.contextMajor);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, config.contextMinor);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_RESIZABLE, config.resizable ? GLFW_TRUE : GLFW_FALSE);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
#ifdef _WIN32
        // Prefer compute shaders for particle reconstruction, occlusion and whitewater.
        if(config.contextMajor==3 && config.contextMinor==3){
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
            handle_=glfwCreateWindow(config.width,config.height,config.title.c_str(),nullptr,nullptr);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,config.contextMajor);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,config.contextMinor);
        }
#endif
        if(!handle_)handle_ = glfwCreateWindow(config.width, config.height, config.title.c_str(), nullptr, nullptr);
        if (!handle_) {
            // lifetime_ also releases GLFW when construction throws.
            throw std::runtime_error("Requested Window/OpenGL context creation failed. Check graphics drivers.");
        }
#ifdef _WIN32
        if (hasMonitor) {
            // Match RobotTraining_Physx's placement and work-area size limit.
            glfwSetWindowPos(handle_, monitor.rcWork.left + 32, monitor.rcWork.top + 32);
            int width = 0, height = 0;
            int left = 0, top = 0, right = 0, bottom = 0;
            glfwGetWindowSize(handle_, &width, &height);
            glfwGetWindowFrameSize(handle_, &left, &top, &right, &bottom);
            const RECT& area = monitor.rcWork;
            const int maxWidth = static_cast<int>(area.right - area.left) - left - right;
            const int maxHeight = static_cast<int>(area.bottom - area.top) - top - bottom;
            if (maxWidth > 0 && maxHeight > 0) {
                width = std::min(width, maxWidth);
                height = std::min(height, maxHeight);
                glfwSetWindowSize(handle_, width, height);
                glfwSetWindowPos(
                    handle_,
                    area.left + ((area.right - area.left) - width - left - right) / 2 + left,
                    area.top + ((area.bottom - area.top) - height - top - bottom) / 2 + top);
            }
        }
#endif
        makeCurrent();
        try {
            gl::initialize();
        } catch (...) {
            glfwDestroyWindow(handle_);
            handle_ = nullptr;
            throw;
        }
        glfwSetWindowUserPointer(handle_,this);
        glfwSetWindowFocusCallback(handle_,[](GLFWwindow* handle,int focused) {
            auto* window=static_cast<Window*>(glfwGetWindowUserPointer(handle));
            ++window->focusRevision_;
            if (!focused) {
                if (glfwRawMouseMotionSupported()) glfwSetInputMode(handle,GLFW_RAW_MOUSE_MOTION,GLFW_FALSE);
                glfwSetInputMode(handle,GLFW_CURSOR,GLFW_CURSOR_NORMAL);
            }
        });
        if (config.visible) glfwShowWindow(handle_);
        glfwSwapInterval(config.vsync ? 1 : 0);
        glfwSetWindowCloseCallback(handle_, [](GLFWwindow* window) {
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            static_cast<Window*>(glfwGetWindowUserPointer(window))->requestClose();
        });
        glfwSetKeyCallback(handle_, [](GLFWwindow* window, int key, int, int action, int) {
            if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
                auto* owner=static_cast<Window*>(glfwGetWindowUserPointer(window));
                if(!owner->escapeHandler||!owner->escapeHandler())owner->requestClose();
            }
        });
    }

    ~Window() {
        if (handle_) {
            glfwDestroyWindow(handle_);
        }
    }

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    [[nodiscard]] GLFWwindow* nativeHandle() const noexcept { return handle_; }
    [[nodiscard]] unsigned int focusRevision() const noexcept { return focusRevision_; }
    [[nodiscard]] bool shouldClose() const { return glfwWindowShouldClose(handle_) == GLFW_TRUE; }
    std::function<bool()> closeGuard;
    std::function<bool()> escapeHandler; // True when an editor/player tool consumes ESC.
    void requestClose() {
        if(closeGuard&&!closeGuard())return;
#ifdef _WIN32
        auto owner=GetAncestor(glfwGetWin32Window(handle_),GA_ROOT);
        if(!confirmExit(owner))return;
#endif
        close();
    }
    void close() { glfwSetWindowShouldClose(handle_, GLFW_TRUE); }
    void makeCurrent() const { glfwMakeContextCurrent(handle_); }
    void swapBuffers() const { glfwSwapBuffers(handle_); }
    void pollEvents() const { glfwPollEvents(); }
    void waitEvents(double seconds = 0.05) const { glfwWaitEventsTimeout(seconds); }
    [[nodiscard]] bool minimized() const { return glfwGetWindowAttrib(handle_, GLFW_ICONIFIED) == GLFW_TRUE; }

    [[nodiscard]] std::pair<int, int> framebufferSize() const {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(handle_, &width, &height);
        return {width, height};
    }

private:
    // Declared first, destroyed last: the window is destroyed before GLFW terminates.
#ifdef _WIN32
    // Keep text services alive until after the native windows and GLFW are destroyed.
    ComLifetime comLifetime_;
#endif
    GlfwLifetime lifetime_;
    GLFWwindow* handle_ = nullptr;
    unsigned int focusRevision_=0;
};

} // namespace engine
