#pragma once
#include "Scene/Prefab.h"
#include "Rendering/SceneRenderer.h"
#include "Physics/MousePicker.h"
namespace engine {
class PrefabPlacement final {
public:
    PrefabPlacement(Scene& scene,SceneRenderer& renderer):scene_(scene),renderer_(renderer){}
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
        bool found=false;
        for(const auto& object:scene_.objects()) if(object->meshRenderer)
            found=renderer_.objectMesh(*object).raycast(SceneRenderer::objectMatrix(*object),origin,ray,distance,normal)||found;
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
            prefabPreview_->body->SetSceneEnabled(false);
        }
        previewMouse_={x,y}; previewSize_={width,height};
        const glm::vec3 position=origin+ray*distance;
        auto& body=*prefabPreview_->body;
        body.SetEditorPosition(position);
        // Use the preview's visible mesh support point, not its collision bounds.
        const auto matrix=SceneRenderer::objectMatrix(*prefabPreview_);
        float lowest=std::numeric_limits<float>::max();
        for(const auto& vertex:renderer_.objectMesh(*prefabPreview_).vertices())
            lowest=std::min(lowest,glm::dot(glm::vec3(matrix*glm::vec4(vertex.position,1))-position,normal));
        body.SetEditorPosition(position+normal*(.005f-lowest));
        return true;
    }
    bool drop(PhysicsWorld& physics,std::string_view name,float x,float y,int width,int height) {
        if(!preview(physics,name,x,y,width,height)) return false;
        // Resolve only the detached preview before enabling physical contacts.
        auto& body=*prefabPreview_->body;
        const auto initial=body.GetPosition();
        bool clear=false,needsLift=false;
        for(int attempt=0;attempt<24 && !needsLift;++attempt) {
            clear=true;
            for(const auto& owned:scene_.objects()) {
                const auto& existing=*owned;
                if(!existing.body)continue;
                glm::vec3 correction{0};
                if(!body.PlacementSeparation(*existing.body,correction)) continue;
                clear=false;
                const auto next=body.GetPosition()+correction;
                if(!std::isfinite(next.x) || !std::isfinite(next.y) || !std::isfinite(next.z) || glm::length(next-initial)>1.0f) { needsLift=true; break; }
                body.SetEditorPosition(next);
            }
            if(clear) break;
        }
        if(!clear) {
            // A crowded corner may not converge. Lift above the overlapping column
            // rather than rejecting placement or moving any existing object.
            body.SetEditorPosition(initial);
            const auto bounds=body.GetActor()->getWorldBounds(1.0f);
            float lift=0;
            for(const auto& owned:scene_.objects()) {
                const auto& existing=*owned;
                if(!existing.body)continue;
                const auto other=existing.body->GetActor()->getWorldBounds(1.0f);
                if(bounds.maximum.x<other.minimum.x || bounds.minimum.x>other.maximum.x ||
                   bounds.maximum.z<other.minimum.z || bounds.minimum.z>other.maximum.z) continue;
                lift=std::max(lift,other.maximum.y-bounds.minimum.y+.01f);
            }
            body.SetEditorPosition(initial+glm::vec3{0,lift,0});
        }
        body.SetSceneEnabled(true);
        auto* object=&scene_.addObject(std::move(prefabPreview_));
        scene_.selectObject(object);
        return true;
    }
private:
    Scene& scene_;SceneRenderer& renderer_;
    std::unique_ptr<Object> prefabPreview_;
    glm::vec2 previewMouse_{0};glm::ivec2 previewSize_{0};
};
} // namespace engine
