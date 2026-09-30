#pragma once

namespace engine {
class SceneCamera;
class Scene {
public:
    virtual ~Scene() = default;
    void setDebugOptions(bool wireframe,bool paused) noexcept { wireframe_=wireframe; paused_=paused; }
    [[nodiscard]] bool wireframe() const noexcept { return wireframe_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] virtual SceneCamera* camera() noexcept { return nullptr; }
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void render(float time,int width,int height) = 0;
private:
    bool wireframe_=false,paused_=false;
};
} // namespace engine
