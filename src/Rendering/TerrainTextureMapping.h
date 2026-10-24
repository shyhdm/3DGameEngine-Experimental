#pragma once
#include <glm/glm.hpp>
#include <string_view>

namespace engine {
inline glm::vec2 terrainTextureCoordinate(const glm::vec3& local) {return {local.x/200.f+.5f,.5f-local.z/200.f};}
inline glm::mat4 terrainTextureScale(const glm::mat4& matrix) {glm::mat4 result(1);for(int axis=0;axis<3;++axis)result[axis][axis]=glm::length(glm::vec3(matrix[axis]));return result;}
// Terrain UVs span 200 metres per repeat. Match the original Ground preset's
// 100 repeats, including old archives and a freshly selected checker preset.
inline glm::vec2 terrainMaterialTiling(bool ground,std::string_view materialId,glm::vec2 tiling) {
    return ground&&materialId=="material.checkerboard"?glm::vec2(100.f):tiling;
}
// Plain preview floors use 0..1 mesh UVs rather than terrain's metre UVs.
inline glm::vec2 terrainPlaneTiling(glm::vec2 size) {
    return size/200.f*terrainMaterialTiling(true,"material.checkerboard",glm::vec2(1));
}
}
