#pragma once
#include "Tools/Input.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace engine {
class Camera {
public:
    virtual ~Camera() = default;
    glm::vec3 position{0,0,3};
    float yaw=-90.0f,pitch=0.0f;
    float fieldOfView=60.0f,nearPlane=0.1f,farPlane=100.0f;

    [[nodiscard]] glm::vec3 forward() const {
        const float y=glm::radians(yaw),p=glm::radians(std::clamp(pitch,-89.0f,89.0f));
        return glm::normalize(glm::vec3{std::cos(y)*std::cos(p),std::sin(p),std::sin(y)*std::cos(p)});
    }
    [[nodiscard]] glm::mat4 view() const {
        return glm::lookAtRH(position,position+forward(),glm::vec3{0,1,0});
    }
    [[nodiscard]] glm::mat4 projection(float aspect) const {
        return glm::perspectiveRH_NO(glm::radians(std::clamp(fieldOfView,1.0f,120.0f)),
            aspect>0?aspect:1.0f,nearPlane,farPlane);
    }
    void lookAt(const glm::vec3& target) {
        const glm::vec3 offset=target-position;
        if (glm::dot(offset,offset)<1e-8f) return;
        const auto direction=glm::normalize(offset);
        yaw=glm::degrees(std::atan2(direction.z,direction.x));
        pitch=std::clamp(glm::degrees(std::asin(std::clamp(direction.y,-1.0f,1.0f))),-89.0f,89.0f);
    }
};

class SceneCamera final : public Camera {
public:
    float moveSpeed=2.5f;
    float fastMultiplier=3.0f;
    float mouseSensitivity=0.12f;

    void update(Input& input,float deltaTime,bool mouseBlocked=false,bool keyboardBlocked=false) {
        updateState(input,deltaTime,mouseBlocked,keyboardBlocked);
        input.setCursorCaptured(looking_);
    }
    void releaseInput(Input& input) noexcept {
        reset();
        input.releaseCursor();
    }
    [[nodiscard]] bool looking() const noexcept { return looking_; }
    void reset() noexcept { looking_=false; waitForRelease_=false; }
private:
    void updateState(const Input& input,float deltaTime,bool mouseBlocked,bool keyboardBlocked) {
        if (input.focusRevision()!=focusRevision_ || !input.focused()) {
            focusRevision_=input.focusRevision();
            reset();
            if (!input.focused()) return;
        }
        const bool rightMouse=input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT);
        if (!rightMouse) waitForRelease_=false;
        if (mouseBlocked) {
            looking_=false;
            if (rightMouse) waitForRelease_=true;
        }
        const bool wantsLook=rightMouse && !waitForRelease_ && !mouseBlocked;
        const bool changed=wantsLook!=looking_;
        if (changed) looking_=wantsLook;
        const bool paused=!std::isfinite(deltaTime) || deltaTime<=0 || deltaTime>0.1f;
        if (looking_ && !changed && !paused) {
            const auto delta=input.mouseDelta();
            yaw=static_cast<float>(std::remainder(yaw+delta.x*mouseSensitivity,360.0));
            pitch=static_cast<float>(std::clamp(pitch-delta.y*mouseSensitivity,-89.0,89.0));
        }
        if (paused || keyboardBlocked) return;
        const auto forwardDirection=forward();
        const auto rightDirection=glm::normalize(glm::cross(forwardDirection,glm::vec3{0,1,0}));
        glm::vec3 direction{0};
        if (input.keyDown(GLFW_KEY_W)) direction+=forwardDirection;
        if (input.keyDown(GLFW_KEY_S)) direction-=forwardDirection;
        if (input.keyDown(GLFW_KEY_D)) direction+=rightDirection;
        if (input.keyDown(GLFW_KEY_A)) direction-=rightDirection;
        if (input.keyDown(GLFW_KEY_E)) direction.y+=1;
        if (input.keyDown(GLFW_KEY_Q)) direction.y-=1;
        const float length=glm::length(direction);
        if (length>0.0001f) {
            const float speed=input.keyDown(GLFW_KEY_LEFT_SHIFT)?moveSpeed*fastMultiplier:moveSpeed;
            position+=direction/length*speed*std::clamp(deltaTime,0.0f,0.1f);
        }
    }

    bool looking_=false,waitForRelease_=false;
    unsigned int focusRevision_=0;
};
} // namespace engine
