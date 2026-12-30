#pragma once
#include "Scene/Scene.h"

namespace engine {
// A frame-local view. A prefab part shares its owner's storage but must never
// inherit its parent's controls. Rebuild on selection or representation changes.
struct InspectorTarget {
    Scene& scene;
    Object& owner;
    const Object::Id ownerId;
    const std::uint64_t objectRevision,selectionRevision;
    const std::size_t node;
    PrefabAssembly::Part* const part;
    const bool group;
    const bool surface;
    const bool batch;
    const bool extension;
    RigidBody* const rigid;
    SoftBody* const soft;

    InspectorTarget(Scene& s,Object& o)
        :scene(s),owner(o),ownerId(o.id()),objectRevision(s.objectRevision()),
         selectionRevision(s.selectionRevision()),node(s.selectedNode()),
         part(o.assembly&&node<o.assembly->parts().size()?&o.assembly->parts()[node]:nullptr),
         group(!part&&o.isGroup()),surface(!part&&o.hasSurface()),
         batch(!part&&o.batchGenerator.has_value()),extension(!part&&o.hasTypeDefinition()),
         rigid(part?(part->soft?nullptr:part->body.get()):(group?nullptr:o.body.get())),
         soft(part?(part->soft?part->softCache.get():nullptr):(group?nullptr:o.softBody.get())){
        if(part)o.assembly->sync();
    }

    // Assembly rebuilds can replace every part body without changing the
    // object ID, selection or part count. Resolve through the scene first.
    bool current()const{
        if(scene.objectRevision()!=objectRevision||scene.selectionRevision()!=selectionRevision||
           scene.selectedNode()!=node)return false;
        auto* live=scene.findObject(ownerId);
        if(!live||live!=scene.selectedObject())return false;
        const auto* p=live->assembly&&node<live->assembly->parts().size()?&live->assembly->parts()[node]:nullptr;
        if(p!=part)return false;
        const auto* body=p?(p->soft?nullptr:p->body.get()):(group?nullptr:live->body.get());
        const auto* deformable=p?(p->soft?p->softCache.get():nullptr):live->softBody.get();
        return body==rigid&&deformable==soft;
    }

    bool attached()const{return part||owner.parentId();}
    bool physics()const{return group||rigid||soft;}
    bool generator()const{return batch||extension;}
    bool light()const{return !part&&(owner.light||owner.pointLight||owner.spotLight);}
    bool camera()const{return !part&&bool(owner.camera);}
    bool player()const{return !part&&bool(owner.player);}
    bool mesh()const{return bool(owner.meshRenderer);}
    bool pbr()const{return scene.renderSettings().lightingModel==LightingModel::CookTorranceGGX;}
    bool plainTransform()const{
        return !physics()&&!surface&&!generator()&&!player()&&!camera()&&(!light()||mesh());
    }
    bool collision()const{
        return rigid&&(part||!mesh()||(!owner.meshRenderer->groundSlab&&!owner.meshRenderer->terrainEnabled));
    }
    std::string& name()const{return part?part->name:owner.name;}
};
} // namespace engine
