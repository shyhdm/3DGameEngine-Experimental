#pragma once
#include "Rendering/Material.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace engine::particles {
struct Wetting {
    // Water on untreated surfaces varies with finish. These are editable
    // starting points, not measured material constants.
    static float value(const MaterialSettings& material){
        if(std::isfinite(material.wettability)&&material.wettability>=0)
            return std::min(material.wettability,1.f);
        std::string_view id=material.id;
        if(id.starts_with("material.glass."))return .9330127f;
        if(id.starts_with("material.metal."))return .7113091f;
        if(id=="material.wood"||id.starts_with("material.wood."))return .2886909f;
        if(id=="material.stone"||id.starts_with("material.stone.")||
           id.starts_with("material.marble.")||id=="material.museum.polished_stone")return .5435779f;
        return .5f;
    }
    // One scalar controls the equilibrium Young term cos(theta) = 2w - 1.
    template<class BodyObject>
    static float coefficient(const BodyObject& o,size_t node=size_t(-1)){
        if(!o.meshRenderer)return -1.f;
        const auto& mesh=*o.meshRenderer;
        if(mesh.importedModel)for(size_t i=0;i<mesh.materialSlots.size()&&i<mesh.importedModel->parts.size();++i){
            if(node==size_t(-1)||mesh.importedModel->parts[i].node==node)
                return value(mesh.materialSlots[i].material);
        }
        return value(mesh.material);
    }
};
}
