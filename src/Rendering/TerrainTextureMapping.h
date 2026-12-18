#pragma once
#include <glm/glm.hpp>

namespace engine {
// Terrain patch UVs are also used for height, POM and shadow lookup.
inline glm::vec2 terrainTextureCoordinate(const glm::vec3& local) {return {local.x/200.f+.5f,.5f-local.z/200.f};}
// Ground uses scaled local metres. Retain the original grid origin so even
// fractional multipliers in older scenes start at the same point in a tile.
inline glm::vec2 groundTextureCoordinate(const glm::vec3& local,float repeatMeters) {
    if(!(repeatMeters>0))return terrainTextureCoordinate(local);
    return (glm::vec2(local.x,-local.z)+glm::vec2(100.f))/repeatMeters;
}
inline glm::mat4 terrainTextureScale(const glm::mat4& matrix) {glm::mat4 result(1);for(int axis=0;axis<3;++axis)result[axis][axis]=glm::length(glm::vec3(matrix[axis]));return result;}
// Plain preview floors use normalized UVs: a two-metre repeat matches the
// Ground checker texture at its default multiplier.
inline glm::vec2 terrainPlaneTiling(glm::vec2 size) {return size/2.f;}
}
