#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Editor/SceneObjectGizmos.h"
#include "Tools/TranslationGizmo.h"
#include "Tools/RotationScaleGizmo.h"
#include "Physics/MousePicker.h"
namespace engine {
class SceneInteraction final {
public:
    explicit SceneInteraction(Scene& scene):scene_(scene){}
    bool active() const noexcept { return gizmo_.active()||transformGizmo_.active()||picker_.IsDragging(); }
    void clear() noexcept {finishMove();finishDrag();picker_.Clear();leftWasDown_=true;}
    void forget(const Object& object) noexcept {
        if(movingId_==object.id()||object.camera)finishMove();
        if(dragBefore_.objects.contains(object.id()))finishDrag();
        if(object.body)picker_.Forget(object.body->GetActor());
        if(object.assembly)for(const auto& part:object.assembly->parts())picker_.Forget(part.body->GetActor());
    }
    void handleInput(const Input& input,bool mouseBlocked,PhysicsWorld& physics) {
        if(!scene_.camera()) { finishMove();finishDrag();return; }
        const auto& options=scene_.mouseOptions();
        if(options.selectParts!=selectionParts_) {
            finishMove();finishDrag();selectionParts_=options.selectParts;
            if(!selectionParts_)scene_.Scene::selectObject(wholeObject(scene_.selectedObject()));
        }
        picker_.Configure(options.dragStrength,options.dragDamping,options.dragForceLimit);
        gizmo_.clearHover();transformGizmo_.clearHover();
        if(scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible() || (movingId_&&scene_.mouseTool()!=activeTool_)) finishMove();
        const auto revision=input.focusRevision();
        const bool leftDown=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(scene_.paused()!=wasPaused_) { finishDrag(); wasPaused_=scene_.paused(); }
        if(revision!=focusRevision_ || !input.focused()) {
            focusRevision_=revision;
            finishMove(); finishDrag(); leftWasDown_=true;
            return;
        }
        if(mouseBlocked) {
            finishMove();
            finishDrag(); leftWasDown_=true;
            return;
        }
        if(input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT)) {
            finishMove(); finishDrag(); leftWasDown_=true; return;
        }
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();
        if(leftDown&&!leftWasDown_&&!active()) {
            if(auto* object=SceneObjectGizmos::pick(scene_,{mouse.x,mouse.y},{width,height},ImGui::GetStyle().FontScaleDpi)) {
                finishDrag();scene_.selectObject(options.selectParts?object:wholeObject(object));leftWasDown_=true;return;
            }
        }
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay((*scene_.camera()),mouse.x,mouse.y,width,height,direction);
        if(scene_.mouseTool()!=Scene::MouseTool::Drag) {
            finishDrag();
            if(!scene_.toolsVisible()) {
                if(leftDown&&!leftWasDown_&&valid)selectModel(direction);
            } else if(scene_.mouseTool()==Scene::MouseTool::Move)handleMoveTool(input,valid,direction,width,height);
            else handleTransformTool(input,valid,direction,width,height);
            leftWasDown_=leftDown;
            return;
        }
        if(!leftDown || !valid) finishDrag();
        if(leftDown && !leftWasDown_ && valid) {
            picker_.Begin(physics,(*scene_.camera()).position,direction,[&](const physx::PxRaycastHit& hit)->physx::PxRigidDynamic* {
                if(options.selectParts)return hit.actor->is<physx::PxRigidDynamic>();
                scene_.selectActor(hit.actor);auto* object=wholeObject(scene_.selectedObject());
                return object&&object->body?const_cast<physx::PxRigidActor*>(object->body->GetActor())->is<physx::PxRigidDynamic>():nullptr;
            });
            scene_.selectActor(picker_.GetSelected());
            if(!options.selectParts)scene_.Scene::selectObject(wholeObject(scene_.selectedObject()));
            if(picker_.IsDragging())if(auto* object=scene_.selectedObject())dragBefore_=EditorHistory::captureInteraction(scene_,*object);
            if(scene_.paused()) finishDrag();
        }
        if(leftDown && valid) picker_.Move((*scene_.camera()).position,direction);
        leftWasDown_=leftDown;
    }
    void drawMoveGizmo() {
        if(!scene_.camera() || scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible()) return;
        auto* object=scene_.selectedObject();
        if(!object || !editable(*object) || !scalable(*object)) return;
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(scene_.mouseTool()==Scene::MouseTool::Move) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),targetTransform(*object,scene_.selectedNode()).position,{width,height},dpi,moveBasis(*object));
            gizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi);
        } else {
            const auto shape=RotationScaleGizmo::layout(*scene_.camera(),targetTransform(*object,scene_.selectedNode()).position,{width,height},dpi,moveBasis(*object));
            transformGizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);
        }
    }
private:
    Object* wholeObject(Object* object) const {
        while(object&&object->parentId()){auto* parent=scene_.findObject(object->parentId());if(!parent)break;object=parent;}
        return object;
    }
    void selectModel(glm::vec3 ray) {
        float distance=scene_.camera()->farPlane;std::size_t part=Scene::noNode;
        auto* object=scene_.raycastModel(scene_.camera()->position,ray,distance,&part);
        if(!scene_.mouseOptions().selectParts)scene_.Scene::selectObject(wholeObject(object));
        else if(part!=Scene::noNode)scene_.selectNode(object,part);
        else scene_.Scene::selectObject(object);
    }
    bool hasChildren(const Object& object)const {for(const auto& child:scene_.objects())if(child->parentId()==object.id())return true;return false;}
    bool editable(const Object& object)const{return object.meshRenderer||object.body||object.pointLight||object.spotLight||hasChildren(object);}
    bool scalable(const Object& object)const{return scene_.mouseTool()!=Scene::MouseTool::Scale||object.body||object.meshRenderer||hasChildren(object);}
    static RigidBody* targetBody(const Object& object,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size())return object.assembly->parts()[node].body.get();
        return object.body.get();
    }
    static Transform targetTransform(const Object& object,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()){auto p=targetBody(object,node)->GetProperties();return {p.position,p.rotationDegrees,p.scale};}
        return object.transform();
    }
    static void applyTarget(Object& object,const Transform& value,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()) {
            auto* body=targetBody(object,node);if(value.scale!=body->GetProperties().scale)body->SetScale(value.scale);
            body->SetPose(value.position,value.rotationDegrees);
        } else object.setTransform(value);
    }
    static void beginMove(Object& object){if(object.body)object.body->BeginEditorMove();object.forEachCollisionBody([](RigidBody& body){body.BeginEditorMove();});}
    void move(Object& object,glm::vec3 position){const auto node=movingId_==object.id()?movingNode_:scene_.selectedNode();auto transform=targetTransform(object,node);transform.position=position;applyTarget(object,transform,node);}
    Scene& scene_;
    TranslationGizmo gizmo_;
    RotationScaleGizmo transformGizmo_;
    Transform originalTransform_;
    Scene::MouseTool activeTool_=Scene::MouseTool::Move;
    Object::Id movingId_=0;
    std::size_t movingNode_=Scene::noNode;bool selectionParts_=false;
    MousePicker picker_;
    EditorState::SceneData moveBefore_,dragBefore_;
    void finishDrag() noexcept {
        picker_.ReleaseDrag();
        auto before=std::move(dragBefore_);dragBefore_={};
        try{EditorHistory::finishInteraction(scene_,std::move(before));}
        catch(const std::exception& e){std::fprintf(stderr,"Drag history: %s\n",e.what());}
    }
    bool leftWasDown_=false,wasPaused_=false;
    unsigned focusRevision_=0;
    void finishMove(bool cancel=false) noexcept {
        if(!movingId_) { gizmo_.reset();transformGizmo_.reset(); return; }
        if(auto* object=scene_.findObject(movingId_); object && editable(*object)) {
            try {if(cancel){if(transformGizmo_.active())applyTarget(*object,originalTransform_,movingNode_);else move(*object,gizmo_.original());}if(object->assembly){object->assembly->sync();if(movingNode_!=Scene::noNode)object->assembly->finishPartEdit(movingNode_);}}catch(...){}
            if(object->body)object->body->EndEditorMove();object->forEachCollisionBody([](RigidBody& body){body.EndEditorMove();});
        }
        auto before=std::move(moveBefore_);moveBefore_={};
        movingId_=0;movingNode_=Scene::noNode; gizmo_.reset();transformGizmo_.reset();
        if(!cancel)try{EditorHistory::finishInteraction(scene_,std::move(before));}
        catch(const std::exception& e){std::fprintf(stderr,"Transform history: %s\n",e.what());}
    }
    glm::mat3 moveBasis(const Object& object) const {
        if(gizmo_.active()) return gizmo_.basis();
        if(transformGizmo_.active())return transformGizmo_.basis();
        if(scene_.mouseTool()!=Scene::MouseTool::Scale&&!scene_.mouseOptions().localSpace) return glm::mat3{1};
        if(auto* body=targetBody(object,scene_.selectedNode())){const auto q=body->GetActor()->getGlobalPose().q;return glm::mat3_cast(glm::quat{q.w,q.x,q.y,q.z});}
        return glm::mat3_cast(glm::quat(glm::radians(targetTransform(object,scene_.selectedNode()).rotationDegrees)));
    }
    void handleTransformTool(const Input& input,bool valid,glm::vec3 ray,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);const auto mouse=input.mousePosition();const glm::vec2 m{mouse.x,mouse.y};
        if(input.keyPressed(GLFW_KEY_ESCAPE)){finishMove(true);return;}
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(transformGizmo_.active()) {
            auto* object=scene_.findObject(movingId_);
            if(!down||!valid||!object||!editable(*object)||scene_.selectedObject()!=object||scene_.selectedNode()!=movingNode_){finishMove();return;}
            glm::quat rotation;glm::vec3 factor;
            if(transformGizmo_.update(m,scene_.camera()->position,ray,rotation,factor,false,dpi)) {
                auto next=originalTransform_;
                next.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(rotation*glm::quat(glm::radians(originalTransform_.rotationDegrees)))));
                next.scale=activeTool_==Scene::MouseTool::Scale?glm::clamp(originalTransform_.scale*factor,glm::vec3(.001f),glm::vec3(10000)):targetTransform(*object,movingNode_).scale;
                if(activeTool_==Scene::MouseTool::Scale&&object->meshRenderer&&object->meshRenderer->groundSlab)next.scale.y=originalTransform_.scale.y;
                try{applyTarget(*object,next,movingNode_);}catch(const std::exception& e){std::fprintf(stderr,"Transform: %s\n",e.what());finishMove();}
            }
            return;
        }
        auto* object=scene_.selectedObject();int handle=-1;RotationScaleGizmo::Layout shape;
        if(object&&editable(*object)&&scalable(*object)&&valid){shape=RotationScaleGizmo::layout(*scene_.camera(),targetTransform(*object,scene_.selectedNode()).position,{width,height},dpi,moveBasis(*object));handle=transformGizmo_.hover(shape,m,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);}
        if(!down||leftWasDown_||!valid)return;
        if(object&&editable(*object)&&scalable(*object)&&handle>=0&&transformGizmo_.begin(handle,shape,moveBasis(*object),m,scene_.camera()->position,ray,scene_.mouseTool()==Scene::MouseTool::Rotate)) {
            movingId_=object->id();activeTool_=scene_.mouseTool();movingNode_=scene_.selectedNode();originalTransform_=targetTransform(*object,movingNode_);
            moveBefore_=EditorHistory::captureInteraction(scene_,*object);beginMove(*object);return;
        }
        selectModel(ray);
    }
    void handleMoveTool(const Input& input,bool valid,glm::vec3 ray,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(input.keyPressed(GLFW_KEY_ESCAPE)) { finishMove(true); return; }
        if(gizmo_.active()) {
            if(!down || !valid) { finishMove(); return; }
            auto* object=scene_.findObject(movingId_);
            if(!object || !editable(*object)||scene_.selectedObject()!=object||scene_.selectedNode()!=movingNode_) { finishMove(); return; }
            glm::vec3 position;
            if(gizmo_.move((*scene_.camera()).position,ray,position)) move(*object,position);
            return;
        }
        auto* object=scene_.selectedObject();
        const auto mouse=input.mousePosition();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        auto handle=TranslationGizmo::None;
        if(object && editable(*object)  && valid) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),targetTransform(*object,scene_.selectedNode()).position,{width,height},dpi,moveBasis(*object));
            handle=gizmo_.hover(shape,{static_cast<float>(mouse.x),static_cast<float>(mouse.y)},dpi);
        }
        if(!down || leftWasDown_ || !valid) return;
        if(object && editable(*object) && handle!=TranslationGizmo::None &&
           gizmo_.begin(handle,targetTransform(*object,scene_.selectedNode()).position,(*scene_.camera()).position,ray,moveBasis(*object))) {
            movingId_=object->id();activeTool_=Scene::MouseTool::Move;movingNode_=scene_.selectedNode();moveBefore_=EditorHistory::captureInteraction(scene_,*object);beginMove(*object);return;
        }
        selectModel(ray);
    }
};
} // namespace engine
