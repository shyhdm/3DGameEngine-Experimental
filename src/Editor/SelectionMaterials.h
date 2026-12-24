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
    // A group has no separate material. Resolve the current instance slots again
    // after every edit, undo, detach or change of the selected hierarchy.
    static std::vector<Target> sharedChildren(Scene& scene,Object& parent) {
        std::vector<Target> slots;
        if(!parent.hasChildren())return slots;
        const auto append=[&](Target t){
            if(!slots.empty()){
                const auto& first=slots.front();
                if(*first.material!=*t.material||*first.color!=*t.color||*first.surface!=*t.surface)return false;
            }
            slots.push_back(t);
            return true;
        };
        const auto collect=[&](Object& o){
            if(!o.meshRenderer)return true;
            auto& mesh=*o.meshRenderer;
            if(mesh.importedModel&&!mesh.importedModel->parts.empty()){
                const auto& parts=mesh.importedModel->parts;
                if(mesh.materialSlots.size()!=parts.size())return false;
                for(std::size_t i=0;i<parts.size();++i){
                    auto& slot=mesh.materialSlots[i];
                    if(!append({&o,&slot.material,&slot.color,&slot.surface,&parts[i]}))return false;
                }
                return true;
            }
            return append({&o,&mesh.material,&mesh.color,&mesh.surface});
        };
        // Assembly parts live on the owner. Its overall tint is independent.
        if(parent.assembly&&!collect(parent))return {};
        for(auto* child:scene.descendants(parent.id()))if(!collect(*child))return {};
        return slots;
    }
    template<class Draw> static void editShared(const std::vector<Target>& slots,Draw draw){
        if(slots.empty())return;
        const auto& first=slots.front();
        const MaterialSlot before{*first.material,*first.color,*first.surface};
        auto draft=before;
        draw(draft);
        // Exact equality was checked above, so the full slot can be copied,
        // including texture mappings and fields introduced by future shaders.
        if(draft!=before)apply(slots,before,draft,true);
    }
    static void apply(const std::vector<Target>& targets,const MaterialSlot& before,const MaterialSlot& after,bool preset=false) {
        for(const auto& target:targets) {
            EditorHistory::touch(target.object);
            if(preset){*target.material=after.material;*target.color=after.color;*target.surface=after.surface;continue;}
            const auto patch=[&](auto member){if(before.material.*member!=after.material.*member)target.material->*member=after.material.*member;};
            std::apply([&](auto... member){(patch(member),...);},std::tuple{
                &MaterialSettings::wettability,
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
