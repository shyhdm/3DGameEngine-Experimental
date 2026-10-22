#pragma once
#include "Scene/TerrainData.h"
#include <memory>
#include <array>

namespace engine {
class Mesh;class TerrainPomField;
struct TerrainDrawData {
    std::shared_ptr<const TerrainData> data;
    std::shared_ptr<const Mesh> topology;
    std::uint64_t resource=0;
    glm::mat4 world{1},texture{1};
    glm::vec4 rect{0},edges{1},bounds{-.5f,-.5f,.5f,.5f};
    glm::vec2 limit{0},morph{0};
    glm::vec3 camera{0};
    std::uint64_t parametersRevision=1;
    struct Visibility {glm::mat4 vp{0},model{0};std::uint64_t geometry=0;bool valid=false,result=false;};
    std::array<Visibility,2> visibility{};std::size_t visibilitySlot=0;
    std::shared_ptr<TerrainPomField> pomField;
};
}
