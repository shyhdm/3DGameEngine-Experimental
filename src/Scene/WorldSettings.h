#pragma once
#include "Scene/Scene.h"

namespace engine {
// Session preferences shared by scenes. Evaluate after simulation and before rendering.
struct WorldSettings {
    bool autoCleanup=true;
    float minimumY=-100.f;

    void cleanup(Scene& scene) const {
        if(!autoCleanup||scene.editing()||scene.paused())return;
        if(!std::isfinite(minimumY))return;

        // Do not retain pointers across destroyObject: parents also remove their children.
        const auto* active=scene.camera();
        Object* cameraObject=nullptr;
        std::vector<Object::Id> expired;
        for(const auto& object:scene.objects()){
            if(active&&object->camera.get()==active){
                cameraObject=object.get();
                continue;
            }
            // Read simulated poses directly; avoid copying rigid properties on every frame.
            const auto position=object->body?object->body->GetPosition():
                object->softBody?object->softBody->GetPosition():object->transform().position;
            if(position.y<minimumY)expired.push_back(object->id());
        }
        // Parent deletion is recursive. Detach the live view before deleting an ancestor.
        if(cameraObject&&!expired.empty()){
            for(auto id=cameraObject->parentId();id;){
                auto* parent=scene.findObject(id);
                if(!parent)break;
                const auto it=std::find(expired.begin(),expired.end(),id);
                if(it!=expired.end()){
                    if(!scene.manipulatingObject()){
                        const auto view=*active;
                        scene.detachObject(*cameraObject);
                        *cameraObject->camera=view;
                        break;
                    }
                    // The editor forbids detachment mid-gesture. Retry on the next frame.
                    expired.erase(it);
                }
                id=parent->parentId();
            }
        }
        for(const auto id:expired)if(scene.findObject(id))scene.destroyObject(id);
    }
};
}
