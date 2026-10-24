#pragma once
#include "Core/Window.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace engine {
class Input final {
public:
    struct Vector2 {
        double x=0;
        double y=0;
    };

    explicit Input(Window& window):window_(window) {
        auto* handle=window_.nativeHandle();
        if (!instances_.emplace(handle,this).second)
            throw std::logic_error("Only one Input instance may be attached to a window.");
        previousKeyCallback_=glfwSetKeyCallback(handle,keyCallback);
        previousMouseButtonCallback_=glfwSetMouseButtonCallback(handle,mouseButtonCallback);
        previousCursorPositionCallback_=glfwSetCursorPosCallback(handle,cursorPositionCallback);
        previousScrollCallback_=glfwSetScrollCallback(handle,scrollCallback);
        previousCharacterCallback_=glfwSetCharCallback(handle,characterCallback);
        previousFocusCallback_=glfwSetWindowFocusCallback(handle,focusCallback);
        glfwGetCursorPos(handle,&mousePosition_.x,&mousePosition_.y);
        cursorSampled_=std::isfinite(mousePosition_.x) && std::isfinite(mousePosition_.y);
        for (int key=0;key<=GLFW_KEY_LAST;++key)
            keysDown_[key]=glfwGetKey(handle,key)==GLFW_PRESS;
        for (int button=0;button<=GLFW_MOUSE_BUTTON_LAST;++button)
            mouseButtonsDown_[button]=glfwGetMouseButton(handle,button)==GLFW_PRESS;
    }
    ~Input() noexcept {
        releaseCursor();
        auto* handle=window_.nativeHandle();
        glfwSetKeyCallback(handle,previousKeyCallback_);
        glfwSetMouseButtonCallback(handle,previousMouseButtonCallback_);
        glfwSetCursorPosCallback(handle,previousCursorPositionCallback_);
        glfwSetScrollCallback(handle,previousScrollCallback_);
        glfwSetCharCallback(handle,previousCharacterCallback_);
        glfwSetWindowFocusCallback(handle,previousFocusCallback_);
        instances_.erase(handle);
    }
    Input(const Input&)=delete;
    Input& operator=(const Input&)=delete;

    // Call once immediately before polling window events.
    void beginFrame() noexcept {
        shortcutInputBlocked_=false;
        keysPressed_.fill(false);
        keysReleased_.fill(false);
        keysRepeated_.fill(false);
        mouseButtonsPressed_.fill(false);
        mouseButtonsReleased_.fill(false);
        mouseDelta_={};
        scrollDelta_={};
        textInput_.clear();
    }

    // Shortcut keys remain consumed until released, including frames after Ctrl is released.
    void consumeKeyUntilRelease(int key) noexcept {
        if(validKey(key)&&keysDown_[key])keysConsumed_[key]=true;
    }
    // ImGui keeps receiving raw events. Scene input is exclusive while a shortcut is held.
    void reserveEditorShortcuts(bool uiModifier=false) noexcept {
        const bool modifier=uiModifier||keysDown_[GLFW_KEY_LEFT_CONTROL]||keysDown_[GLFW_KEY_RIGHT_CONTROL]||keysDown_[GLFW_KEY_LEFT_SUPER]||keysDown_[GLFW_KEY_RIGHT_SUPER];
        for(int key=GLFW_KEY_SPACE;key<GLFW_KEY_LEFT_SHIFT;++key){
            if(modifier&&keysDown_[key])keysConsumed_[key]=true;
            shortcutInputBlocked_|=keysConsumed_[key]!=0;
        }
    }
    [[nodiscard]] bool keyDown(int key) const noexcept {
        return !shortcutInputBlocked_ && focused() && validKey(key) && !keysConsumed_[key] && keysDown_[key];
    }
    [[nodiscard]] bool keyPressed(int key) const noexcept {
        return !shortcutInputBlocked_ && focused() && validKey(key) && !keysConsumed_[key] && keysPressed_[key];
    }
    [[nodiscard]] bool keyReleased(int key) const noexcept {
        return !shortcutInputBlocked_ && validKey(key) && keysReleased_[key];
    }
    [[nodiscard]] bool keyRepeated(int key) const noexcept {
        return !shortcutInputBlocked_ && focused() && validKey(key) && !keysConsumed_[key] && keysRepeated_[key];
    }
    [[nodiscard]] bool mouseDown(int button) const noexcept {
        return !shortcutInputBlocked_ && focused() && validMouseButton(button) && mouseButtonsDown_[button];
    }
    [[nodiscard]] bool mousePressed(int button) const noexcept {
        return !shortcutInputBlocked_ && focused() && validMouseButton(button) && mouseButtonsPressed_[button];
    }
    [[nodiscard]] bool mouseReleased(int button) const noexcept {
        return !shortcutInputBlocked_ && validMouseButton(button) && mouseButtonsReleased_[button];
    }
    [[nodiscard]] bool focused() const {
        return glfwGetWindowAttrib(window_.nativeHandle(),GLFW_FOCUSED)!=0;
    }
    [[nodiscard]] unsigned int focusRevision() const noexcept {
        return window_.focusRevision();
    }
    [[nodiscard]] Vector2 mousePosition() const noexcept { return mousePosition_; }
    [[nodiscard]] Vector2 mouseDelta() const noexcept { return shortcutInputBlocked_?Vector2{}:mouseDelta_; }
    [[nodiscard]] Vector2 scrollDelta() const noexcept { return shortcutInputBlocked_?Vector2{}:scrollDelta_; }
    [[nodiscard]] const std::u32string& textInput() const noexcept { return textInput_; }
    void cursorPosition(double& x,double& y) const noexcept {
        x=mousePosition_.x;
        y=mousePosition_.y;
    }

    void setCursorCaptured(bool captured) noexcept {
        auto* handle=window_.nativeHandle();
        const int mode=captured?GLFW_CURSOR_DISABLED:GLFW_CURSOR_NORMAL;
        if (glfwGetInputMode(handle,GLFW_CURSOR)!=mode) glfwSetInputMode(handle,GLFW_CURSOR,mode);
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(handle,GLFW_RAW_MOUSE_MOTION,captured?GLFW_TRUE:GLFW_FALSE);
        if (cursorCaptured_!=captured) {
            cursorCaptured_=captured;
            cursorSampled_=false;
            mouseDelta_={};
        }
    }
    void releaseCursor() noexcept { setCursorCaptured(false); }
    [[nodiscard]] bool cursorCaptured() const noexcept { return cursorCaptured_; }

    void bindKey(std::string action,int key) {
        if (action.empty()) throw std::invalid_argument("Input action name must not be empty.");
        if (!validKey(key)) throw std::out_of_range("Key code is outside the GLFW key range.");
        addBinding(std::move(action),{Device::Keyboard,key});
    }
    void bindMouseButton(std::string action,int button) {
        if (action.empty()) throw std::invalid_argument("Input action name must not be empty.");
        if (!validMouseButton(button)) throw std::out_of_range("Mouse button is outside the GLFW button range.");
        addBinding(std::move(action),{Device::Mouse,button});
    }
    void clearAction(std::string_view action) { actions_.erase(std::string(action)); }
    void clearActions() noexcept { actions_.clear(); }
    [[nodiscard]] bool actionDown(std::string_view action) const {
        return queryAction(action,[this](const Binding& binding) { return bindingDown(binding); });
    }
    [[nodiscard]] bool actionPressed(std::string_view action) const {
        return queryAction(action,[this](const Binding& binding) { return bindingPressed(binding); });
    }
    [[nodiscard]] bool actionReleased(std::string_view action) const {
        return queryAction(action,[this](const Binding& binding) { return bindingReleased(binding); });
    }

    [[nodiscard]] bool joystickPresent(int joystick) const noexcept {
        return joystick>=GLFW_JOYSTICK_1 && joystick<=GLFW_JOYSTICK_LAST &&
            glfwJoystickPresent(joystick)==GLFW_TRUE;
    }
    [[nodiscard]] bool gamepadPresent(int joystick=GLFW_JOYSTICK_1) const noexcept {
        return joystickPresent(joystick) && glfwJoystickIsGamepad(joystick)==GLFW_TRUE;
    }
    [[nodiscard]] bool gamepadState(GLFWgamepadstate& state,int joystick=GLFW_JOYSTICK_1) const noexcept {
        return gamepadPresent(joystick) && glfwGetGamepadState(joystick,&state)==GLFW_TRUE;
    }
private:
    enum class Device { Keyboard,Mouse };
    struct Binding {
        Device device;
        int code;
        [[nodiscard]] bool operator==(const Binding&) const noexcept=default;
    };
    static constexpr std::size_t keyCount_=GLFW_KEY_LAST+1;
    static constexpr std::size_t mouseButtonCount_=GLFW_MOUSE_BUTTON_LAST+1;

    Window& window_;
    std::array<unsigned char,keyCount_> keysDown_{},keysConsumed_{};
    std::array<unsigned char,keyCount_> keysPressed_{};
    std::array<unsigned char,keyCount_> keysReleased_{};
    std::array<unsigned char,keyCount_> keysRepeated_{};
    std::array<unsigned char,mouseButtonCount_> mouseButtonsDown_{};
    std::array<unsigned char,mouseButtonCount_> mouseButtonsPressed_{};
    std::array<unsigned char,mouseButtonCount_> mouseButtonsReleased_{};
    Vector2 mousePosition_{},mouseDelta_{},scrollDelta_{};
    std::u32string textInput_;
    std::unordered_map<std::string,std::vector<Binding>> actions_;
    bool cursorCaptured_=false,cursorSampled_=false,shortcutInputBlocked_=false;
    GLFWkeyfun previousKeyCallback_=nullptr;
    GLFWmousebuttonfun previousMouseButtonCallback_=nullptr;
    GLFWcursorposfun previousCursorPositionCallback_=nullptr;
    GLFWscrollfun previousScrollCallback_=nullptr;
    GLFWcharfun previousCharacterCallback_=nullptr;
    GLFWwindowfocusfun previousFocusCallback_=nullptr;
    inline static std::unordered_map<GLFWwindow*,Input*> instances_;

    [[nodiscard]] static bool validKey(int key) noexcept { return key>=0 && key<=GLFW_KEY_LAST; }
    [[nodiscard]] static bool validMouseButton(int button) noexcept {
        return button>=0 && button<=GLFW_MOUSE_BUTTON_LAST;
    }
    [[nodiscard]] static Input* instance(GLFWwindow* window) noexcept {
        const auto iterator=instances_.find(window);
        return iterator==instances_.end()?nullptr:iterator->second;
    }
    static void keyCallback(GLFWwindow* window,int key,int scancode,int action,int modifiers) {
        auto* input=instance(window);
        if (input && validKey(key)) {
            if(key>=GLFW_KEY_SPACE&&key<GLFW_KEY_LEFT_SHIFT&&(modifiers&(GLFW_MOD_CONTROL|GLFW_MOD_SUPER))&&action!=GLFW_RELEASE){
                input->keysConsumed_[key]=true;input->shortcutInputBlocked_=true;
            }
            if (action==GLFW_PRESS) {
                if (!input->keysDown_[key]) input->keysPressed_[key]=true;
                input->keysDown_[key]=true;
            } else if (action==GLFW_RELEASE) {
                input->keysDown_[key]=false;
                input->shortcutInputBlocked_|=input->keysConsumed_[key]!=0;
                input->keysConsumed_[key]=false;
                input->keysReleased_[key]=true;
            } else if (action==GLFW_REPEAT) {
                input->keysDown_[key]=true;
                input->keysRepeated_[key]=true;
            }
        }
        if (input && input->previousKeyCallback_)
            input->previousKeyCallback_(window,key,scancode,action,modifiers);
    }
    static void mouseButtonCallback(GLFWwindow* window,int button,int action,int modifiers) {
        auto* input=instance(window);
        if (input && validMouseButton(button)) {
            if (action==GLFW_PRESS) {
                if (!input->mouseButtonsDown_[button]) input->mouseButtonsPressed_[button]=true;
                input->mouseButtonsDown_[button]=true;
            } else if (action==GLFW_RELEASE) {
                input->mouseButtonsDown_[button]=false;
                input->mouseButtonsReleased_[button]=true;
            }
        }
        if (input && input->previousMouseButtonCallback_)
            input->previousMouseButtonCallback_(window,button,action,modifiers);
    }
    static void cursorPositionCallback(GLFWwindow* window,double x,double y) {
        auto* input=instance(window);
        if (input && std::isfinite(x) && std::isfinite(y)) {
            if (input->cursorSampled_) {
                input->mouseDelta_.x+=x-input->mousePosition_.x;
                input->mouseDelta_.y+=y-input->mousePosition_.y;
            }
            input->mousePosition_={x,y};
            input->cursorSampled_=true;
        }
        if (input && input->previousCursorPositionCallback_)
            input->previousCursorPositionCallback_(window,x,y);
    }
    static void scrollCallback(GLFWwindow* window,double x,double y) {
        auto* input=instance(window);
        if (input) {
            input->scrollDelta_.x+=x;
            input->scrollDelta_.y+=y;
        }
        if (input && input->previousScrollCallback_)
            input->previousScrollCallback_(window,x,y);
    }
    static void characterCallback(GLFWwindow* window,unsigned int codepoint) {
        auto* input=instance(window);
        if (input && codepoint<=0x10ffff) input->textInput_.push_back(static_cast<char32_t>(codepoint));
        if (input && input->previousCharacterCallback_)
            input->previousCharacterCallback_(window,codepoint);
    }
    static void focusCallback(GLFWwindow* window,int focused) {
        auto* input=instance(window);
        if (input) input->handleFocus(focused==GLFW_TRUE);
        if (input && input->previousFocusCallback_) input->previousFocusCallback_(window,focused);
    }
    void handleFocus(bool focused) noexcept {
        cursorSampled_=false;
        mouseDelta_={};
        scrollDelta_={};
        if (focused) return;
        for (std::size_t key=0;key<keyCount_;++key) {
            if (keysDown_[key]) keysReleased_[key]=true;
            keysDown_[key]=false;
            keysConsumed_[key]=false;
        }
        for (std::size_t button=0;button<mouseButtonCount_;++button) {
            if (mouseButtonsDown_[button]) mouseButtonsReleased_[button]=true;
            mouseButtonsDown_[button]=false;
        }
        cursorCaptured_=false;
        textInput_.clear();
    }
    void addBinding(std::string action,Binding binding) {
        auto& bindings=actions_[std::move(action)];
        if (std::find(bindings.begin(),bindings.end(),binding)==bindings.end()) bindings.push_back(binding);
    }
    template<class Predicate>
    [[nodiscard]] bool queryAction(std::string_view action,Predicate predicate) const {
        const auto iterator=actions_.find(std::string(action));
        return iterator!=actions_.end() &&
            std::any_of(iterator->second.begin(),iterator->second.end(),predicate);
    }
    [[nodiscard]] bool bindingDown(const Binding& binding) const noexcept {
        return binding.device==Device::Keyboard?keyDown(binding.code):mouseDown(binding.code);
    }
    [[nodiscard]] bool bindingPressed(const Binding& binding) const noexcept {
        return binding.device==Device::Keyboard?keyPressed(binding.code):mousePressed(binding.code);
    }
    [[nodiscard]] bool bindingReleased(const Binding& binding) const noexcept {
        return binding.device==Device::Keyboard?keyReleased(binding.code):mouseReleased(binding.code);
    }
};
} // namespace engine
