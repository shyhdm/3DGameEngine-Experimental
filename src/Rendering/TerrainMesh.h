#pragma once
#include "Scene/TerrainData.h"
#include "Rendering/Mesh.h"

namespace engine {
inline glm::vec2 terrainTextureCoordinate(const glm::vec3& local) {return {local.x/200.f+.5f,.5f-local.z/200.f};}
inline glm::mat4 terrainTextureScale(const glm::mat4& matrix) {glm::mat4 result(1);for(int axis=0;axis<3;++axis)result[axis][axis]=glm::length(glm::vec3(matrix[axis]));return result;}
inline std::shared_ptr<Mesh> buildTerrainMesh(const TerrainData& terrain) {
    const auto positions=terrain.positions();const auto indices=terrain.indices();std::vector<Vertex> vertices(positions.size());
    for(std::size_t i=0;i<vertices.size();++i){vertices[i].position=positions[i];vertices[i].normal=glm::vec3(0);vertices[i].texCoord={positions[i].x+.5f,.5f-positions[i].z};vertices[i].color={terrain.colors[i],1};}
    for(std::size_t i=0;i<indices.size();i+=3) {
        const auto a=indices[i],b=indices[i+1],c=indices[i+2];const auto normal=glm::cross(positions[b]-positions[a],positions[c]-positions[a]);
        vertices[a].normal+=normal;vertices[b].normal+=normal;vertices[c].normal+=normal;
    }
    for(auto& vertex:vertices)vertex.normal=glm::dot(vertex.normal,vertex.normal)>1e-20f?glm::normalize(vertex.normal):glm::vec3(0,1,0);
    return std::make_shared<Mesh>(vertices,indices);
}
}
