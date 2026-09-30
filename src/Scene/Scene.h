#pragma once

namespace engine {
class SceneCamera;
class Scene {
public:
    virtual ~Scene() = default;
    [[nodiscard]] virtual SceneCamera* camera() noexcept { return nullptr; }
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void render(float time,int width,int height) = 0;
};
} // namespace engine
