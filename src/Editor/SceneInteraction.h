#pragma once
#include "Scene/Scene.h"
#include "Editor/SceneObjectGizmos.h"
#include "Tools/TranslationGizmo.h"
#include "Tools/RotationScaleGizmo.h"
#include "Physics/MousePicker.h"
namespace engine {
class SceneInteraction final {
public:
    explicit SceneInteraction(Scene& scene):scene_(scene){}
    bool active() const noexcept { return gizmo_.active()||transformGizmo_.active(); }
    void clear() noexcept {finishMove();picker_.Clear();leftWasDown_=true;}
    void forget(const Object& object) noexcept {
        if(movingId_==object.id()||object.camera)finishMove();
        if(object.body)picker_.Forget(object.body->GetActor());
        if(object.assembly)for(const auto& part:object.assembly->parts())picker_.Forget(part.body->GetActor());
    }
    void handleInput(const Input& input,bool mouseBlocked,PhysicsWorld& physics) {
        if(!scene_.camera()) { finishMove();picker_.ReleaseDrag();return; }
        const auto& options=scene_.mouseOptions();
        picker_.Configure(options.dragStrength,options.dragDamping,options.dragForceLimit);
        gizmo_.clearHover();transformGizmo_.clearHover();
        if(scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible() || (movingId_&&scene_.mouseTool()!=activeTool_)) finishMove();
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
        if(leftDown&&!leftWasDown_&&!active()) {
            if(auto* object=SceneObjectGizmos::pick(scene_,{mouse.x,mouse.y},{width,height},ImGui::GetStyle().FontScaleDpi)) {
                picker_.ReleaseDrag();scene_.selectObject(object);leftWasDown_=true;return;
            }
        }
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay((*scene_.camera()),mouse.x,mouse.y,width,height,direction);
        if(scene_.mouseTool()!=Scene::MouseTool::Drag && scene_.toolsVisible()) {
            picker_.ReleaseDrag();
            if(scene_.mouseTool()==Scene::MouseTool::Move)handleMoveTool(input,valid,direction,width,height,physics);
            else handleTransformTool(input,valid,direction,width,height,physics);
            leftWasDown_=leftDown;
            return;
        }
        if(!leftDown || !valid) picker_.ReleaseDrag();
        if(leftDown && !leftWasDown_ && valid) {
            picker_.Begin(physics,(*scene_.camera()).position,direction);
            scene_.selectActor(picker_.GetSelected());
            if(scene_.paused()) picker_.ReleaseDrag();
        }
        if(leftDown && valid) picker_.Move((*scene_.camera()).position,direction);
        leftWasDown_=leftDown;
    }
    void drawMoveGizmo() {
        if(!scene_.camera() || scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible()) return;
        auto* object=scene_.selectedObject();
        if(!object || !editable(*object) || !scalable(*object) || scene_.selectedNode()!=Scene::noNode) return;
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(scene_.mouseTool()==Scene::MouseTool::Move) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),object->transform().position,{width,height},dpi,moveBasis(*object));
            gizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi);
        } else {
            const auto shape=RotationScaleGizmo::layout(*scene_.camera(),object->transform().position,{width,height},dpi,moveBasis(*object));
            transformGizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);
        }
    }
private:
    static bool editable(const Object& object){return object.body||object.pointLight||object.spotLight;}
    bool scalable(const Object& object)const{return scene_.mouseTool()!=Scene::MouseTool::Scale||object.body;}
    static void beginMove(Object& object){if(object.body)object.body->BeginEditorMove();object.forEachCollisionBody([](RigidBody& body){body.BeginEditorMove();});}
    static void move(Object& object,glm::vec3 position){if(object.body)object.body->SetEditorPosition(position);else {auto transform=object.transform();transform.position=position;object.setTransform(transform);}}
    Scene& scene_;
    TranslationGizmo gizmo_;
    RotationScaleGizmo transformGizmo_;
    Transform originalTransform_;
    Scene::MouseTool activeTool_=Scene::MouseTool::Move;
    Object::Id movingId_=0;
    MousePicker picker_;
    bool leftWasDown_=false,wasPaused_=false;
    unsigned focusRevision_=0;
    void finishMove(bool cancel=false) noexcept {
        if(!movingId_) { gizmo_.reset();transformGizmo_.reset(); return; }
        if(auto* object=scene_.findObject(movingId_); object && editable(*object)) {
            try {if(cancel){if(transformGizmo_.active())object->setTransform(originalTransform_);else move(*object,gizmo_.original());}if(object->assembly)object->assembly->sync();}catch(...){}
            if(object->body)object->body->EndEditorMove();object->forEachCollisionBody([](RigidBody& body){body.EndEditorMove();});
        }
        movingId_=0; gizmo_.reset();transformGizmo_.reset();
    }
    glm::mat3 moveBasis(const Object& object) const {
        if(gizmo_.active()) return gizmo_.basis();
        if(transformGizmo_.active())return transformGizmo_.basis();
        if(scene_.mouseTool()!=Scene::MouseTool::Scale&&!scene_.mouseOptions().localSpace) return glm::mat3{1};
        if(!object.body)return glm::mat3_cast(glm::quat(glm::radians(object.transform().rotationDegrees)));
        const auto q=object.body->GetActor()->getGlobalPose().q;
        return glm::mat3_cast(glm::quat{q.w,q.x,q.y,q.z});
    }
    void handleTransformTool(const Input& input,bool valid,glm::vec3 ray,int width,int height,PhysicsWorld& physics) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);const auto mouse=input.mousePosition();const glm::vec2 m{mouse.x,mouse.y};
        if(input.keyPressed(GLFW_KEY_ESCAPE)){finishMove(true);return;}
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(transformGizmo_.active()) {
            auto* object=scene_.findObject(movingId_);
            if(!down||!valid||!object||!editable(*object)||scene_.selectedObject()!=object){finishMove();return;}
            glm::quat rotation;glm::vec3 factor;
            if(transformGizmo_.update(m,scene_.camera()->position,ray,rotation,factor,false,dpi)) {
                auto next=originalTransform_;
                next.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(rotation*glm::quat(glm::radians(originalTransform_.rotationDegrees)))));
                next.scale=activeTool_==Scene::MouseTool::Scale?glm::clamp(originalTransform_.scale*factor,glm::vec3(.001f),glm::vec3(10000)):object->transform().scale;
                if(activeTool_==Scene::MouseTool::Scale&&object->meshRenderer&&object->meshRenderer->groundSlab)next.scale.y=originalTransform_.scale.y;
                try{object->setTransform(next);}catch(const std::exception& e){std::fprintf(stderr,"Transform: %s\n",e.what());finishMove();}
            }
            return;
        }
        auto* object=scene_.selectedObject();int handle=-1;RotationScaleGizmo::Layout shape;
        if(object&&editable(*object)&&scalable(*object)&&scene_.selectedNode()==Scene::noNode&&valid){shape=RotationScaleGizmo::layout(*scene_.camera(),object->transform().position,{width,height},dpi,moveBasis(*object));handle=transformGizmo_.hover(shape,m,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);}
        if(!down||leftWasDown_||!valid)return;
        if(object&&editable(*object)&&scalable(*object)&&handle>=0&&transformGizmo_.begin(handle,shape,moveBasis(*object),m,scene_.camera()->position,ray,scene_.mouseTool()==Scene::MouseTool::Rotate)) {
            movingId_=object->id();activeTool_=scene_.mouseTool();originalTransform_=object->transform();
            beginMove(*object);return;
        }
        physx::PxRaycastBuffer hit;const auto origin=scene_.camera()->position;scene_.Scene::selectObject(nullptr);
        if(physics.GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},scene_.camera()->farPlane,hit)&&hit.hasBlock){scene_.selectActor(hit.block.actor);if(auto* selected=scene_.selectedObject();selected&&selected->assembly)scene_.Scene::selectObject(selected);}
    }
    void handleMoveTool(const Input& input,bool valid,glm::vec3 ray,int width,int height,PhysicsWorld& physics) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(input.keyPressed(GLFW_KEY_ESCAPE)) { finishMove(true); return; }
        if(gizmo_.active()) {
            if(!down || !valid) { finishMove(); return; }
            auto* object=scene_.findObject(movingId_);
            if(!object || !editable(*object)) { finishMove(); return; }
            glm::vec3 position;
            if(gizmo_.move((*scene_.camera()).position,ray,position)) move(*object,position);
            return;
        }
        auto* object=scene_.selectedObject();
        const auto mouse=input.mousePosition();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        auto handle=TranslationGizmo::None;
        if(object && editable(*object) && scene_.selectedNode()==Scene::noNode && valid) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),object->transform().position,{width,height},dpi,moveBasis(*object));
            handle=gizmo_.hover(shape,{static_cast<float>(mouse.x),static_cast<float>(mouse.y)},dpi);
        }
        if(!down || leftWasDown_ || !valid) return;
        if(object && editable(*object) && handle!=TranslationGizmo::None &&
           gizmo_.begin(handle,object->transform().position,(*scene_.camera()).position,ray,moveBasis(*object))) {
            movingId_=object->id();activeTool_=Scene::MouseTool::Move;beginMove(*object);return;
        }
        // Move mode selects both static and dynamic objects, without creating a physics joint.
        physx::PxRaycastBuffer hit;
        const auto origin=(*scene_.camera()).position;
        scene_.Scene::selectObject(nullptr);
        if(physics.GetScene().raycast({origin.x,origin.y,origin.z},{ray.x,ray.y,ray.z},(*scene_.camera()).farPlane,hit) && hit.hasBlock)
            scene_.selectActor(hit.block.actor);
    }
};
} // namespace engine
