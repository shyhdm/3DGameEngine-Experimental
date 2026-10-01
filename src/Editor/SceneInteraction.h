#pragma once
#include "Scene/Scene.h"
#include "Tools/TranslationGizmo.h"
#include "Physics/MousePicker.h"
namespace engine {
class SceneInteraction final {
public:
    explicit SceneInteraction(Scene& scene):scene_(scene){}
    bool active() const noexcept { return gizmo_.active(); }
    void clear() noexcept {finishMove();picker_.Clear();leftWasDown_=true;}
    void forget(const Object& object) noexcept {
        if(movingId_==object.id()||object.camera)finishMove();
        if(object.body)picker_.Forget(object.body->GetActor());
    }
    void handleInput(const Input& input,bool mouseBlocked,PhysicsWorld& physics) {
        if(!scene_.camera()) { finishMove();picker_.ReleaseDrag();return; }
        const auto& options=scene_.mouseOptions();
        picker_.Configure(options.dragStrength,options.dragDamping,options.dragForceLimit);
        gizmo_.clearHover();
        if(scene_.mouseTool()!=Scene::MouseTool::Move || !scene_.toolsVisible()) finishMove();
        const auto revision=input.focusRevision();
        const bool leftDown=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(scene_.paused()!=wasPaused_) { picker_.ReleaseDrag(); wasPaused_=scene_.paused(); }
        if(revision!=focusRevision_ || !input.focused()) {
            focusRevision_=revision;
            finishMove(); picker_.ReleaseDrag(); leftWasDown_=true;
            return;
        }
        if(mouseBlocked) {
            finishMove();
            picker_.ReleaseDrag(); leftWasDown_=true;
            return;
        }
        if(input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT)) {
            finishMove(); picker_.ReleaseDrag(); leftWasDown_=true; return;
        }
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay((*scene_.camera()),mouse.x,mouse.y,width,height,direction);
        if(scene_.mouseTool()==Scene::MouseTool::Move && scene_.toolsVisible()) {
            picker_.ReleaseDrag();
            handleMoveTool(input,valid,direction,width,height,physics);
            leftWasDown_=leftDown;
            return;
        }
        if(!leftDown || !valid) picker_.ReleaseDrag();
        if(leftDown && !leftWasDown_ && valid) {
            picker_.Begin(physics,(*scene_.camera()).position,direction);
            scene_.Scene::selectObject(nullptr);
            for(const auto& item:scene_.objects()) if(item->body&&picker_.GetSelected()==item->body->GetActor()) { scene_.Scene::selectObject(item.get()); break; }
            if(scene_.paused()) picker_.ReleaseDrag();
        }
        if(leftDown && valid) picker_.Move((*scene_.camera()).position,direction);
        leftWasDown_=leftDown;
    }
    void drawMoveGizmo() {
        if(!scene_.camera() || scene_.mouseTool()!=Scene::MouseTool::Move || !scene_.toolsVisible()) return;
        auto* object=scene_.selectedObject();
        if(!object || !object->body) return;
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        const auto shape=TranslationGizmo::layout((*scene_.camera()),object->body->GetPosition(),{width,height},dpi,moveBasis(*object));
        gizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi);
    }
private:
    Scene& scene_;
    TranslationGizmo gizmo_;
    Object::Id movingId_=0;
    MousePicker picker_;
    bool leftWasDown_=false,wasPaused_=false;
    unsigned focusRevision_=0;
    void finishMove(bool cancel=false) noexcept {
        if(!movingId_) { gizmo_.reset(); return; }
        if(auto* object=scene_.findObject(movingId_); object && object->body) {
            if(cancel) object->body->SetEditorPosition(gizmo_.original());
            object->body->EndEditorMove();
        }
        movingId_=0; gizmo_.reset();
    }
    glm::mat3 moveBasis(const Object& object) const {
        if(gizmo_.active()) return gizmo_.basis();
        if(!scene_.mouseOptions().localSpace) return glm::mat3{1};
        const auto q=object.body->GetActor()->getGlobalPose().q;
        return glm::mat3_cast(glm::quat{q.w,q.x,q.y,q.z});
    }
    void handleMoveTool(const Input& input,bool valid,glm::vec3 ray,int width,int height,PhysicsWorld& physics) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(input.keyPressed(GLFW_KEY_ESCAPE)) { finishMove(true); return; }
        if(gizmo_.active()) {
            if(!down || !valid) { finishMove(); return; }
            auto* object=scene_.findObject(movingId_);
            if(!object || !object->body) { finishMove(); return; }
            glm::vec3 position;
            if(gizmo_.move((*scene_.camera()).position,ray,position)) object->body->SetEditorPosition(position);
            return;
        }
        auto* object=scene_.selectedObject();
        const auto mouse=input.mousePosition();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        auto handle=TranslationGizmo::None;
        if(object && object->body && valid) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),object->body->GetPosition(),{width,height},dpi,moveBasis(*object));
            handle=gizmo_.hover(shape,{static_cast<float>(mouse.x),static_cast<float>(mouse.y)},dpi);
        }
        if(!down || leftWasDown_ || !valid) return;
        if(object && object->body && handle!=TranslationGizmo::None &&
           gizmo_.begin(handle,object->body->GetPosition(),(*scene_.camera()).position,ray,moveBasis(*object))) {
            movingId_=object->id(); object->body->BeginEditorMove(); return;
        }
        // Move mode selects both static and dynamic objects, without creating a physics joint.
        physx::PxRaycastBuffer hit;
        const auto origin=(*scene_.camera()).position;
        scene_.Scene::selectObject(nullptr);
        if(physics.GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},(*scene_.camera()).farPlane,hit) && hit.hasBlock)
            for(const auto& item:scene_.objects()) if(item->body&&item->body->GetActor()==hit.block.actor) { scene_.Scene::selectObject(item.get()); break; }
    }
};
} // namespace engine
