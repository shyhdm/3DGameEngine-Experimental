#pragma once
#include "Rendering/Models/ModelImporter.h"
#include <optional>
namespace engine {
// Authored road metadata opts this asset into scale-aware UVs and fixed-width borders.
struct RoadModel {
    float length=0,width=0,thickness=0,tile=0;
    static std::optional<RoadModel> read(const ModelData* model) {
        if(!model||model->nodes.size()!=1||model->parts.size()!=3)return {};
        const auto& extras=model->nodes.front().extras;
        if(!extras.contains("engine_road"))return {};
        const auto& j=extras.at("engine_road");
        if(j.at("version").get<int>()!=1)throw std::runtime_error("Unsupported road metadata");
        RoadModel road{j.at("length"),j.at("width"),j.at("thickness"),j.at("tile_m")};
        for(float v:{road.length,road.width,road.thickness,road.tile})if(!std::isfinite(v)||v<=0)throw std::runtime_error("Invalid road dimensions");
        return road;
    }
    std::shared_ptr<const ModelData> scaled(const ModelData& source,glm::vec3 scale)const {
        if(glm::any(glm::lessThanEqual(scale,glm::vec3(0))))throw std::invalid_argument("Road scale must be positive");
        auto result=std::make_shared<ModelData>(source);
        result->vertices.clear();result->indices.clear();
        auto node=std::make_shared<ModelData>();
        const auto append=[](ModelData& target,const ModelData& mesh){
            const auto base=static_cast<std::uint32_t>(target.vertices.size());
            target.vertices.insert(target.vertices.end(),mesh.vertices.begin(),mesh.vertices.end());
            for(auto index:mesh.indices)target.indices.push_back(base+index);
        };
        for(std::size_t i=0;i<source.parts.size();++i){
            auto mesh=std::make_shared<ModelData>(*source.parts[i].mesh);
            for(auto& v:mesh->vertices){
                if(i==0)v.texCoord*=glm::vec2(scale.x,scale.z);
                else {const float center=(i==1?-.5f:.5f)*width;v.position.z=center+(v.position.z-center)/scale.z;}
            }
            result->parts[i].mesh=mesh;append(*result,*mesh);append(*node,*mesh);
        }
        result->nodes.front().mesh=std::move(node);
        return result;
    }
};
} // namespace engine
