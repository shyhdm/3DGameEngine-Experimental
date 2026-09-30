#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Object.h"
#include <filesystem>
#include <string_view>

namespace engine {
class SceneCamera;
class Input;
class Object;
class Scene {
public:
    enum class MouseTool { Drag,Move };
    struct MouseOptions {
        bool localSpace=false;
        float dragStrength=120,dragDamping=22,dragForceLimit=200;
    };
    void setMouseOptions(const MouseOptions& options) noexcept { mouseOptions_=options; }
    const MouseOptions& mouseOptions() const noexcept { return mouseOptions_; }
    virtual ~Scene() = default;
    void setMouseTool(MouseTool tool,bool visible) noexcept { mouseTool_=tool; toolsVisible_=visible; }
    MouseTool mouseTool() const noexcept { return mouseTool_; }
    bool toolsVisible() const noexcept { return toolsVisible_; }
    virtual bool manipulatingObject() const noexcept { return false; }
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
    [[nodiscard]] Object* findObject(Object::Id id) noexcept {
        for(std::size_t i=0;i<objectCount();++i) {
            auto* object=objectAt(i);
            if(object && object->id()==id) return object;
        }
        return nullptr;
    }
    virtual Object* spawnPrefab(std::string_view,glm::vec3,float) { return nullptr; }
    virtual void cancelPrefabPreview() noexcept {}
    virtual bool previewPrefab(std::string_view,float,float,int,int) { return false; }
    virtual bool dropPrefab(std::string_view,float,float,int,int) { return false; }
    virtual bool destroyObject(Object::Id) { return false; }
    virtual bool loadScript(const std::filesystem::path&) { return false; }
    virtual void stopScript() noexcept {}
    virtual const std::string& scriptError() const noexcept { static const std::string empty; return empty; }
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void render(float time,int width,int height) = 0;
private:
    MouseOptions mouseOptions_;
    MouseTool mouseTool_=MouseTool::Drag;
    bool toolsVisible_=true;
    RenderSettings renderSettings_;
    bool wireframe_=false,paused_=false;
};
} // namespace engine
