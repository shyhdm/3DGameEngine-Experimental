#pragma once
#include "Physics/RigidBody.h"
#include "Rendering/Material.h"
#include "Rendering/Models/ModelLibrary.h"
#include "Tools/Camera.h"
#include <cstdint>
#include <cmath>
#include <algorithm>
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
    Object(std::string label,glm::vec3 direction):name(std::move(label)),kind(Kind::Light) {
        if(glm::dot(direction,direction)>1e-8f) {
            const auto towardLight=-glm::normalize(direction);
            lightAzimuth=glm::degrees(std::atan2(towardLight.x,towardLight.z));
            if(lightAzimuth<0) lightAzimuth+=360.f;
            lightElevation=glm::degrees(std::asin(std::clamp(towardLight.y,-1.f,1.f)));
        }
    }
    [[nodiscard]] glm::vec3 lightDirection() const noexcept {
        const float azimuth=glm::radians(std::remainder(lightAzimuth,360.f)),elevation=glm::radians(std::remainder(lightElevation,360.f));
        // 方位从 +Z 朝 +X 增加；仰角为光源相对水平面的角度，返回光线传播方向。
        return -glm::vec3{std::sin(azimuth)*std::cos(elevation),std::sin(elevation),std::cos(azimuth)*std::cos(elevation)};
    }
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
    float lightAzimuth=0,lightElevation=90;
};
} // namespace engine
