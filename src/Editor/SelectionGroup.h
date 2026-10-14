#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include <glm/gtc/quaternion.hpp>
namespace engine {
class SelectionGroup final {
public:
    static std::vector<Object*> objects(Scene& scene) {
        std::vector<Object*> result;
        for(auto id:scene.selectedIds())if(auto* object=scene.findObject(id)){
            bool inherited=false;auto parentId=object->parentId();
            for(std::size_t n=0;parentId&&n<scene.objectCount();++n){if(scene.isSelected(parentId)){inherited=true;break;}auto* parent=scene.findObject(parentId);if(!parent)break;parentId=parent->parentId();}
            if(!inherited)result.push_back(object);
        }
        return result;
    }
    static glm::vec3 center(const std::vector<Object*>& objects){glm::vec3 p(0);for(auto* o:objects)p+=o->transform().position;return objects.empty()?p:p/float(objects.size());}
    static glm::quat basis(Scene& scene){auto* o=scene.selectedObject();return scene.mouseOptions().localSpace&&o?glm::quat(glm::radians(o->transform().rotationDegrees)):glm::quat(1,0,0,0);}
    struct Target {Scene::SelectionItem item;Transform before;};
    static Transform pose(const Object& object,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()){auto p=object.assembly->parts()[node].body->GetProperties();return {p.position,p.rotationDegrees,p.scale};}
        return object.transform();
    }
    static void apply(Object& object,std::size_t node,const Transform& value) {
        if(object.assembly&&node<object.assembly->parts().size()){auto& body=*object.assembly->parts()[node].body;if(value.scale!=body.GetProperties().scale)body.SetScale(value.scale);body.SetPose(value.position,value.rotationDegrees);}
        else object.setTransform(value);
    }
    static bool editable(Scene& scene) {
        for(auto item:scene.selectionItems())if(auto* object=scene.findObject(item.id);!object||object->multiSelectionDisabled())return false;
        return !scene.selectionItems().empty();
    }
    static std::vector<Target> targets(Scene& scene) {
        std::vector<Target> result;
        for(auto item:scene.selectionItems())if(auto* object=scene.findObject(item.id)){
            bool inherited=false;auto parentId=object->parentId();
            for(std::size_t n=0;parentId&&n<scene.objectCount();++n){if(scene.isSelectionItem(parentId)){inherited=true;break;}auto* parent=scene.findObject(parentId);if(!parent)break;parentId=parent->parentId();}
            if(!inherited)result.push_back({item,pose(*object,item.node)});
        }
        return result;
    }
    static glm::vec3 pivot(const std::vector<Target>& targets){glm::vec3 p(0);for(const auto& t:targets)p+=t.before.position;return targets.empty()?p:p/float(targets.size());}
    static void applyDelta(Scene& scene,const std::vector<Target>& targets,glm::vec3 pivot,glm::vec3 translation,glm::quat rotation,glm::vec3 factor,bool local) {
        for(const auto& target:targets)if(auto* object=scene.findObject(target.item.id)) {
            auto next=target.before;const auto orientation=glm::quat(glm::radians(next.rotationDegrees));auto scaleFactor=factor;
            if(object->meshRenderer&&object->meshRenderer->groundSlab)scaleFactor.y=1;
            if(local){next.position+=orientation*translation;if(rotation!=glm::quat(1,0,0,0))next.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(orientation*rotation)));}
            else {next.position=(rotation==glm::quat(1,0,0,0)&&scaleFactor==glm::vec3(1))?next.position+translation:pivot+translation+rotation*(scaleFactor*(next.position-pivot));if(rotation!=glm::quat(1,0,0,0))next.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(rotation*orientation)));}
            if(!local&&(scaleFactor.x!=scaleFactor.y||scaleFactor.y!=scaleFactor.z)){const auto axes=glm::mat3_cast(orientation);scaleFactor={glm::length(scaleFactor*axes[0])/glm::length(axes[0]),glm::length(scaleFactor*axes[1])/glm::length(axes[1]),glm::length(scaleFactor*axes[2])/glm::length(axes[2])};}
            if(scaleFactor!=glm::vec3(1))next.scale=glm::clamp(next.scale*scaleFactor,glm::vec3(.001f),glm::vec3(10000));apply(*object,target.item.node,next);
        }
    }
    static void transform(Scene& scene,glm::vec3 translation,glm::quat rotation,glm::vec3 factor) {
        if(!editable(scene))return;const auto before=targets(scene);
        for(const auto& target:before)if(auto* object=scene.findObject(target.item.id)){EditorHistory::touch(object);for(auto* child:scene.descendants(object->id()))EditorHistory::touch(child);}
        try {applyDelta(scene,before,pivot(before),translation,rotation,factor,scene.mouseOptions().localSpace);}
        catch(...){for(const auto& target:before)if(auto* object=scene.findObject(target.item.id))try{apply(*object,target.item.node,target.before);}catch(...){}throw;}
    }
    static void setStatic(Scene& scene,bool value) {
        for(auto id:scene.selectedIds())if(auto* object=scene.findObject(id);!object||object->multiSelectionDisabled())return;
        for(auto item:scene.selectionItems())if(item.node!=Scene::noNode&&!scene.isSelectionItem(item.id))if(auto* object=scene.findObject(item.id);object&&object->assembly&&item.node<object->assembly->parts().size()){EditorHistory::touch(object);object->assembly->setNodeStatic(item.node,value);}
        std::vector<Object*> targets;for(auto* object:objects(scene))if(scene.isSelectionItem(object->id()))targets.push_back(object);const auto roots=targets;
        for(auto* root:roots)for(auto* child:scene.descendants(root->id()))targets.push_back(child);
        for(auto* o:targets)if(o->body&&!(o->meshRenderer&&o->meshRenderer->groundSlab)) {
            EditorHistory::touch(o);if(o->assembly)o->assembly->setStatic(value);else o->body->SetStatic(value);
        }
    }
};
}
