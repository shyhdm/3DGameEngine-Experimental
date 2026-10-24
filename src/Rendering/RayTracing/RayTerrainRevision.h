#pragma once
#include "Rendering/Mesh.h"
namespace engine {
// GPU terrain evaluates positions, normals, color and UVs in RaySkinning.
// Callback/edge/morph changes alter the pose, not its shared index topology.
inline std::uint64_t rayTerrainTopologyRevision(const Mesh& mesh) {
    const auto* draw=mesh.terrainDraw();
    if(!draw||!draw->topology)return mesh.geometryRevision();
    const auto topology=draw->topology->geometryRevision();
    // Resource identity also protects a retired Mesh address reused by another patch.
    return topology^(draw->resource+0x9e3779b97f4a7c15ull+(topology<<6)+(topology>>2));
}
inline std::uint64_t rayTerrainPoseRevision(const Mesh& mesh) {
    const auto geometry=mesh.geometryRevision(),pose=mesh.poseRevision();
    return geometry^(pose+0x9e3779b97f4a7c15ull+(geometry<<6)+(geometry>>2));
}
} // namespace engine
