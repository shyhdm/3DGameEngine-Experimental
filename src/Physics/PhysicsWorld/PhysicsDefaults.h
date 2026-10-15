#pragma once
namespace engine {
// Opengl_Physx rendering-scene defaults, shared by floors, primitives and imported bodies.
// Mass is density times collision volume unless the user explicitly overrides it.
struct PhysicsDefaults final {
    static constexpr float density=10.0f;
    static constexpr float staticFriction=0.6f;
    static constexpr float dynamicFriction=0.5f;
    static constexpr float restitution=0.15f;
    static constexpr float linearDamping=0.0f;
    static constexpr float angularDamping=0.2f;
    static constexpr float gravity=-9.81f;
    static constexpr float groundThickness=1.0f;
    static constexpr double timeStep=1.0/60.0;
};
}
