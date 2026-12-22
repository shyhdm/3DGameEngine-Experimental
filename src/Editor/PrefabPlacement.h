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
        const auto name=prefabPreview_->specialBox?prefabPreview_->specialType:prefabPreview_->name;
        preview(physics,name,previewMouse_.x,previewMouse_.y,previewSize_.x,previewSize_.y);
    }
    bool preview(PhysicsWorld& physics,std::string_view name,float x,float y,int width,int height) {
        const auto* prefab=Prefab::find(name);
        const auto* generator=name.starts_with("particles.")?scene_.specialObjectType(name):nullptr;
        glm::vec3 ray;
        if(!scene_.camera() || (!prefab&&!generator) || !MousePicker::MakeRay((*scene_.camera()),x,y,width,height,ray)) { cancel(); return false; }
        const auto origin=(*scene_.camera()).position;
        float distance=(*scene_.camera()).farPlane;
        glm::vec3 normal{0};
        physx::PxRaycastBuffer hit;
        bool found=physics.GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},distance,hit)&&hit.hasBlock;
        if(found){distance=hit.block.distance;normal={hit.block.normal.x,hit.block.normal.y,hit.block.normal.z};}
        // Match editor picking, including soft nodes of assemblies. Raycast
        // against the deformed surface before choosing the fallback plane.
        bool softHit=false;
        for(const auto& object:scene_.objects()){
            if(object->surfaceBody&&object->surfaceBody->raycast(origin,ray,distance,normal))softHit=true;
            object->forEachSoftBody([&](const SoftBody& body){
                if(body.Raycast(origin,ray,distance,&normal))softHit=true;
            });
        }
        if(softHit){
            found=true;
            if(glm::dot(normal,ray)>0)normal=-normal;
            if(prefab&&prefab->cloth&&ray.y<-.001f)normal={0,1,0};
        }
        if(!found) {
            // Continue placing over empty space instead of rejecting the drop.
            const float groundDistance=std::abs(ray.y)>1e-6f?-origin.y/ray.y:-1;
            distance=(groundDistance>0 && groundDistance<(*scene_.camera()).farPlane)?groundDistance:std::min(10.0f,(*scene_.camera()).farPlane*.5f);
            normal={0,1,0};
        }
        if(generator){
            if(!prefabPreview_||prefabPreview_->specialType!=name){
                prefabPreview_=generator->create(scene_,origin);
                prefabPreview_->specialType=generator->id;
            }
            previewMouse_={x,y};previewSize_={width,height};
            auto tr=prefabPreview_->transform();
            tr.position=origin+ray*distance+normal*(.5f*glm::dot(glm::abs(normal),tr.scale)+.01f);
            prefabPreview_->setTransform(tr);
            return true;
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
            moveTo(position+normal*(glm::dot(position,normal)+(prefab->cloth?.045f:clearance_)-minimum));
        clearSoftBounds(*prefab);
        return true;
    }
    bool drop(PhysicsWorld& physics,std::string_view name,float x,float y,int width,int height) {
        if(!preview(physics,name,x,y,width,height)) return false;
        if(prefabPreview_->specialBox){
            auto& object=scene_.addObject(std::move(prefabPreview_));
            scene_.selectObject(&object);return true;
        }
        // Resolve against both sets again if a rigid obstruction shifts the ghost.
        for(int pass=0;pass<4;++pass){
            PlacementCollision::resolve(*prefabPreview_,scene_);
            if(!clearSoftBounds(*Prefab::find(name)))break;
            if(pass==3)return false;
        }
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
    // The thin proxy is discarded on drop. Reserve contact clearance for
    // the actual sheet, also when only its corner overlaps another soft body.
    bool clearSoftBounds(const Prefab& prefab){
        float lift=0;
        prefabPreview_->forEachCollisionBody([&](const RigidBody& part){
            const auto box=part.GetActor()->getWorldBounds(1.f);
            if(!box.isValid()||box.isEmpty())return;
            const auto& a=box.minimum;const auto& b=box.maximum;
            auto avoid=[&](const auto& bounds,float gap){
                const auto& [lo,hi]=bounds;
                if(b.x<=lo.x||b.z<=lo.z||a.x>=hi.x||a.z>=hi.z||
                   b.y+gap<=lo.y||a.y>=hi.y+gap)return;
                lift=std::max(lift,hi.y+gap-a.y);
            };
            for(const auto& other:scene_.objects()){
                if(other->surfaceBody)avoid(other->surfaceBody->placementBounds(),
                    (prefab.cloth?.039f:clearance_)+(other->surfaceBody->cloth()?.039f:.018f));
                other->forEachSoftBody([&](const SoftBody& soft){
                    avoid(soft.GetBounds(),prefab.cloth?.06f:.025f);
                });
            }
        });
        if(lift<.00001f)return false;
        auto p=prefabPreview_->body->GetActor()->getGlobalPose().p;
        moveTo({p.x,p.y+lift,p.z});
        return true;
    }
    void moveTo(glm::vec3 position) {
        prefabPreview_->body->SetEditorPosition(position);
        if(prefabPreview_->assembly)prefabPreview_->assembly->sync();
    }
    std::unique_ptr<Object> prefabPreview_;
    glm::vec2 previewMouse_{0};glm::ivec2 previewSize_{0};
};
} // namespace engine
