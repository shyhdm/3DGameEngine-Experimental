#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Physics/PhysicsWorld.h"

namespace engine {
class SceneCamera;
class Input;
class Object;
class Scene {
public:
    virtual ~Scene() = default;
    void setRenderSettings(const RenderSettings& settings) noexcept { renderSettings_=settings; }
    [[nodiscard]] const RenderSettings& renderSettings() const noexcept { return renderSettings_; }
    void setDebugOptions(bool wireframe,bool paused) noexcept { wireframe_=wireframe; paused_=paused; }
    [[nodiscard]] bool wireframe() const noexcept { return wireframe_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] virtual SceneCamera* camera() noexcept { return nullptr; }
    virtual void configurePhysics(PhysicsSettings&) {}
    virtual void handleInput(const Input&,bool /*mouseBlocked*/) {}
    [[nodiscard]] virtual std::size_t objectCount() const noexcept { return 0; }
    [[nodiscard]] virtual Object* objectAt(std::size_t) noexcept { return nullptr; }
    [[nodiscard]] virtual Object* selectedObject() noexcept { return nullptr; }
    virtual void selectObject(Object*) noexcept {}
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void render(float time,int width,int height) = 0;
private:
    RenderSettings renderSettings_;
    bool wireframe_=false,paused_=false;
};
} // namespace engine
