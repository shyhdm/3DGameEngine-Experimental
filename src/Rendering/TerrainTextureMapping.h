#pragma once
#include <glm/glm.hpp>

namespace engine {
inline glm::vec2 terrainTextureCoordinate(const glm::vec3& local) {return {local.x/200.f+.5f,.5f-local.z/200.f};}
inline glm::mat4 terrainTextureScale(const glm::mat4& matrix) {glm::mat4 result(1);for(int axis=0;axis<3;++axis)result[axis][axis]=glm::length(glm::vec3(matrix[axis]));return result;}
// Plain preview floors use normalized UVs: a two-metre repeat matches the
// Ground prefab's authored tiling={100,100} on its 200-metre UV domain.
inline glm::vec2 terrainPlaneTiling(glm::vec2 size) {return size/2.f;}
}
