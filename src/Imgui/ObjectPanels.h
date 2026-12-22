#pragma once
#include "Imgui/ClothParameterEditor.h"
#include "Imgui/ContextMenuLayout.h"
#include "Core/EditorPresentation.h"
#include "Imgui/EditWidgets.h"
#include "Editor/SelectionGroup.h"
#include "Editor/BatchGenerator.h"
#include "Imgui/CollisionEditor.h"
#include "Imgui/MaterialEditor.h"
#include "Editor/SelectionMaterials.h"
#include "Imgui/CheckboxFlow.h"
#include "Imgui/ScaleEditor.h"
#include "Imgui/Properties/CameraProperties.h"
#include "Imgui/Properties/LightProperties.h"
#include "Imgui/Properties/RigidBodyProperties.h"
#include "Imgui/Properties/SoftBodyProperties.h"
#include "Imgui/Properties/HingeProperties.h"
#include "Imgui/Properties/MeshProperties.h"
#include "Scene/Scene.h"
#include "Scene/Object.h"
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cfloat>
#include <limits>

namespace engine {
// Content for the peer hierarchy/properties tabs; selection stays in the scene.
class ObjectPanels final : private PropertyWidgets {
public:
    static void beginSoftScaleFrame(){for(auto& edit:softScaleEdits_)edit.renewed=false;}
    static void endSoftScaleFrame(Scene* scene){
        std::erase_if(softScaleEdits_,[&](auto& edit){
            auto body=edit.body.lock();if(!body)return true;
            if(!edit.renewed||edit.scene!=scene){body->EndEditorMove(2);return true;}return false;
        });
    }
    static void releaseSoftScaleEdits(){for(auto& edit:softScaleEdits_)if(auto body=edit.body.lock())body->EndEditorMove(2);softScaleEdits_.clear();}
    static void deleteSelectedShortcut(Scene* scene) {
        if(!scene||scene->manipulatingObject())return;
        const auto& io=ImGui::GetIO();
        if(io.WantTextInput||ImGui::GetActiveID()!=0||io.KeyCtrl||io.KeyShift||io.KeyAlt||io.KeySuper||
           ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))return;
        if(ImGui::IsKeyPressed(ImGuiKey_Delete,false))removeSelected(*scene);
    }
    static bool drawHierarchy(Scene* scene,const std::string& sceneName) {
        bool openProperties=false,clearSelection=false,openContext=false,rowHovered=false;CreateRequest creation;
        Object::Id deleteId=0,clickedId=0;std::size_t clickedNode=Scene::noNode;
        std::vector<Scene::SelectionItem> visibleObjects;
        std::size_t count=scene?scene->objectCount():0;
        if(scene)for(const auto& object:scene->objects())if(object->assembly)count+=object->assembly->parts().size();
        ImGui::TextWrapped("Scene: %s    Objects: %zu",scene?sceneName.c_str():"None",count);
        ImGui::Separator();
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool searchChanged=ImGui::InputTextWithHint("##HierarchySearch","搜索",hierarchyFilter_.InputBuf,IM_ARRAYSIZE(hierarchyFilter_.InputBuf));
        if(searchChanged)hierarchyFilter_.Build();
        const float searchBottom=ImGui::GetItemRectMax().y;
        if(scene)clearSelection=ImGui::IsWindowHovered()&&!ImGui::IsAnyItemHovered()&&ImGui::GetActiveID()==0&&ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(ImGui::GetStyle().ItemSpacing.x,0));
        if(ImGui::BeginChild("HierarchyObjects",ImVec2(0,0))) {
            if(scene) {
                auto* selected=scene->selectedObject();
                const auto selectedId=selected?selected->id():0;
                const auto node=scene->selectedNode();
                const bool revealSelection=hierarchyScene_!=scene->editorIdentity()||hierarchySelectionRevision_!=scene->selectionRevision()||
                    hierarchySelectedId_!=selectedId||hierarchySelectedNode_!=node;
                hierarchyScene_=scene->editorIdentity();hierarchySelectionRevision_=scene->selectionRevision();
                hierarchySelectedId_=selectedId;hierarchySelectedNode_=node;
                std::vector<Object::Id> revealParents;
                const bool centerSelection=revealSelection&&!hierarchyFilter_.IsActive()&&!scene->hierarchySelection();
                if(centerSelection&&selected) {
                    if(selected->assembly&&node!=Scene::noNode)revealParents.push_back(selectedId);
                    auto parentId=selected->parentId();
                    for(std::size_t depth=0;parentId&&depth<scene->objectCount();++depth) {
                        auto* parent=scene->findObject(parentId);if(!parent)break;
                        revealParents.push_back(parentId);parentId=parent->parentId();
                    }
                }
                std::function<bool(Object*)> matches=[&](Object* object) {
                    if(hierarchyFilter_.PassFilter(object->name.c_str()))return true;
                    if(object->assembly)for(const auto& part:object->assembly->parts())if(hierarchyFilter_.PassFilter(part.name.c_str()))return true;
                    for(const auto& child:scene->objects())if(child->parentId()==object->id()&&matches(child.get()))return true;
                    return false;
                };
                std::function<void(Object*,bool)> draw=[&](Object* object,bool ancestorMatches) {const bool parentMatches=ancestorMatches||hierarchyFilter_.PassFilter(object->name.c_str());
                    if(!parentMatches&&!matches(object))return;
                    visibleObjects.push_back({object->id(),Scene::noNode});const bool hasChildren=std::any_of(scene->objects().begin(),scene->objects().end(),[&](const auto& child){return child->parentId()==object->id();});
                    const auto id=std::to_string(object->id());
                    ImGui::PushID(id.c_str());
                    if(object->assembly||hasChildren) {
                        const auto flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_OpenOnDoubleClick|ImGuiTreeNodeFlags_SpanAvailWidth|
                            ((scene->isSelectionItem(object->id()))?ImGuiTreeNodeFlags_Selected:0);
                        if((searchChanged&&hierarchyFilter_.IsActive())||(centerSelection&&std::find(revealParents.begin(),revealParents.end(),object->id())!=revealParents.end()))ImGui::SetNextItemOpen(true,ImGuiCond_Always);
                        const bool open=ImGui::TreeNodeEx("Assembly",flags,"%s",object->name.c_str());
                        if(centerSelection&&selectedId==object->id()&&node==Scene::noNode)ImGui::SetScrollHereY(.5f);
                        const bool doubleClick=ImGui::IsItemHovered()&&ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                        if((ImGui::IsItemClicked()&&!ImGui::IsItemToggledOpen())||doubleClick){clickedId=object->id();clickedNode=Scene::noNode;openProperties=doubleClick;}
                        rowHovered|=ImGui::IsItemHovered();
                        if(hierarchyDeleteMenu(*scene,*object,Scene::noNode,&creation))deleteId=object->id();
                        if(open) {
                            if(object->assembly) {auto& parts=object->assembly->parts();
                            for(std::size_t j=0;j<parts.size();++j) {
                                if(!parentMatches&&!hierarchyFilter_.PassFilter(parts[j].name.c_str()))continue;
                                visibleObjects.push_back({object->id(),j});
                                ImGui::PushID(static_cast<int>(j));
                                if(hierarchyLeaf(parts[j].name.c_str(),scene->isSelectionItem(object->id(),j))) {
                                    clickedId=object->id();clickedNode=j;openProperties=ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                                }
                                if(centerSelection&&selectedId==object->id()&&node==j)ImGui::SetScrollHereY(.5f);
                                rowHovered|=ImGui::IsItemHovered();
                                if(hierarchyDeleteMenu(*scene,*object,j,&creation)){deleteId=object->id();}
                                ImGui::PopID();
                            }
                            }
                            for(const auto& child:scene->objects())if(child->parentId()==object->id())draw(child.get(),parentMatches);
                            ImGui::TreePop();
                        }
                    } else {
                        if(hierarchyLeaf(object->name.c_str(),scene->isSelectionItem(object->id()))) {
                            clickedId=object->id();clickedNode=Scene::noNode;openProperties=ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                        }
                        if(centerSelection&&selectedId==object->id()&&node==Scene::noNode)ImGui::SetScrollHereY(.5f);
                        rowHovered|=ImGui::IsItemHovered();
                        if(hierarchyDeleteMenu(*scene,*object,Scene::noNode,&creation))deleteId=object->id();
                    }
                    ImGui::PopID();
                };
                for(const auto& owned:scene->objects())if(!owned->parentId()&&(!owned->meshRenderer||!owned->meshRenderer->terrainOwner||owned->meshRenderer->terrainOwner==owned->id()))draw(owned.get(),false);
            }
        }
        if(scene) {
            clearSelection=clearSelection||(ImGui::IsWindowHovered()&&!ImGui::IsAnyItemHovered()&&ImGui::GetActiveID()==0&&ImGui::IsMouseClicked(ImGuiMouseButton_Left));
            openContext=ImGui::IsWindowHovered()&&!rowHovered&&ImGui::IsMouseReleased(ImGuiMouseButton_Right);
        }
        ImGui::EndChild();ImGui::PopStyleVar();
        if(scene){
            openContext|=ImGui::IsWindowHovered()&&ImGui::GetIO().MousePos.y>=searchBottom&&ImGui::IsMouseReleased(ImGuiMouseButton_Right);
            if(openContext)ImGui::OpenPopup("HierarchyContextMenu");
            ContextMenuLayout layout;
            if(ImGui::BeginPopup("HierarchyContextMenu")){
                ImGui::BeginDisabled(scene->manipulatingObject());createMenu(*scene,creation);
                if(ImGui::MenuItem(EditorPresentation::label("presentation/ObjectPanels/text/删除","删除").c_str(),nullptr,false,scene->selectedObject()!=nullptr))deleteId=scene->selectedObject()->id();
                ImGui::EndDisabled();ImGui::EndPopup();
            }
        }
        // Apply after traversal so neither the object list nor assembly parts are invalidated while drawing.
        if(scene&&clearSelection&&!scene->manipulatingObject()){scene->selectObject(nullptr);hierarchyAnchor_={};}
        if(scene&&clickedId)selectHierarchyItems(*scene,clickedId,clickedNode,visibleObjects,ImGui::GetIO().KeyShift,ImGui::GetIO().KeyCtrl);
        if(scene&&deleteId) {
            removeSelected(*scene);openProperties=false;
        }
        if(scene&&creation.kind!=CreateKind::None) {
            hierarchyError_.clear();
            try {
                if(auto* object=createHierarchyObject(*scene,creation)){
                    scene->selectObject(object);openProperties=true;
                }else hierarchyError_="无法创建地面，请检查 Ground 预制件。";
            }catch(const std::exception& e){hierarchyError_=e.what();}
        }
        if(!hierarchyError_.empty())ImGui::TextWrapped("%s",hierarchyError_.c_str());
        return openProperties;
    }
    static void drawProperties(Scene* scene,bool* terrainPomShadows=nullptr) {
        if(scene&&scene->selectionCount()>1){
            if(batchEditable(*scene))groupProperties(*scene);
            return;
        }
        auto* object=scene?scene->selectedObject():nullptr;
        EditorHistory::ObjectEdit edit(object);
        if(!object) ImGui::TextUnformatted(EditorPresentation::text("presentation/ObjectPanels/text/未选中对象","未选中对象").c_str());
        else if(object->assembly&&scene->selectedNode()<object->assembly->parts().size()) {
            const auto node=scene->selectedNode();auto& part=object->assembly->parts()[node];
            object->assembly->sync();
            ImGui::PushID(static_cast<int>(node));ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/ObjectPanels/PushItemWidth/layout/width/1",.60f));
            EditWidgets::InputText(EditorPresentation::label("presentation/ObjectPanels/text/名称","名称").c_str(),&part.name);
            readOnlyText("所属对象",object->name.c_str());
            ImGui::BeginDisabled(scene->manipulatingObject());
            const bool detach=ImGui::Button(EditorPresentation::label("presentation/ObjectPanels/text/脱离父对象","脱离父对象").c_str());
            ImGui::EndDisabled();
            if(detach) {
                EditorHistory::touch(object);
                try {detachSelected(*scene);staticError_.clear();}
                catch(const std::exception& e){staticError_=e.what();}
                ImGui::PopItemWidth();ImGui::PopID();return;
            }
            if(part.soft){
                if(staticControl(scene,object)){ImGui::PopItemWidth();ImGui::PopID();return;}
                if(SoftBodyProperties::drawBody(*part.softCache,scaleError_,[&]{holdSoftScaleBody(*scene,part.softCache);}))HingeProperties::draw(part);
                if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/ObjectPanels/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen))MeshProperties::materialSlots(*object,scene->renderSettings().lightingModel==LightingModel::CookTorranceGGX,part.node);
                ImGui::PopItemWidth();ImGui::PopID();return;
            }
            if(staticControl(scene,object)){ImGui::PopItemWidth();ImGui::PopID();return;}
            const bool physicsOpen=RigidBodyProperties::draw(*part.body,scaleError_,false);
            if(physicsOpen)CollisionEditor::body(*part.body,scene,object->id(),part.node);
            if(physicsOpen)HingeProperties::draw(part);
            if(ImGui::CollapsingHeader(EditorPresentation::label("presentation/ObjectPanels/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen))MeshProperties::materialSlots(*object,scene->renderSettings().lightingModel==LightingModel::CookTorranceGGX,part.node);
            ImGui::PopItemWidth();ImGui::PopID();
        } else properties(scene,*object,scene->renderSettings().lightingModel==LightingModel::CookTorranceGGX,terrainPomShadows);
    }

private:
    inline static std::uint64_t hierarchyAnchorScene_=0;
    inline static Scene::SelectionItem hierarchyAnchor_;
    static bool batchEditable(Scene& scene) {
        for(auto item:scene.selectionItems())if(auto* object=scene.findObject(item.id);!object||object->multiSelectionDisabled())return false;
        return true;
    }
    static bool hasSelectedChildren(Scene& scene) {
        for(auto item:scene.selectionItems())if(item.node!=Scene::noNode||(scene.findObject(item.id)&&scene.findObject(item.id)->parentId()))return true;
        return false;
    }
    static void selectHierarchyItems(Scene& scene,Object::Id id,std::size_t node,const std::vector<Scene::SelectionItem>& visible,bool shift,bool ctrl) {
        if(!scene.findObject(id)||scene.manipulatingObject())return;
        if(hierarchyAnchorScene_!=scene.editorIdentity()){hierarchyAnchorScene_=scene.editorIdentity();hierarchyAnchor_={};}
        const Scene::SelectionItem item{id,node};
        if(shift) {
            auto first=std::find(visible.begin(),visible.end(),hierarchyAnchor_),last=std::find(visible.begin(),visible.end(),item);
            auto next=ctrl?scene.selectionItems():std::vector<Scene::SelectionItem>{};
            if(first!=visible.end()&&last!=visible.end()){if(first>last)std::swap(first,last);next.insert(next.end(),first,last+1);}
            else {next.push_back(item);hierarchyAnchor_=item;}
            std::erase(next,item);next.push_back(item);scene.selectHierarchyItems(next);
        } else if(ctrl) {
            auto next=scene.selectionItems();auto it=std::find(next.begin(),next.end(),item);
            if(it==next.end())next.push_back(item);else next.erase(it);
            scene.selectHierarchyItems(next);hierarchyAnchor_=item;
        } else {scene.selectHierarchyItems({item});hierarchyAnchor_=item;}
    }
    static void selectHierarchy(Scene& scene,Object::Id id,std::size_t node,const std::vector<Object::Id>& visible,bool shift,bool ctrl) {
        std::vector<Scene::SelectionItem> items;for(auto row:visible)items.push_back({row,Scene::noNode});selectHierarchyItems(scene,id,node,items,shift,ctrl);
    }
    static void multiSelectionControl(Scene* scene,Object& object) {
        bool value=object.multiSelectionDisabled();ImGui::BeginDisabled(object.multiSelectionLocked()||(scene&&scene->selectedNode()!=Scene::noNode));
        if(ImGui::Checkbox(EditorPresentation::label("presentation/ObjectPanels/text/禁止多选","禁止多选").c_str(),&value)){EditorHistory::touch(&object);object.setMultiSelectionDisabled(value);if(value&&scene&&scene->selectionCount()>1)scene->selectObject(&object);}
        ImGui::EndDisabled();
    }
    struct SoftScaleEdit {std::weak_ptr<SoftBody> body;Scene* scene=nullptr;bool renewed=false;};
    inline static std::vector<SoftScaleEdit> softScaleEdits_;
    static void holdSoftScale(Scene& scene,Object& object){holdSoftScaleBody(scene,object.softBody);}
    static void holdSoftScaleBody(Scene& scene,const std::shared_ptr<SoftBody>& body){
        if(!body)return;
        for(auto& edit:softScaleEdits_)if(edit.body.lock()==body){edit.renewed=true;return;}
        body->BeginEditorMove(2);softScaleEdits_.push_back({body,&scene,true});
    }

    static void groupProperties(Scene& scene) {
        const auto selected=SelectionGroup::objects(scene);if(selected.empty())return;
        const bool childSelection=hasSelectedChildren(scene);
        ImGui::Text(childSelection?"已选中 %zu 个子对象":"已选中 %zu 个对象",scene.selectionCount());
        if(childSelection){detachControl(scene);if(!hasSelectedChildren(scene))return;}
        bool transformControlsOpen=false;
        ImGui::BeginDisabled(scene.manipulatingObject());
        try {
            bool anyStatic=false,anyDynamic=false,hasBody=false;
            for(auto item:scene.selectionItems())if(auto* object=scene.findObject(item.id)){
                const int state=scene.physicsStaticState(*object,item.node);if(state==-2)continue;
                hasBody=true;anyStatic|=state!=0;anyDynamic|=state!=1;
            }
            if(hasBody) {
                bool value=anyStatic&&!anyDynamic;if(anyStatic&&anyDynamic)ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
                const bool changed=ImGui::Checkbox(EditorPresentation::label("presentation/ObjectPanels/text/静态","静态").c_str(),&value);if(anyStatic&&anyDynamic)ImGui::PopItemFlag();
                if(changed)SelectionGroup::setStatic(scene,value);
            }
            ImGui::BeginDisabled(childSelection);transformControlsOpen=true;
            const auto axes=SelectionGroup::basis(scene);const auto center=SelectionGroup::center(selected);
            auto position=glm::inverse(axes)*center;const auto oldPosition=position;
            if(editVector("位置",position))SelectionGroup::transform(scene,position-oldPosition,glm::quat(1,0,0,0),glm::vec3(1));
            const auto initial=selected.back()->transform();auto rotation=initial.rotationDegrees;
            if(editVector("旋转（度）",rotation,.5f)) {
                const auto delta=scene.mouseOptions().localSpace?glm::quat(glm::radians(rotation-initial.rotationDegrees)):glm::quat(glm::radians(rotation))*glm::inverse(glm::quat(glm::radians(initial.rotationDegrees)));
                SelectionGroup::transform(scene,glm::vec3(0),(scene.mouseOptions().localSpace?delta:glm::inverse(axes)*delta*axes),glm::vec3(1));
            }
            auto scale=initial.scale;
            bool scaling=false;const bool scaleChanged=ScaleEditor::draw("缩放",scale,false,false,&scaling);
            if(scaling||scaleChanged)for(auto* object:selected)holdSoftScale(scene,*object);
            if(scaleChanged)SelectionGroup::transform(scene,glm::vec3(0),glm::quat(1,0,0,0),glm::max(scale,glm::vec3(.001f))/glm::max(initial.scale,glm::vec3(.001f)));
            ImGui::EndDisabled();transformControlsOpen=false;staticError_.clear();
        }catch(const std::exception& e){if(transformControlsOpen)ImGui::EndDisabled();staticError_=e.what();}
        ImGui::EndDisabled();if(!staticError_.empty())ImGui::TextWrapped("%s",staticError_.c_str());
        const auto materials=SelectionMaterials::targets(scene);
        if(!materials.empty()&&ImGui::CollapsingHeader(EditorPresentation::label("presentation/ObjectPanels/text/材质参数","材质参数").c_str(),ImGuiTreeNodeFlags_DefaultOpen)) {
            const auto& active=materials.back();
            const MaterialSlot before{*active.material,*active.color,*active.surface};auto after=before;
            bool preset=false;
            ImGui::PushID("SelectionMaterials");ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/ObjectPanels/PushItemWidth/layout/width/2",.60f));
            const auto* local=active.original?nullptr:Prefab::localMaterial(*active.object);
            if(local)for(const auto& target:materials){
                const auto* other=target.original?nullptr:Prefab::localMaterial(*target.object);
                if(!other||other->material.id!=local->material.id){local=nullptr;break;}
            }
            MaterialEditor::draw(after.material,after.color,after.surface,scene.renderSettings().lightingModel==LightingModel::CookTorranceGGX,active.original,true,bool(active.object->softBody),&preset,local);
            if(preset||before!=after)SelectionMaterials::apply(materials,before,after,preset);
            ImGui::PopItemWidth();ImGui::PopID();
        }
    }
    static void detachControl(Scene& scene) {
        ImGui::BeginDisabled(scene.manipulatingObject());const bool detach=ImGui::Button(EditorPresentation::label("presentation/ObjectPanels/text/脱离父对象","脱离父对象").c_str());ImGui::EndDisabled();
        if(detach)detachSelected(scene);
    }
    static void detachSelected(Scene& scene) {
        if(scene.manipulatingObject())return;
        const auto items=scene.selectionItems();std::vector<Object::Id> detached;
        std::vector<std::pair<Object::Id,std::size_t>> parts;
        for(auto item:items)if(auto* object=scene.findObject(item.id)){
            EditorHistory::touch(object);
            if(item.node!=Scene::noNode&&object->assembly&&item.node<object->assembly->parts().size())parts.emplace_back(item.id,object->assembly->parts()[item.node].node);
        }
        try {
            for(auto item:items)if(item.node==Scene::noNode)if(auto* object=scene.findObject(item.id)){scene.detachObject(*object);detached.push_back(object->id());}
            for(auto [id,node]:parts)if(auto* object=scene.findObject(id);object&&object->assembly){
                const auto& nodes=object->assembly->parts();for(std::size_t i=0;i<nodes.size();++i)if(nodes[i].node==node){detached.push_back(scene.detachNode(*object,i).id());break;}
            }
            scene.selectHierarchyObjects(detached);staticError_.clear();
        }catch(const std::exception& e){staticError_=e.what();}
    }
    static void removeSelected(Scene& scene) {
        if(scene.manipulatingObject())return;
        if(scene.selectionCount()<2){if(auto* object=scene.selectedObject())removeObject(scene,object->id(),scene.selectedNode());return;}
        const auto items=scene.selectionItems();std::vector<Object::Id> whole;
        std::vector<std::pair<Object::Id,std::size_t>> parts;
        for(auto item:items)if(auto* object=scene.findObject(item.id)){
            EditorHistory::touch(object);
            if(item.node==Scene::noNode){whole.push_back(item.id);for(auto* child:scene.descendants(item.id))EditorHistory::touch(child);}
            else if(object->assembly&&item.node<object->assembly->parts().size())parts.emplace_back(item.id,object->assembly->parts()[item.node].node);
        }
        for(auto id:whole)removeObject(scene,id,Scene::noNode);
        for(auto [id,node]:parts)if(auto* object=scene.findObject(id);object&&object->assembly){const auto& nodes=object->assembly->parts();for(std::size_t i=0;i<nodes.size();++i)if(nodes[i].node==node){removeObject(scene,id,i);break;}}
        scene.selectHierarchyItems({});
    }
    static void removeObject(Scene& scene,Object::Id id,std::size_t node) {
        try {
            if(auto* object=scene.findObject(id)) {
                EditorHistory::touch(object);
                if(node==Scene::noNode)for(auto* child:scene.descendants(id))EditorHistory::touch(child);
                if(node!=Scene::noNode) {
                    auto& detached=scene.detachNode(*object,node);
                    scene.destroyObject(detached.id());
                } else scene.destroyObject(id);
            }
            hierarchyError_.clear();
        } catch(const std::exception& e){hierarchyError_=e.what();}
    }
    inline static std::uint64_t hierarchyScene_=0,hierarchySelectionRevision_=0;
    inline static Object::Id hierarchySelectedId_=0;
    inline static std::size_t hierarchySelectedNode_=Scene::noNode;
    inline static ImGuiTextFilter hierarchyFilter_;
    inline static std::string hierarchyError_;
    enum class CreateKind { None, PointLight, SpotLight, Player, BatchGenerator, Ground, Special };
    struct CreateRequest {CreateKind kind=CreateKind::None;std::string typeId;};
    static Object* createHierarchyObject(Scene& scene,const CreateRequest& request) {
        const auto kind=request.kind;
        if(kind==CreateKind::Ground)return scene.spawnPrefab("Ground",{0,0,0},20.f,true);
        auto* camera=scene.camera();
        const auto position=camera?camera->position+camera->forward()*3.f:glm::vec3(0,2,0);
        switch(kind){
        case CreateKind::Special:return &scene.createSpecialObject(request.typeId,{},position);
        case CreateKind::PointLight:return &scene.createPointLight("PointLight",position);
        case CreateKind::SpotLight:{
            auto& object=scene.createSpotLight("SpotLight",position);
            if(camera){auto transform=object.transform();transform.rotationDegrees={camera->pitch,-camera->yaw-90.f,0};object.setTransform(transform);}
            return &object;
        }
        case CreateKind::Player:return &scene.createPlayer("玩家",position);
        case CreateKind::BatchGenerator:return &scene.createBatchGenerator("批量生成器",position);
        default:return nullptr;
        }
    }
    static bool beginCreateMenu(const std::string& label) {
        auto* draw=ImGui::GetWindowDrawList();
        const auto position=ImGui::GetCursorScreenPos();
        const auto color=ImGui::GetColorU32(ImGuiCol_Text);
        const auto labelSize=ImGui::CalcTextSize(label.c_str());
        const float unit=ImGui::GetFontSize();
        // Keep native submenu interaction and draw a smaller indicator beside the label.
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,0));
        // Popup auto-fit includes every item, menu columns, padding and the active font size.
        const bool open=ImGui::BeginMenu(label.c_str());
        ImGui::PopStyleColor();
        draw->AddText(position,color,label.c_str());
        const float x=position.x+labelSize.x+unit*.3f,y=position.y+labelSize.y*.5f;
        draw->AddTriangleFilled(ImVec2(x,y-unit*EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/y/4",.28f)),ImVec2(x+unit*EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/x/4",.34f),y),ImVec2(x,y+unit*EditorPresentation::number("presentation/ObjectPanels/ImVec2/layout/y/5",.28f)),color);
        return open;
    }
    static void createMenu(const Scene& scene,CreateRequest& request) {
        auto& kind=request.kind;
        if(beginCreateMenu(EditorPresentation::label("presentation/ObjectPanels/text/创建","创建"))) {
            if(ImGui::MenuItem("地面"))kind=CreateKind::Ground;
            if(ImGui::MenuItem(EditorPresentation::label("presentation/ObjectPanels/text/点光源","点光源").c_str()))kind=CreateKind::PointLight;
            if(ImGui::MenuItem(EditorPresentation::label("presentation/ObjectPanels/text/聚光灯","聚光灯").c_str()))kind=CreateKind::SpotLight;
            if(ImGui::MenuItem("玩家控制器"))kind=CreateKind::Player;
            if(ImGui::MenuItem("批量生成器"))kind=CreateKind::BatchGenerator;
            ImGui::EndMenu();
        }
        const auto& types=scene.specialObjectTypes();
        if(!types.empty()&&beginCreateMenu("创建特有对象")){
            for(const auto& type:types){
                ImGui::PushID(type.id.c_str());
                if(ImGui::MenuItem(type.name.c_str()))request={CreateKind::Special,type.id};
                ImGui::PopID();
            }
            ImGui::EndMenu();
        }
    }
    static bool hierarchyDeleteMenu(Scene& scene,Object& object,std::size_t node=Scene::noNode,CreateRequest* creation=nullptr) {
        bool remove=false;
        ImGui::OpenPopupOnItemClick("ObjectContextMenu",ImGuiPopupFlags_MouseButtonRight);
        if(!ImGui::IsPopupOpen("ObjectContextMenu"))return false;
        ContextMenuLayout layout;
        if(ImGui::BeginPopup("ObjectContextMenu")) {
            const bool busy=scene.manipulatingObject();
            if(!busy&&!(scene.selectionCount()>1&&scene.isSelected(object.id()))){
                if(scene.selectedObject()!=&object||scene.selectedNode()!=node){scene.selectObject(nullptr);scene.selectHierarchyObjects({object.id()},node);hierarchyAnchorScene_=scene.editorIdentity();hierarchyAnchor_={object.id(),node};}
            }
            ImGui::BeginDisabled(busy);
            if(creation)createMenu(scene,*creation);
            remove=ImGui::MenuItem(EditorPresentation::label("presentation/ObjectPanels/text/删除","删除").c_str(),nullptr,false,scene.selectedObject()!=nullptr);
            ImGui::EndDisabled();
            ImGui::EndPopup();
        }
        return remove;
    }
    inline static std::string conversionError_;
    inline static std::string staticError_;
    inline static std::string scaleError_;
    static void modelControl(const Object& object){
        if(!object.meshRenderer)return;
        const auto& mesh=*object.meshRenderer;
        readOnlyText("模型",mesh.modelLabel.empty()?Object::ModelName(mesh.model):mesh.modelLabel.c_str());
    }
    static bool physicsTypeControl(Scene& scene,Object& object) {
        const int type=scene.physicalType(object,scene.selectedNode());if(type==-2)return false;
        int choice=type;bool changed=false;
        ImGui::BeginDisabled(scene.manipulatingObject()||(object.meshRenderer&&object.meshRenderer->groundSlab));
        if(ImGui::BeginCombo(EditorPresentation::label("presentation/ObjectPanels/text/物理类型","物理类型").c_str(),type<0?"混合":type==1?"体积软体":"刚体")) {
            if(ImGui::Selectable(EditorPresentation::label("presentation/ObjectPanels/text/刚体","刚体").c_str(),type==0)){choice=0;changed=type!=0;}
            if(ImGui::Selectable("体积软体",type==1)){choice=1;changed=type!=1;}
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if(changed) {
            auto before=EditorState::scene(scene);
            EditorHistory::touch(&object);for(auto* child:scene.descendants(object.id()))EditorHistory::touch(child);
            try{scene.setPhysicsType(object,choice==1,scene.selectedNode());conversionError_.clear();}
            catch(const std::exception& e){conversionError_=e.what();EditorState::restoreScene(scene,before);}
        }
        if(!conversionError_.empty())ImGui::TextWrapped("%s",conversionError_.c_str());
        return changed;
    }
    static bool staticControl(Scene* scene,Object* object) {
        if(!object)return false;
        const auto node=scene->selectedNode();
        const bool child=object->assembly&&node<object->assembly->parts().size();
        auto* soft=child?(object->assembly->parts()[node].soft?object->assembly->parts()[node].softCache.get():nullptr):object->softBody.get();
        auto* rigid=child?object->assembly->parts()[node].body.get():object->body.get();
        if(!soft&&!rigid)return false;
        const int staticState=scene->physicsStaticState(*object,child?node:Scene::noNode);
        bool value=staticState==1;
        readOnlyText("类型",!child&&object->assembly?"预置件组":soft?(value?"静态体积软体":"动态体积软体"):(value?"静态刚体":"动态刚体"));
        if(physicsTypeControl(*scene,*object))return true;
        if(!child)modelControl(*object);
        CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl(scene,*object);flags.next("静态");
        ImGui::BeginDisabled(object->meshRenderer&&object->meshRenderer->groundSlab);
        if(staticState==-1)ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
        const bool staticChanged=EditWidgets::Checkbox(EditorPresentation::label("presentation/ObjectPanels/text/静态","静态").c_str(),&value);
        if(staticState==-1)ImGui::PopItemFlag();
        if(staticChanged) {
            try {
                EditorHistory::touch(object);if(!child)for(auto* descendant:scene->descendants(object->id()))EditorHistory::touch(descendant);
                scene->setPhysicsStatic(*object,value,child?node:Scene::noNode);
                staticError_.clear();
            }catch(const std::exception& e){staticError_=e.what();}
        }
        ImGui::EndDisabled();
        if(!staticError_.empty())ImGui::TextWrapped("%s",staticError_.c_str());
        return false;
    }
    static bool hierarchyLeaf(const char* name,bool selected) {
        const auto flags=ImGuiTreeNodeFlags_Leaf|ImGuiTreeNodeFlags_NoTreePushOnOpen|ImGuiTreeNodeFlags_SpanAvailWidth|
            (selected?ImGuiTreeNodeFlags_Selected:0);
        ImGui::TreeNodeEx("Object",flags,"%s",name);
        return ImGui::IsItemClicked(ImGuiMouseButton_Left);
    }
    static void playerProperties(Scene& scene,Object& object){
        if(!object.player||!ImGui::CollapsingHeader("控制器参数",ImGuiTreeNodeFlags_DefaultOpen))return;
        if(scene.playerView()==object.id()){if(ImGui::Button("退出玩家视角"))scene.setPlayerView(0);}
        else if(ImGui::Button("进入玩家视角"))scene.setPlayerView(object.id());
        ImGui::SameLine();if(ImGui::Button("视角切换"))object.player->setThirdPerson(!object.player->thirdPerson());
        auto settings=object.player->settings();bool changed=false;
        changed|=ImGui::Combo("控制器物理",&settings.physicsMode,"运动学\0自由刚体\0");
        const auto number=[&](const char* name,float& v,float lo,float hi){const float before=v;if(EditWidgets::DragFloat(name,&v,.01f,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp)){v=std::isfinite(v)?std::clamp(v,lo,hi):before;changed|=v!=before;}};
        number("鼠标灵敏度",settings.sensitivity,.01f,2);number("移动速度（米/秒）",settings.speed,0,100);number("跳跃高度（米）",settings.jumpHeight,0,20);number("台阶高度（米）",settings.stepOffset,0,settings.height);number("胶囊半径（米）",settings.radius,.05f,object.player->maximumRadius());number("胶囊高度（米）",settings.height,object.player->minimumHeight(settings.radius),30);number("皮肤宽度（米）",settings.skinWidth,.005f,settings.radius*.5f);number("视点高度（米）",settings.eyeHeight,.05f,settings.height);
        changed|=EditWidgets::Checkbox("坡度限制",&settings.slopeLimitEnabled);
        if(settings.slopeLimitEnabled)number("坡度上限（度）",settings.slopeLimit,0,89);
        changed|=EditWidgets::Checkbox("自定义重力",&settings.customGravityEnabled);
        if(settings.customGravityEnabled)number("重力（米/秒²）",settings.gravity,.1f,100);
        if(changed)try{EditorHistory::touch(&object);const bool geometry=settings.radius!=object.player->settings().radius||settings.height!=object.player->settings().height;object.player->editSettings(settings);if(geometry)object.meshRenderer->importedModel=object.player->surface();playerError_.clear();}catch(const std::invalid_argument&){playerError_.clear();}catch(const std::exception& e){playerError_=e.what();}
        if(!playerError_.empty())ImGui::TextWrapped("%s",playerError_.c_str());
    }
    inline static std::string playerError_;
    inline static std::string generatorError_;
    static void generatorProperties(Scene& scene,Object& object) {
        readOnlyText("类型","批量生成器");
        if(object.parentId())detachControl(scene);
        auto transform=object.transform();
        bool changed=editVector("位置",transform.position);changed|=editVector("旋转（度）",transform.rotationDegrees);
        changed|=editVector("生成尺寸",transform.scale,.1f);
        if(changed){transform.scale=glm::clamp(transform.scale,glm::vec3(.001f),glm::vec3(1000000));object.setTransform(transform);}
        if(!ImGui::CollapsingHeader("生成器参数",ImGuiTreeNodeFlags_DefaultOpen))return;
        auto& settings=*object.batchGenerator;
        auto* prefab=Prefab::find(settings.prefab);int capacity=0;
        try {if(prefab)capacity=BatchGenerator::layout(*prefab,transform.scale,settings.count).capacity;}catch(const std::exception& e){generatorError_=e.what();}
        const int bounded=std::clamp(settings.count,capacity?1:0,capacity);
        if(settings.count!=bounded){EditorHistory::touch(&object);settings.count=bounded;}
        ImGui::BeginDisabled(capacity==0);
        if(ImGui::Button("生成")){try{BatchGenerator::generate(scene,object);generatorError_.clear();}catch(const std::exception& e){generatorError_=e.what();}}
        ImGui::EndDisabled();
        if(EditWidgets::InputText("生成物预制件",&settings.prefab))generatorError_.clear();
        prefab=Prefab::find(settings.prefab);capacity=0;
        if(!prefab)ImGui::TextUnformatted("预制件不存在");
        try{if(prefab)capacity=BatchGenerator::layout(*prefab,transform.scale,settings.count).capacity;}catch(const std::exception& e){generatorError_=e.what();}
        ImGui::BeginDisabled(capacity==0);
        EditWidgets::DragInt("生成物数量",&settings.count,.1f,capacity?1:0,capacity,"%d",ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        const int count=std::clamp(settings.count,capacity?1:0,capacity);
        if(settings.count!=count){EditorHistory::touch(&object);settings.count=count;}
        if(prefab&&!capacity)ImGui::TextUnformatted("生成尺寸不足以容纳预制件");
        if(!generatorError_.empty())ImGui::TextWrapped("%s",generatorError_.c_str());
    }
    static void properties(Scene* scene,Object& object,bool pbr,bool* terrainPomShadows) {
        const auto id=std::to_string(object.id());
        ImGui::PushID(id.c_str());
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*EditorPresentation::number("presentation/ObjectPanels/PushItemWidth/layout/width/3",0.60f));
        EditWidgets::InputText(EditorPresentation::label("presentation/ObjectPanels/text/名称","名称").c_str(),&object.name);
        readOnlyText("ID",id.c_str());
        if(!object.specialType.empty()){
            readOnlyText("类型",object.specialType.starts_with("particles.")?"粒子生成器":"特有类型");if(object.parentId())detachControl(*scene);
            auto transform=object.transform();bool changed=editVector("位置",transform.position);changed|=editVector("旋转（度）",transform.rotationDegrees);
            const auto* type=scene->specialObjectType(object.specialType);changed|=editVector(type?type->scaleLabel.c_str():"缩放",transform.scale,.1f);
            if(changed){transform.scale=glm::clamp(transform.scale,glm::vec3(.001f),glm::vec3(1000000));object.setTransform(transform);}
            if(type&&type->drawParameters){const auto draw=type->drawParameters;try{draw(*scene,object);}catch(const std::exception& e){ImGui::TextWrapped("%s",e.what());}}
            else if(!type)ImGui::TextUnformatted("场景未注册此特有类型");
            ImGui::PopItemWidth();ImGui::PopID();return;
        }
        if(object.hasSurface()){
            auto& config=object.specialData.at("surfaceBody");
            const bool sheet=config.value("sheet",false);
            bool fixed=config.value("static",false);
            readOnlyText("类型",fixed?"静态表面软体":"动态表面软体");
            readOnlyText("物理类型","表面软体");
            modelControl(object);
            if(object.parentId())detachControl(*scene);
            CheckboxFlow flags;flags.next("禁止多选");multiSelectionControl(scene,object);flags.next("静态");
            if(EditWidgets::Checkbox("静态",&fixed)){
                EditorHistory::touch(&object);
                config["static"]=fixed;object.surfaceError.clear();
            }
            auto pose=object.transform();
            bool changed=editVector("位置",pose.position);
            changed|=editVector("旋转（度）",pose.rotationDegrees);
            const bool clothSheet=sheet&&config.contains("cloth");
            if(ScaleEditor::draw("缩放",pose.scale,true,clothSheet)){
                const float thickness=pose.scale.y;
                pose.scale=glm::clamp(pose.scale,glm::vec3(.3f),glm::vec3(4.f));changed=true;
                if(clothSheet)pose.scale.y=thickness;
            }
            if(changed){EditorHistory::touch(&object);object.setTransform(pose);object.surfaceError.clear();}
            if(ImGui::CollapsingHeader("物理参数",ImGuiTreeNodeFlags_DefaultOpen)){
                const auto field=[&](const char* label,const char* key,float lo,float hi,float fallback=0.f,float speed=.01f){
                    float value=config.value(key,std::string_view(key)=="tension"?.03f:fallback);
                    if(EditWidgets::DragFloat(label,&value,speed,lo,hi,"%.3f",ImGuiSliderFlags_AlwaysClamp)){
                        EditorHistory::touch(&object);config[key]=value;
                    }
                };
                if(sheet){
                    if(const auto* preset=clothPreset(config.value("cloth",std::string{}))){
                        if(ImGui::BeginCombo("物理材质",preset->label)){
                            for(auto& option:clothPresets)if(ImGui::Selectable(option.label,preset==&option)){
                                EditorHistory::touch(&object);
                                if(!config.contains("sourcePrefab"))
                                    if(const auto* base=Prefab::localMaterial(object))config["sourcePrefab"]=base->templateId;
                                config["cloth"]=option.id;
                                config["filmStiffness"]=option.young;
                                config["linearDamping"]=option.linear;
                                config["damping"]=option.damping;
                                config["collisionLoss"]=option.loss;
                                for(const auto& f:clothFields)config[f.key]=option.properties.*f.member;
                                object.surfaceError.clear();
                            }
                            ImGui::EndCombo();
                        }
                    }
                }else{
                    field("表面张力 (N/m)","tension",.005f,.09f);
                    field("内部气体密度 (kg/m³)","gasDensity",.01f,5.f,1.204f,.001f);
                    if(object.surfaceBody&&ImGui::IsItemHovered())
                        ImGui::SetTooltip("当前尺寸的悬浮密度约为 %.3f kg/m³，低于此值上升，高于此值下落。",object.surfaceBody->neutralDensity());
                    field("气压系数","pressure",0,6);field("体积约束","volume",0,1);
                }
                if(sheet)if(const auto* preset=clothPreset(config.value("cloth",std::string{}))){
                    // Commit once per edit, not once per drag frame.
                    ImGui::PushID(&object);
                    auto* storage=ImGui::GetStateStorage();
                    const auto values=preset->parameters(config);
                    drawClothParameters([&](const ClothField& f){
                        const auto key=ImGui::GetID(f.label);
                        const float current=(values.*f.member)*f.scale;
                        float value=ImGui::GetActiveID()==key?storage->GetFloat(key,current):current;
                        const bool changed=ImGui::DragFloat(f.label,&value,f.speed,f.lo*f.scale,f.hi*f.scale,"%.3f",ImGuiSliderFlags_AlwaysClamp);
                        if(ImGui::IsItemActive())storage->SetFloat(key,value);
                        else if((changed||ImGui::IsItemDeactivatedAfterEdit())&&value!=current){
                            EditorHistory::touch(&object);
                            config[f.key]=value/f.scale;
                            object.surfaceError.clear();
                        }
                    });
                    ImGui::PopID();
                }
                field("形变阻尼","damping",0,8,1.4f);
                field("线性阻尼","linearDamping",0,8,sheet?.45f:1.2f);
                field("碰撞耗散","collisionLoss",0,1,sheet?0.f:.8f);
                field(sheet?"杨氏模量 (kPa)":"薄膜刚度 (kPa)","filmStiffness",.05f,500,sheet?180.f:1.2f);
                if(!sheet&&!fixed&&object.surfaceBody&&ImGui::Button("挤压测试"))object.surfaceBody->squeeze();
            }
            MeshProperties::draw(object,pbr,scene);
            if(!object.surfaceError.empty())ImGui::TextWrapped("%s",object.surfaceError.c_str());
            ImGui::PopItemWidth();ImGui::PopID();return;
        }
        if(object.batchGenerator){generatorProperties(*scene,object);ImGui::PopItemWidth();ImGui::PopID();return;}
        if(object.player)readOnlyText("类型","玩家控制器");
        if(!object.body&&!object.softBody&&scene->physicalType(object)!=-2){
            readOnlyText("类型",object.isPrefabGroup()?"预置件组":"对象组");if(physicsTypeControl(*scene,object)){ImGui::PopItemWidth();ImGui::PopID();return;}
        } else if(!object.body&&!object.softBody&&!object.meshRenderer&&!object.camera&&!object.light&&!object.pointLight&&!object.spotLight) {
            readOnlyText("类型","对象");
        }
        if(!object.body&&!object.softBody&&!object.player)modelControl(object);
        if(object.parentId())detachControl(*scene);
        if(!object.body&&!object.softBody)multiSelectionControl(scene,object);
        if(object.body) {
            if(staticControl(scene,&object)){ImGui::PopItemWidth();ImGui::PopID();return;}
            const bool physicsOpen=RigidBodyProperties::draw(*object.body,scaleError_,true,object.assembly!=nullptr,&object,scene->manipulatingObject()&&scene->mouseTool()==Scene::MouseTool::Scale,scene,terrainPomShadows);
            if(physicsOpen&&object.softSource)HingeProperties::draw(*object.softSource);
            if(physicsOpen&&!object.assembly&&!(object.meshRenderer&&(object.meshRenderer->groundSlab||object.meshRenderer->terrainEnabled)))CollisionEditor::body(*object.body,scene,object.id());
        }
        if(object.softBody) {
            if(staticControl(scene,&object)){ImGui::PopItemWidth();ImGui::PopID();return;}
            if(SoftBodyProperties::draw(*scene,object,scaleError_,holdSoftScale))HingeProperties::draw(*object.softBody);
        }
        if(object.camera)CameraProperties::draw(*scene,object);
        if(object.player)try{MeshProperties::transformControls(object,scene);}catch(const std::exception& e){playerError_=e.what();}
        playerProperties(*scene,object);
        LightProperties::draw(object);
        MeshProperties::draw(object,pbr,scene);
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
};
} // namespace engine
