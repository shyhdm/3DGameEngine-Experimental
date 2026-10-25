#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include <tuple>
namespace engine {
class SelectionMaterials final {
public:
    struct Target {
        Object* object;
        MaterialSettings* material;
        glm::vec3* color;
        glm::vec2* surface;
        const ImportedPart* original=nullptr;
    };
    static std::vector<Target> targets(Scene& scene) {
        std::vector<Target> result;
        for(const auto item:scene.selectionItems()) {
            auto* object=scene.findObject(item.id);
            if(!object||!object->meshRenderer)return {};
            auto& mesh=*object->meshRenderer;
            if(mesh.importedModel&&!mesh.importedModel->parts.empty()) {
                std::size_t index=0,count=0;
                if(item.node!=Scene::noNode&&(!object->assembly||item.node>=object->assembly->parts().size()))return {};
                for(std::size_t i=0;i<mesh.importedModel->parts.size();++i) {
                    if(item.node!=Scene::noNode&&mesh.importedModel->parts[i].node!=object->assembly->parts()[item.node].node)continue;
                    index=i;++count;
                }
                if(count!=1||index>=mesh.materialSlots.size())return {};
                auto& slot=mesh.materialSlots[index];
                result.push_back({object,&slot.material,&slot.color,&slot.surface,&mesh.importedModel->parts[index]});
            } else {
                if(item.node!=Scene::noNode||mesh.materialSlots.size()>1)return {};
                result.push_back({object,&mesh.material,&mesh.color,&mesh.surface});
            }
        }
        return result;
    }
    static void apply(const std::vector<Target>& targets,const MaterialSlot& before,const MaterialSlot& after,bool preset=false) {
        for(const auto& target:targets) {
            EditorHistory::touch(target.object);
            if(preset){*target.material=after.material;*target.color=after.color;*target.surface=after.surface;continue;}
            const auto patch=[&](auto member){if(before.material.*member!=after.material.*member)target.material->*member=after.material.*member;};
            std::apply([&](auto... member){(patch(member),...);},std::tuple{
                &MaterialSettings::normalScale,
                &MaterialSettings::aoStrength,
                &MaterialSettings::emissiveColor,
                &MaterialSettings::emissiveStrength,
                &MaterialSettings::metallic,
                &MaterialSettings::roughness,
                &MaterialSettings::tiling,
                &MaterialSettings::ambient,
                &MaterialSettings::diffuse,
                &MaterialSettings::clearcoat,
                &MaterialSettings::clearcoatRoughness,
                &MaterialSettings::clearcoatNormalScale,
                &MaterialSettings::alphaMode,
                &MaterialSettings::opacity,
                &MaterialSettings::alphaCutoff,
                &MaterialSettings::unlit,
                &MaterialSettings::doubleSided,
                &MaterialSettings::sheenColor,
                &MaterialSettings::specularColor,
                &MaterialSettings::attenuationColor,
                &MaterialSettings::diffuseTransmissionColor,
                &MaterialSettings::sheenRoughness,
                &MaterialSettings::specularFactor,
                &MaterialSettings::anisotropy,
                &MaterialSettings::anisotropyRotation,
                &MaterialSettings::iridescence,
                &MaterialSettings::iridescenceIor,
                &MaterialSettings::iridescenceThicknessMin,
                &MaterialSettings::iridescenceThicknessMax,
                &MaterialSettings::transmission,
                &MaterialSettings::ior,
                &MaterialSettings::thickness,
                &MaterialSettings::attenuationDistance,
                &MaterialSettings::dispersion,
                &MaterialSettings::diffuseTransmission,
                &MaterialSettings::retroreflection,
                &MaterialSettings::volumeScatter,
                &MaterialSettings::scatterAnisotropy,
                &MaterialSettings::multiscatterColor
            });
            if(before.color!=after.color)*target.color=after.color;
            if(before.surface.x!=after.surface.x)target.surface->x=after.surface.x;
            if(before.surface.y!=after.surface.y)target.surface->y=after.surface.y;
        }
    }
};
}
