#pragma once
#include "Scene/Prefab.h"
#include "Rendering/SceneRenderer.h"
#include "Physics/DebugTools/MousePicker.h"
#include "Editor/PlacementCollision.h"
namespace engine {
class PrefabPlacement final {
public:
    PrefabPlacement(Scene& scene,SceneRenderer&):scene_(scene){}
    void cancel() noexcept { prefabPreview_.reset(); }
    const Object* object() const noexcept { return prefabPreview_.get(); }
    void update(PhysicsWorld& physics) {
        if(!prefabPreview_)return;
        const auto name=prefabPreview_->name;
        preview(physics,name,previewMouse_.x,previewMouse_.y,previewSize_.x,previewSize_.y);
    }
    bool preview(PhysicsWorld& physics,std::string_view name,float x,float y,int width,int height) {
        const auto* prefab=Prefab::find(name);
        glm::vec3 ray;
        if(!scene_.camera() || !prefab || !MousePicker::MakeRay((*scene_.camera()),x,y,width,height,ray)) { cancel(); return false; }
        const auto origin=(*scene_.camera()).position;
        float distance=(*scene_.camera()).farPlane;
        glm::vec3 normal{0};
        physx::PxRaycastBuffer hit;
        const bool found=physics.GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},distance,hit)&&hit.hasBlock;
        if(found){distance=hit.block.distance;normal={hit.block.normal.x,hit.block.normal.y,hit.block.normal.z};}
        if(!found) {
            // Continue placing over empty space instead of rejecting the drop.
            const float groundDistance=std::abs(ray.y)>1e-6f?-origin.y/ray.y:-1;
            distance=(groundDistance>0 && groundDistance<(*scene_.camera()).farPlane)?groundDistance:std::min(10.0f,(*scene_.camera()).farPlane*.5f);
            normal={0,1,0};
        }
        if(!prefabPreview_ || prefabPreview_->name!=name) {
            cancel();
            prefabPreview_=std::make_unique<Object>(prefab->instantiate(physics,glm::vec3{0},glm::vec3{1}));
            // Keep the preview out of simulation and ray queries, so it cannot hit itself.
            prefabPreview_->setSceneEnabled(false);
        }
        previewMouse_={x,y}; previewSize_={width,height};
        const glm::vec3 position=origin+ray*distance;
        moveTo(position);
        float minimum=std::numeric_limits<float>::max();
        prefabPreview_->forEachCollisionBody([&](const RigidBody& collider){minimum=std::min(minimum,collider.MinimumProjection(normal));});
        if(std::isfinite(minimum)&&minimum!=std::numeric_limits<float>::max())
            moveTo(position+normal*(glm::dot(position,normal)+clearance_-minimum));
        return true;
    }
    bool drop(PhysicsWorld& physics,std::string_view name,float x,float y,int width,int height) {
        if(!preview(physics,name,x,y,width,height)) return false;
        PlacementCollision::resolve(*prefabPreview_,scene_);
        prefabPreview_->setSceneEnabled(true);
        auto* object=&scene_.addObject(std::move(prefabPreview_));
        try{if(const auto* prefab=Prefab::find(name))prefab->applyPhysics(scene_,*object);}
        catch(...){scene_.destroyObject(object->id());throw;}
        scene_.selectObject(object);
        return true;
    }
private:
    static constexpr float clearance_=.01f;
    Scene& scene_;
    void moveTo(glm::vec3 position) {
        prefabPreview_->body->SetEditorPosition(position);
        if(prefabPreview_->assembly)prefabPreview_->assembly->sync();
    }
    std::unique_ptr<Object> prefabPreview_;
    glm::vec2 previewMouse_{0};glm::ivec2 previewSize_{0};
};
} // namespace engine
