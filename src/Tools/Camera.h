#pragma once
#include "Tools/Input.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace engine {
class Camera {
public:
    virtual ~Camera() = default;
    glm::vec3 position{0,0,3};
    float yaw=-90.0f,pitch=0.0f,roll=0.0f;
    float fieldOfView=60.0f,nearPlane=0.1f,farPlane=100.0f;

    [[nodiscard]] glm::vec3 forward() const {
        const float y=glm::radians(yaw),p=glm::radians(pitch);
        return glm::normalize(glm::vec3{std::cos(y)*std::cos(p),std::sin(p),std::sin(y)*std::cos(p)});
    }
    [[nodiscard]] glm::vec3 right() const {
        const float y=glm::radians(yaw);
        const glm::vec3 side{-std::sin(y),0,std::cos(y)};const auto vertical=glm::normalize(glm::cross(side,forward()));const float r=glm::radians(roll);return side*std::cos(r)+vertical*std::sin(r);
    }
    [[nodiscard]] glm::vec3 up() const {
        return glm::normalize(glm::cross(right(),forward()));
    }
    [[nodiscard]] glm::mat4 view() const {
        return glm::lookAtRH(position,position+forward(),up());
    }
    [[nodiscard]] glm::mat4 projection(float aspect) const {
        return glm::perspectiveRH_NO(glm::radians(std::clamp(fieldOfView,1.0f,120.0f)),
            aspect>0?aspect:1.0f,nearPlane,farPlane);
    }
    void orient(glm::vec3 direction,glm::vec3 side){
        direction=glm::normalize(direction);yaw=glm::degrees(std::atan2(direction.z,direction.x));pitch=glm::degrees(std::asin(std::clamp(direction.y,-1.f,1.f)));roll=0;
        const auto horizontal=right(),vertical=up();roll=glm::degrees(std::atan2(glm::dot(side,vertical),glm::dot(side,horizontal)));
    }
    virtual void lookAt(const glm::vec3& target) {
        const glm::vec3 offset=target-position;
        if (glm::dot(offset,offset)<1e-8f) return;
        const auto direction=glm::normalize(offset);roll=0;
        yaw=glm::degrees(std::atan2(direction.z,direction.x));
        pitch=glm::degrees(std::asin(std::clamp(direction.y,-1.0f,1.0f)));
    }
};

class SceneCamera final : public Camera {
public:
    // Editor-only baseline for dirty checks. Live navigation and archive data stay independent.
    struct EditedPose {glm::vec3 position;float yaw,pitch,roll;};
    EditedPose& editedPose(){
        if(!editedPose_)editedPose_=EditedPose{position,yaw,pitch,roll};
        return *editedPose_;
    }
    float moveSpeed=2.5f;
    float fastMultiplier=3.0f;
    float mouseSensitivity=0.12f;
    bool debugGrid=false;

    void lookAt(const glm::vec3& target) override {
        const float distance=glm::length(target-position);
        if(distance<.0001f) return;
        Camera::lookAt(target);
        orbitDistance_=distance;
    }
    void update(Input& input,float deltaTime,bool mouseBlocked=false,bool keyboardBlocked=false,bool middleNavigation=true,const std::function<float()>& surfaceDepth={}) {
        updateState(input,deltaTime,mouseBlocked,keyboardBlocked,middleNavigation,surfaceDepth);
        input.setCursorCaptured(looking_);
    }
    void releaseInput(Input& input) noexcept {
        reset();
        input.releaseCursor();
    }
    [[nodiscard]] bool looking() const noexcept { return looking_; }
    void reset() noexcept { looking_=false; orbiting_=false; waitForRelease_=false; middleWaitForRelease_=false; }
private:
    void updateState(const Input& input,float deltaTime,bool mouseBlocked,bool keyboardBlocked,bool middleNavigation,const std::function<float()>& surfaceDepth) {
        if (input.focusRevision()!=focusRevision_ || !input.focused()) {
            focusRevision_=input.focusRevision();
            reset();
            if (!input.focused()) return;
        }
        const bool rightMouse=input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT);
        const bool middleMouse=input.mouseDown(GLFW_MOUSE_BUTTON_MIDDLE);
        if(!middleMouse) middleWaitForRelease_=false;
        if(middleMouse && (mouseBlocked || !middleNavigation)) middleWaitForRelease_=true;
        if (!rightMouse) waitForRelease_=false;
        if (mouseBlocked) {
            looking_=false;
            if (rightMouse) waitForRelease_=true;
        }
        const bool wantsOrbit=!mouseBlocked && middleNavigation && middleMouse && !middleWaitForRelease_;
        const bool wantsLook=wantsOrbit || (!mouseBlocked && rightMouse && !waitForRelease_);
        const bool changed=wantsLook!=looking_ || wantsOrbit!=orbiting_;
        if(wantsOrbit && !orbiting_ && surfaceDepth) {
            const float depth=surfaceDepth();
            if(std::isfinite(depth) && depth>0) orbitDistance_=depth;
        }
        looking_=wantsLook;orbiting_=wantsOrbit;
        const bool paused=!std::isfinite(deltaTime) || deltaTime<=0 || deltaTime>0.1f;
        if (looking_ && !changed && !paused) {
            const auto center=position+forward()*orbitDistance_;
            const auto delta=input.mouseDelta();
            yaw=static_cast<float>(std::remainder(yaw+delta.x*mouseSensitivity,360.0));
            pitch=static_cast<float>(std::remainder(pitch-delta.y*mouseSensitivity,360.0));
            if(orbiting_) position=center-forward()*orbitDistance_;
        }
        if(!paused && !mouseBlocked && middleNavigation) {
            const double wheel=input.scrollDelta().y;
            if(std::isfinite(wheel) && wheel!=0) {
                position+=forward()*static_cast<float>(wheel);
                const float distance=orbitDistance_-static_cast<float>(wheel);
                // 穿过观察点后在前方重建中心，不限制相机继续前进，也不让中心落到身后。
                orbitDistance_=distance>.0001f?distance:std::max(1.f,nearPlane*2.f);
            }
        }
        if (paused || keyboardBlocked) return;
        const auto forwardDirection=forward();
        const auto rightDirection=right();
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

    std::optional<EditedPose> editedPose_;
    float orbitDistance_=3.f;
    bool looking_=false,orbiting_=false,waitForRelease_=false,middleWaitForRelease_=false;
    unsigned int focusRevision_=0;
};
} // namespace engine
