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
    Object instantiate(PhysicsWorld& world,glm::vec3 position,glm::vec3 scale) const {
        RigidBodyDesc desc;
        desc.shape=collision; desc.position=position; desc.size=scale;
        return Object(world,desc,model,color,name);
    }
    static const std::array<Prefab,7>& all() {
        static const std::array<Prefab,7> entries{{
            {"Cube",ModelType::Box,BodyShape::Box,{.75f,.18f,.10f}},
            {"Plane",ModelType::Plane,BodyShape::Plane,{.55f,.60f,.65f}},
            {"Sphere",ModelType::Sphere,BodyShape::Sphere,{.12f,.35f,.85f}},
            {"Cylinder",ModelType::Cylinder,BodyShape::Cylinder,{.16f,.60f,.28f}},
            {"Cone",ModelType::Cone,BodyShape::Cone,{.85f,.55f,.12f}},
            {"Capsule",ModelType::Capsule,BodyShape::Capsule,{.55f,.22f,.75f}},
            {"Torus",ModelType::Torus,BodyShape::Torus,{.12f,.65f,.65f}}
        }};
        return entries;
    }
    static const Prefab* find(std::string_view name) {
        for(const auto& entry:all()) if(name==entry.name) return &entry;
        return nullptr;
    }
};
} // namespace engine
