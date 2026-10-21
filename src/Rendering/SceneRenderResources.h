#pragma once
#include <filesystem>
#include <memory>

namespace engine {
class Shader;
class TerrainSurfaceGpu;
class RayReflections;
class EnvironmentLighting;
class SkyboxRenderer;
// One pool per window/context. Scene geometry and histories are cleared on handoff.
struct SceneRenderResources {
    std::filesystem::path lightingPath, rayTracingPath, environmentPath;
    std::shared_ptr<TerrainSurfaceGpu> terrainSurfaces;
    std::shared_ptr<Shader> lighting;
    std::shared_ptr<RayReflections> rayTracing;
    std::shared_ptr<EnvironmentLighting> environment;
    std::shared_ptr<SkyboxRenderer> skybox;
};
}
