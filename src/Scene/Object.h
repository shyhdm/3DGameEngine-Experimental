#pragma once
#include "Physics/RigidBody.h"
#include "Rendering/Material.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Tools/Camera.h"
#include <cstdint>
#include <string>

namespace engine {
// Scene-owned identity and components. IDs survive vector moves and are never reused.
class Object final {
public:
    using Id=std::uint64_t;
    enum class Kind { RigidBody,Camera,Light };
    Object(PhysicsWorld& world,const RigidBodyDesc& desc,ModelType type,glm::vec3 tint,std::string label={})
        : name(label.empty()?std::string("Object"):std::move(label)),
          model(type),color(tint),body(std::make_unique<RigidBody>(world,desc)) {}
    Object(std::string label,SceneCamera& value):name(std::move(label)),kind(Kind::Camera),camera(&value) {}
    Object(std::string label,glm::vec3 direction):name(std::move(label)),kind(Kind::Light),lightDirection(direction) {}
    Object(const Object&)=delete;
    Object& operator=(const Object&)=delete;
    Object(Object&&)=default;
    Object& operator=(Object&&)=default;
    [[nodiscard]] Id id() const noexcept { return id_; }
    static const char* ModelName(ModelType type) {
        switch(type) {
        case ModelType::Box: return "Cube";
        case ModelType::Plane: return "Plane";
        case ModelType::Sphere: return "Sphere";
        case ModelType::Cylinder: return "Cylinder";
        case ModelType::Cone: return "Cone";
        case ModelType::Capsule: return "Capsule";
        case ModelType::Torus: return "Torus";
        case ModelType::Imported: return "Imported";
        default: return "Unknown";
        }
    }
private:
    inline static Id nextId_=0;
    Id id_=++nextId_;
public:
    std::string name;
    Kind kind=Kind::RigidBody;
    ModelType model=ModelType::Box;
    glm::vec3 color{1};
    glm::vec2 surface{.25f,32};
    MaterialSettings material;
    std::string modelLabel;
    std::shared_ptr<const ModelData> importedModel;
    bool groundSlab=false;
    std::unique_ptr<RigidBody> body;
    SceneCamera* camera=nullptr; // Non-owning; the scene owns the camera.
    glm::vec3 lightDirection{0,-1,0};
};
} // namespace engine
