#pragma once
#include "Scene/Object.h"
#include <array>
#include <string_view>

namespace engine {
// Reusable model, material color and collision defaults. Instances own their actors.
struct Prefab {
    const char* name;
    ModelType model;
    BodyShape collision;
    glm::vec3 color;
    bool checkerGround=false;
    Object instantiate(PhysicsWorld& world,glm::vec3 position,glm::vec3 scale) const {
        RigidBodyDesc desc;
        desc.shape=collision; desc.position=position; desc.size=scale;
        if(checkerGround) {
            desc.isStatic=true;
            desc.position.y-=0.5f;
            desc.size={scale.x,1,scale.z};
        }
        Object object(world,desc,model,color,name);
        object.checkerGround=checkerGround;
        return object;
    }
    static const std::array<Prefab,8>& all() {
        static const std::array<Prefab,8> entries{{
            {"Cube",ModelType::Box,BodyShape::Box,{.75f,.18f,.10f}},
            {"Plane",ModelType::Plane,BodyShape::Plane,{.55f,.60f,.65f}},
            {"Sphere",ModelType::Sphere,BodyShape::Sphere,{.12f,.35f,.85f}},
            {"Cylinder",ModelType::Cylinder,BodyShape::Cylinder,{.16f,.60f,.28f}},
            {"Cone",ModelType::Cone,BodyShape::Cone,{.85f,.55f,.12f}},
            {"Capsule",ModelType::Capsule,BodyShape::Capsule,{.55f,.22f,.75f}},
            {"Torus",ModelType::Torus,BodyShape::Torus,{.12f,.65f,.65f}},
            {"Ground",ModelType::Plane,BodyShape::Box,{1,1,1},true}
        }};
        return entries;
    }
    static const Prefab* find(std::string_view name) {
        for(const auto& entry:all()) if(name==entry.name) return &entry;
        return nullptr;
    }
};
} // namespace engine
