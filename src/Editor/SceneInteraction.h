#pragma once
#include "Scene/Scene.h"
#include "Editor/EditorHistory.h"
#include "Editor/SelectionGroup.h"
#include "Editor/SceneObjectGizmos.h"
#include "Tools/TranslationGizmo.h"
#include "Tools/RotationScaleGizmo.h"
#include "Physics/DebugTools/MousePicker.h"
namespace engine {
class SceneInteraction final {
public:
    explicit SceneInteraction(Scene& scene):scene_(scene){}
    bool active() const noexcept { return boxActive_||gizmo_.active()||transformGizmo_.active()||picker_.IsDragging()||softDrag_!=0; }
    void releasePhysicsDrag() noexcept { finishDrag(); }
    void clear() noexcept {boxActive_=false;finishMove();finishDrag();picker_.Clear();leftWasDown_=true;}
    void forget(const Object& object) noexcept {
        if(movingId_==object.id()||moveBefore_.objects.contains(object.id())||object.camera)finishMove();
        if(dragBefore_.objects.contains(object.id()))finishDrag();
        if(softDrag_==object.id())finishDrag();
        if(object.player)picker_.Forget(object.player->actor());
        if(object.body)picker_.Forget(object.body->GetActor());
        if(object.assembly)for(const auto& part:object.assembly->parts())picker_.Forget(part.body->GetActor());
    }
    void handleInput(const Input& input,bool mouseBlocked,PhysicsWorld& physics) {
        if(!scene_.camera()) { boxActive_=false;finishMove();finishDrag();return; }
        if(scene_.mouseTool()!=Scene::MouseTool::BoxSelect||!scene_.toolsVisible())boxActive_=false;
        if(rigidDrag_){auto* object=scene_.findObject(rigidDrag_);if(!object||object->physicsDragActor(rigidDragNode_)!=picker_.GetSelected()){finishDrag();picker_.Clear();}}
        const auto& options=scene_.mouseOptions();
        if(options.selectParts!=selectionParts_) {
            finishMove();finishDrag();selectionParts_=options.selectParts;
            if(!selectionParts_) {
                if(scene_.mouseTool()!=Scene::MouseTool::Drag){std::vector<Scene::SelectionItem> whole;for(auto item:scene_.selectionItems())if(auto* object=scene_.selectionRoot(scene_.findObject(item.id)))whole.push_back({object->id(),Scene::noNode});scene_.selectHierarchyItems(whole);}
                else scene_.Scene::selectObject(wholeObject(scene_.selectedObject()));
            }
        }
        picker_.Configure(options.dragStrength,options.dragDamping,options.dragForceLimit);
        gizmo_.clearHover();transformGizmo_.clearHover();
        if(scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible() || (movingId_&&scene_.mouseTool()!=activeTool_)) finishMove();
        const auto revision=input.focusRevision();
        const bool leftDown=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(scene_.paused()!=wasPaused_) { finishDrag(); wasPaused_=scene_.paused(); }
        if(revision!=focusRevision_ || !input.focused()) {
            focusRevision_=revision;
            boxActive_=false;finishMove(); finishDrag(); leftWasDown_=true;
            return;
        }
        if(mouseBlocked) {
            boxActive_=false;finishMove();
            finishDrag(); leftWasDown_=true;
            return;
        }
        if(input.mouseDown(GLFW_MOUSE_BUTTON_RIGHT)) {
            boxActive_=false;finishMove(); finishDrag(); leftWasDown_=true; return;
        }
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const auto mouse=input.mousePosition();
        if(scene_.mouseTool()==Scene::MouseTool::BoxSelect&&scene_.toolsVisible()){finishMove();finishDrag();handleBoxTool(input,width,height);leftWasDown_=leftDown;return;}
        if(leftDown&&!leftWasDown_&&!active()) {
            if(auto* object=SceneObjectGizmos::pick(scene_,{mouse.x,mouse.y},{width,height},ImGui::GetStyle().FontScaleDpi)) {
                finishDrag();scene_.selectObject(options.selectParts?object:wholeObject(object));scene_.markSceneSelection();leftWasDown_=true;return;
            }
        }
        glm::vec3 direction{0};
        const bool valid=MousePicker::MakeRay((*scene_.camera()),mouse.x,mouse.y,width,height,direction);
        if(scene_.mouseTool()!=Scene::MouseTool::Drag) {
            finishDrag();
            if(!scene_.toolsVisible()) {
                if(leftDown&&!leftWasDown_&&valid)selectModel(direction,&input);
            } else if(scene_.mouseTool()==Scene::MouseTool::Move)handleMoveTool(input,valid,direction,width,height);
            else handleTransformTool(input,valid,direction,width,height);
            leftWasDown_=leftDown;
            return;
        }
        if(!leftDown || !valid)finishDrag();
        if(leftDown&&!leftWasDown_&&valid)beginPointer(physics,scene_.camera()->position,direction);
        if(leftDown&&valid)movePointer(scene_.camera()->position,direction);
        leftWasDown_=leftDown;
    }
    void movePointer(glm::vec3 origin,glm::vec3 direction){
        if(draggingSurface_)draggingSurface_->moveDrag(origin,direction);
        if(draggingSoft_)draggingSoft_->MoveDrag(origin,direction);
        picker_.Move(origin,direction);
    }
    void beginPointer(PhysicsWorld& physics,glm::vec3 origin,glm::vec3 direction,Object::Id probeTarget=0){
        const auto& options=scene_.mouseOptions();
        // Source selection: a physical hit limits the ray, then test soft surfaces.
        float softDistance=100.0f;
        physx::PxRaycastBuffer physicalHit;
        SurfaceBody::Hit surfaceHit;glm::vec3 normal{};
        if(physics.GetScene().raycast({origin.x,origin.y,origin.z},{direction.x,direction.y,direction.z},softDistance,physicalHit)&&physicalHit.hasBlock)
            softDistance=physicalHit.block.distance;
        Object* hitObject=nullptr;std::size_t hitNode=Scene::noNode;
        for(const auto& object:scene_.objects()){
            if(object->surfaceBody&&object->surfaceBody->raycast(origin,direction,softDistance,normal,&surfaceHit)){
                hitObject=object.get();hitNode=Scene::noNode;
            }
            if(object->softBody&&object->softBody->Raycast(origin,direction,softDistance)){hitObject=object.get();hitNode=Scene::noNode;}
            if(object->assembly)for(std::size_t i=0;i<object->assembly->parts().size();++i){auto& p=object->assembly->parts()[i];if(p.soft&&p.softCache->Raycast(origin,direction,softDistance)){hitObject=object.get();hitNode=i;}}
        }
        if(probeTarget){
            if(!hitObject||hitObject->id()!=probeTarget||!hitObject->surfaceBody)return;
        }else if(hitObject) {
            scene_.selectHierarchyObjects({hitObject->id()},hitNode);
        } else if(physicalHit.hasBlock) {
            scene_.selectActor(physicalHit.block.actor);hitObject=scene_.selectedObject();softDistance=physicalHit.block.distance;
        } else scene_.selectObject(nullptr);
        if(hitObject&&hitObject->surfaceBody){
            if(!scene_.paused()&&surfaceHit.anchor>=0){
                if(!probeTarget)dragBefore_=EditorHistory::captureInteraction(scene_,*hitObject);
                auto surface=hitObject->surfaceBody;
                surface->beginDrag(surfaceHit,origin,direction,options.dragStrength,options.dragDamping,options.dragForceLimit);
                if(surface->dragging()){draggingSurface_=surface;softDrag_=hitObject->id();}
            }
            if(!probeTarget)scene_.markSceneSelection();
            return;
        }
        if(hitObject) {
            auto* selected=options.selectParts?hitObject:wholeObject(hitObject);
            auto* target=options.selectParts?hitObject:selected->physicsDragTarget();
            const auto node=scene_.selectedNode();
            if(!options.selectParts)scene_.Scene::selectObject(selected);
            if(!scene_.paused()) {
                dragBefore_=EditorHistory::captureInteraction(scene_,*selected);
                auto soft=target->softBody;
                if(!options.selectParts&&target->assembly)soft=target->assembly->wholeDragSoftBody();
                if(target->assembly&&node<target->assembly->parts().size()&&target->assembly->parts()[node].soft&&
                   (options.selectParts||!target->body||target->body->GetProperties().isStatic))soft=target->assembly->parts()[node].softCache;
                // Static soft bodies retain deformable surfaces. A fixed whole-object
                // anchor cannot be dragged, so pull the hit patch while keeping its pins.
                if(!soft&&hitNode!=Scene::noNode&&hitObject->assembly&&
                   (!target->body||target->body->GetProperties().isStatic))soft=hitObject->assembly->parts()[hitNode].softCache;
                if(soft) {
                    soft->BeginDrag(origin,direction,softDistance);draggingSoft_=soft;softDrag_=target->id();
                } else {
                    const auto dragNode=options.selectParts?node:Scene::noNode;
                    if(picker_.BeginAt(physics,target->physicsDragActor(dragNode),origin+direction*softDistance,softDistance)){rigidDrag_=target->id();rigidDragNode_=dragNode;}
                }
            }
        }
        scene_.markSceneSelection();
    }
    void drawMoveGizmo() {
        if(scene_.mouseTool()==Scene::MouseTool::BoxSelect) {
            if(boxActive_) {const auto offset=ImGui::GetMainViewport()->Pos;auto* draw=ImGui::GetForegroundDrawList();
                const ImVec2 low{offset.x+std::min(boxStart_.x,boxEnd_.x),offset.y+std::min(boxStart_.y,boxEnd_.y)},high{offset.x+std::max(boxStart_.x,boxEnd_.x),offset.y+std::max(boxStart_.y,boxEnd_.y)};
                draw->AddRectFilled(low,high,IM_COL32(255,255,255,35));
                }
            return;
        }
        if(!scene_.camera() || scene_.mouseTool()==Scene::MouseTool::Drag || !scene_.toolsVisible()) return;
        auto* object=scene_.selectedObject();
        if(!object || !editable(*object) || !scalable(*object)||(scene_.selectionCount()>1&&!SelectionGroup::editable(scene_))) return;
        int width=0,height=0; glfwGetWindowSize(glfwGetCurrentContext(),&width,&height);
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(scene_.mouseTool()==Scene::MouseTool::Move) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),gizmoPosition(*object),{width,height},dpi,moveBasis(*object));
            gizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi);
        } else {
            const auto shape=RotationScaleGizmo::layout(*scene_.camera(),gizmoPosition(*object),{width,height},dpi,moveBasis(*object));
            transformGizmo_.draw(shape,ImGui::GetMainViewport()->Pos,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);
        }
    }
private:
    bool boxActive_=false,boxToggle_=false,boxSingle_=false,boxAdd_=false;
    glm::vec2 boxStart_{0},boxEnd_{0};
    void handleBoxTool(const Input& input,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);const auto mouse=input.mousePosition();const glm::vec2 point{mouse.x,mouse.y};
        if(input.keyPressed(GLFW_KEY_ESCAPE)){boxActive_=false;return;}
        if(down&&!leftWasDown_) {
            boxStart_=boxEnd_=point;boxActive_=true;
            boxSingle_=input.keyDown(GLFW_KEY_LEFT_CONTROL)||input.keyDown(GLFW_KEY_RIGHT_CONTROL);
            boxToggle_=boxSingle_;
            boxAdd_=!boxToggle_&&(input.keyDown(GLFW_KEY_LEFT_SHIFT)||input.keyDown(GLFW_KEY_RIGHT_SHIFT));
        }
        if(!boxActive_)return;
        boxEnd_=point;
        if(down)return;
        boxActive_=false;std::vector<Scene::SelectionItem> hits;const bool parts=scene_.mouseOptions().selectParts;
        if(boxSingle_||glm::length(boxEnd_-boxStart_)<3.f) {
            auto* object=SceneObjectGizmos::pick(scene_,boxEnd_,{width,height},ImGui::GetStyle().FontScaleDpi);
            if(object){scene_.selectObject(object);scene_.markSceneSelection();return;}
            glm::vec3 ray;float distance=scene_.camera()->farPlane;std::size_t node=Scene::noNode;
            if(MousePicker::MakeRay(*scene_.camera(),boxEnd_.x,boxEnd_.y,width,height,ray))object=scene_.raycastModel(scene_.camera()->position,ray,distance,&node);
            if(object){if(!parts){object=scene_.selectionRoot(object);node=Scene::noNode;}if(object->multiSelectionDisabled()){scene_.selectHierarchyItems({{object->id(),node}});scene_.markSceneSelection();return;}hits.push_back({object->id(),node});}
        } else hits=scene_.boxSelectItems(glm::min(boxStart_,boxEnd_),glm::max(boxStart_,boxEnd_),{width,height},parts);
        if(boxToggle_||boxAdd_) {
            if(hits.empty())return;
            auto next=scene_.selectionItems();std::erase_if(next,[&](auto item){auto* object=scene_.findObject(item.id);return !object||object->multiSelectionDisabled();});
            if(!parts){std::vector<Scene::SelectionItem> whole;for(auto item:next)if(auto* object=scene_.selectionRoot(scene_.findObject(item.id))){Scene::SelectionItem root{object->id(),Scene::noNode};if(std::find(whole.begin(),whole.end(),root)==whole.end())whole.push_back(root);}next=std::move(whole);}
            for(auto hit:hits){auto it=std::find(next.begin(),next.end(),hit);if(it==next.end())next.push_back(hit);else if(boxToggle_)next.erase(it);}
            scene_.selectHierarchyItems(next);
        } else scene_.selectHierarchyItems(hits);
        scene_.markSceneSelection();
    }
    Object* wholeObject(Object* object) const {
        while(object&&object->parentId()){auto* parent=scene_.findObject(object->parentId());if(!parent)break;object=parent;}
        return object;
    }
    static bool selectionModifier(const Input& input){return input.keyDown(GLFW_KEY_LEFT_SHIFT)||input.keyDown(GLFW_KEY_RIGHT_SHIFT)||input.keyDown(GLFW_KEY_LEFT_CONTROL)||input.keyDown(GLFW_KEY_RIGHT_CONTROL);}
    void selectModel(glm::vec3 ray,const Input* input=nullptr) {
        float distance=scene_.camera()->farPlane;std::size_t node=Scene::noNode;auto* object=scene_.raycastModel(scene_.camera()->position,ray,distance,&node);
        if(object&&!scene_.mouseOptions().selectParts){object=wholeObject(object);node=Scene::noNode;}
        const bool ctrl=input&&(input->keyDown(GLFW_KEY_LEFT_CONTROL)||input->keyDown(GLFW_KEY_RIGHT_CONTROL));
        const bool shift=input&&(input->keyDown(GLFW_KEY_LEFT_SHIFT)||input->keyDown(GLFW_KEY_RIGHT_SHIFT));
        if((ctrl||shift)&&object&&!object->multiSelectionDisabled()){
            auto next=scene_.selectionItems();std::erase_if(next,[&](auto item){auto* current=scene_.findObject(item.id);return !current||current->multiSelectionDisabled();});
            Scene::SelectionItem hit{object->id(),node};auto it=std::find(next.begin(),next.end(),hit);if(it==next.end())next.push_back(hit);else if(ctrl)next.erase(it);
            scene_.selectHierarchyItems(next);
        } else if(object)scene_.selectHierarchyItems({{object->id(),node}});
        else if(!ctrl&&!shift)scene_.selectHierarchyItems({});
        scene_.markSceneSelection();
    }
    bool hasChildren(const Object& object)const {for(const auto& child:scene_.objects())if(child->parentId()==object.id())return true;return false;}
    bool editable(const Object& object)const{return !object.specialType.empty()||object.batchGenerator||object.meshRenderer||object.body||object.pointLight||object.spotLight||hasChildren(object);}
    bool scalable(const Object& object)const{return scene_.mouseTool()!=Scene::MouseTool::Scale||(!(object.meshRenderer&&object.meshRenderer->terrainEnabled)&&(!object.specialType.empty()||object.batchGenerator||object.body||object.meshRenderer||hasChildren(object)));}
    static RigidBody* targetBody(const Object& object,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()){const auto& part=object.assembly->parts()[node];return part.soft?nullptr:part.body.get();}
        return object.body.get();
    }
    static Transform targetTransform(const Object& object,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()){const auto& part=object.assembly->parts()[node];if(part.soft)return {part.softCache->GetPosition(),part.softCache->GetRotation(),part.softCache->GetScaleXYZ()};auto p=targetBody(object,node)->GetProperties();return {p.position,p.rotationDegrees,p.scale};}
        return object.transform();
    }
    static void applyTarget(Object& object,const Transform& value,std::size_t node) {
        if(object.assembly&&node<object.assembly->parts().size()) {
            auto& part=object.assembly->parts()[node];if(part.soft){part.softCache->SetTransform(value.position,value.rotationDegrees,value.scale);return;}
            auto* body=targetBody(object,node);if(value.scale!=body->GetProperties().scale)body->SetScale(value.scale);
            body->SetPose(value.position,value.rotationDegrees);
        } else object.setTransform(value);
    }
    void beginMove(Object& object){for(auto* child:scene_.descendants(object.id())){child->forEachSoftBody([](SoftBody& body){body.BeginEditorMove();});child->forEachCollisionBody([](RigidBody& body){body.BeginEditorMove();});}object.forEachSoftBody([](SoftBody& body){body.BeginEditorMove();});if(object.body)object.body->BeginEditorMove();object.forEachCollisionBody([](RigidBody& body){body.BeginEditorMove();});}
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
    std::vector<SelectionGroup::Target> batchBefore_;
    glm::vec3 batchPivot_{0};glm::quat batchBasis_{1,0,0,0};bool batchLocal_=false;
    std::vector<Scene::SelectionItem> batchSelection_;
    glm::vec3 gizmoPosition(const Object& object)const {
        if(!batchBefore_.empty())return activeTool_==Scene::MouseTool::Move?SelectionGroup::pivot(SelectionGroup::targets(scene_)):batchPivot_;
        return scene_.selectionCount()>1?SelectionGroup::pivot(SelectionGroup::targets(scene_)):targetTransform(object,scene_.selectedNode()).position;
    }
    glm::vec3 batchTranslation_{0};
    bool beginBatch() {
        if(scene_.selectionCount()<2)return false;
        batchBefore_=SelectionGroup::targets(scene_);batchPivot_=SelectionGroup::pivot(batchBefore_);batchBasis_=glm::quat_cast(moveBasis(*scene_.selectedObject()));batchLocal_=scene_.mouseOptions().localSpace;batchTranslation_=glm::vec3(0);batchSelection_=scene_.selectionItems();moveBefore_=EditorState::selection(scene_);
        for(auto id:scene_.selectedIds())if(auto* object=scene_.findObject(id)){
            auto capture=EditorHistory::captureInteraction(scene_,*object);moveBefore_.objects.merge(capture.objects);
            for(auto* child:scene_.descendants(id)){auto nested=EditorHistory::captureInteraction(scene_,*child);moveBefore_.objects.merge(nested.objects);}
            beginMove(*object);
        }
        for(auto& target:batchBefore_)if(auto* object=scene_.findObject(target.item.id))target.before=targetTransform(*object,target.item.node);
        return true;
    }
    void updateBatch(glm::vec3 worldTranslation,glm::quat worldRotation,glm::vec3 factor) {
        batchTranslation_=worldTranslation;
        const auto translation=batchLocal_?glm::inverse(batchBasis_)*worldTranslation:worldTranslation;
        const auto rotation=batchLocal_?glm::inverse(batchBasis_)*worldRotation*batchBasis_:worldRotation;
        SelectionGroup::applyDelta(scene_,batchBefore_,batchPivot_,translation,rotation,factor,batchLocal_);
    }
    void finishDrag() noexcept {
        if(draggingSurface_)draggingSurface_->endDrag();draggingSurface_.reset();
        if(draggingSoft_)draggingSoft_->StopDrag();draggingSoft_.reset();
        softDrag_=0;
        picker_.ReleaseDrag();rigidDrag_=0;rigidDragNode_=Scene::noNode;
        auto before=std::move(dragBefore_);dragBefore_={};
        try{EditorHistory::finishInteraction(scene_,std::move(before));}
        catch(const std::exception& e){std::fprintf(stderr,"Drag history: %s\n",e.what());}
    }
    std::shared_ptr<SurfaceBody> draggingSurface_;
    std::shared_ptr<SoftBody> draggingSoft_;
    Object::Id softDrag_=0,rigidDrag_=0;std::size_t rigidDragNode_=Scene::noNode;
    bool leftWasDown_=false,wasPaused_=false;
    unsigned focusRevision_=0;
    void finishMove(bool cancel=false) noexcept {
        if(!movingId_) { gizmo_.reset();transformGizmo_.reset(); return; }
        if(!batchBefore_.empty()) {
            for(const auto& target:batchBefore_)if(auto* object=scene_.findObject(target.item.id))try{if(cancel)SelectionGroup::apply(*object,target.item.node,target.before);if(target.item.node!=Scene::noNode&&object->assembly)object->assembly->finishPartEdit(target.item.node);}catch(...){}
            for(const auto& [id,state]:moveBefore_.objects)if(auto* object=scene_.findObject(id)){object->forEachSoftBody([](SoftBody& body){body.EndEditorMove();});if(object->body)object->body->EndEditorMove();object->forEachCollisionBody([](RigidBody& body){body.EndEditorMove();});}
            auto before=std::move(moveBefore_);moveBefore_={};batchBefore_.clear();batchSelection_.clear();movingId_=0;movingNode_=Scene::noNode;gizmo_.reset();transformGizmo_.reset();
            if(!cancel)try{EditorHistory::finishInteraction(scene_,std::move(before));}catch(const std::exception& e){std::fprintf(stderr,"Batch history: %s\n",e.what());}
            return;
        }
        if(auto* object=scene_.findObject(movingId_); object && editable(*object)) {
            try {if(cancel){if(transformGizmo_.active())applyTarget(*object,originalTransform_,movingNode_);else move(*object,gizmo_.original());}if(object->assembly){object->assembly->sync();if(movingNode_!=Scene::noNode)object->assembly->finishPartEdit(movingNode_);}}catch(...){}
            object->forEachSoftBody([](SoftBody& body){body.EndEditorMove();});if(object->body)object->body->EndEditorMove();object->forEachCollisionBody([](RigidBody& body){body.EndEditorMove();});
            for(auto* child:scene_.descendants(object->id())){if(child->softBody)child->softBody->EndEditorMove();child->forEachCollisionBody([](RigidBody& body){body.EndEditorMove();});}
        }
        auto before=std::move(moveBefore_);moveBefore_={};
        movingId_=0;movingNode_=Scene::noNode; gizmo_.reset();transformGizmo_.reset();
        if(!cancel)try{EditorHistory::finishInteraction(scene_,std::move(before));}
        catch(const std::exception& e){std::fprintf(stderr,"Transform history: %s\n",e.what());}
    }
    glm::mat3 moveBasis(const Object& object) const {
        if(gizmo_.active()) return gizmo_.basis();
        if(transformGizmo_.active())return transformGizmo_.basis();
        if(scene_.selectionCount()>1||(!scene_.mouseOptions().localSpace&&scene_.mouseTool()!=Scene::MouseTool::Scale))return glm::mat3{1};
        if(auto* body=targetBody(object,scene_.selectedNode())){const auto q=body->GetActor()->getGlobalPose().q;return glm::mat3_cast(glm::quat{q.w,q.x,q.y,q.z});}
        return glm::mat3_cast(glm::quat(glm::radians(targetTransform(object,scene_.selectedNode()).rotationDegrees)));
    }
    void handleTransformTool(const Input& input,bool valid,glm::vec3 ray,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);const auto mouse=input.mousePosition();const glm::vec2 m{mouse.x,mouse.y};
        if(input.keyPressed(GLFW_KEY_ESCAPE)){finishMove(true);return;}
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        if(transformGizmo_.active()) {
            auto* object=scene_.findObject(movingId_);
            if(!down||!valid||!object||!editable(*object)||!scalable(*object)||scene_.selectedObject()!=object||scene_.selectedNode()!=movingNode_){finishMove();return;}
            glm::quat rotation;glm::vec3 factor;
            if(!batchBefore_.empty()&&scene_.selectionItems()!=batchSelection_){finishMove();return;}
            if(transformGizmo_.update(m,scene_.camera()->position,ray,rotation,factor,false,dpi)) {
                if(!batchBefore_.empty()){try{updateBatch(glm::vec3(0),rotation,factor);}catch(...){finishMove(true);}return;}
                auto next=originalTransform_;
                next.rotationDegrees=glm::degrees(glm::eulerAngles(glm::normalize(rotation*glm::quat(glm::radians(originalTransform_.rotationDegrees)))));
                next.scale=activeTool_==Scene::MouseTool::Scale?glm::clamp(originalTransform_.scale*factor,glm::vec3(.001f),glm::vec3(10000)):targetTransform(*object,movingNode_).scale;
                if(activeTool_==Scene::MouseTool::Scale&&object->meshRenderer&&object->meshRenderer->groundSlab)next.scale.y=originalTransform_.scale.y;
                try{applyTarget(*object,next,movingNode_);}catch(const std::exception& e){std::fprintf(stderr,"Transform: %s\n",e.what());finishMove();}
            }
            return;
        }
        auto* object=scene_.selectedObject();int handle=-1;RotationScaleGizmo::Layout shape;
        if(object&&editable(*object)&&scalable(*object)&&valid&&(scene_.selectionCount()<2||SelectionGroup::editable(scene_))){shape=RotationScaleGizmo::layout(*scene_.camera(),gizmoPosition(*object),{width,height},dpi,moveBasis(*object));handle=transformGizmo_.hover(shape,m,dpi,scene_.mouseTool()==Scene::MouseTool::Rotate);}
        if(!down||leftWasDown_||!valid)return;
        if(!selectionModifier(input)&&object&&editable(*object)&&scalable(*object)&&handle>=0) {
            movingId_=object->id();activeTool_=scene_.mouseTool();movingNode_=scene_.selectedNode();
            if(!beginBatch()){moveBefore_=EditorHistory::captureInteraction(scene_,*object);beginMove(*object);}
            originalTransform_=targetTransform(*object,movingNode_);
            // Freezing a soft body adopts its simulated orientation. Build the
            // handle in that same frame rather than the stale edited frame.
            shape=RotationScaleGizmo::layout(*scene_.camera(),gizmoPosition(*object),{width,height},dpi,moveBasis(*object));
            if(!transformGizmo_.begin(handle,shape,moveBasis(*object),m,scene_.camera()->position,ray,scene_.mouseTool()==Scene::MouseTool::Rotate))finishMove(true);
            return;
        }
        selectModel(ray,&input);
    }
    void handleMoveTool(const Input& input,bool valid,glm::vec3 ray,int width,int height) {
        const bool down=input.mouseDown(GLFW_MOUSE_BUTTON_LEFT);
        if(input.keyPressed(GLFW_KEY_ESCAPE)) { finishMove(true); return; }
        if(gizmo_.active()) {
            if(!down || !valid) { finishMove(); return; }
            auto* object=scene_.findObject(movingId_);
            if(!object || !editable(*object)||scene_.selectedObject()!=object||scene_.selectedNode()!=movingNode_) { finishMove(); return; }
            glm::vec3 position;
            if(!batchBefore_.empty()&&scene_.selectionItems()!=batchSelection_){finishMove();return;}
            if(gizmo_.move((*scene_.camera()).position,ray,position)){if(!batchBefore_.empty()){try{updateBatch(position-gizmo_.original(),glm::quat(1,0,0,0),glm::vec3(1));}catch(...){finishMove(true);}}else move(*object,position);}
            return;
        }
        auto* object=scene_.selectedObject();
        const auto mouse=input.mousePosition();
        const float dpi=ImGui::GetStyle().FontScaleDpi;
        auto handle=TranslationGizmo::None;
        if(object&&editable(*object)&&valid&&(scene_.selectionCount()<2||SelectionGroup::editable(scene_))) {
            const auto shape=TranslationGizmo::layout((*scene_.camera()),gizmoPosition(*object),{width,height},dpi,moveBasis(*object));
            handle=gizmo_.hover(shape,{static_cast<float>(mouse.x),static_cast<float>(mouse.y)},dpi);
        }
        if(!down || leftWasDown_ || !valid) return;
        if(!selectionModifier(input)&&object&&editable(*object)&&handle!=TranslationGizmo::None&&
           gizmo_.begin(handle,gizmoPosition(*object),(*scene_.camera()).position,ray,moveBasis(*object))) {
            movingId_=object->id();activeTool_=Scene::MouseTool::Move;movingNode_=scene_.selectedNode();if(!beginBatch()){moveBefore_=EditorHistory::captureInteraction(scene_,*object);beginMove(*object);}return;
        }
        selectModel(ray,&input);
    }
};
} // namespace engine
