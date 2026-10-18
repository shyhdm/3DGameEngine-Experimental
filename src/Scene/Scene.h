#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Scene/Object.h"
#include "Rendering/TerrainRaycast.h"
#include "Rendering/SceneRenderResources.h"
#include <filesystem>
#include <string_view>
#include <span>
#include <functional>
#include <unordered_map>

namespace engine {
class SceneCamera;
class Input;
class Object;
class TerrainWorldLod;
struct TerrainStreamingStatistics {std::size_t tiles=0,detailed=0,pending=0;std::string error;};
class Scene {
    friend class EditorState;
public:
    enum class MouseTool { Drag,Move,Rotate,Scale,BoxSelect };
    TerrainEditorSettings& terrainEditor() noexcept{return terrainEditor_;}
    struct SelectionItem {Object::Id id=0;std::size_t node=static_cast<std::size_t>(-1);bool operator==(const SelectionItem&)const=default;};
    struct MouseOptions {
        bool localSpace=false;
        bool selectParts=false;
        float dragStrength=120,dragDamping=22,dragForceLimit=200;
    };
    void setMouseOptions(const MouseOptions& options) noexcept { mouseOptions_=options; }
    const MouseOptions& mouseOptions() const noexcept { return mouseOptions_; }
    virtual ~Scene() = default;
    virtual void setRenderResources(const std::shared_ptr<SceneRenderResources>&) {}
    virtual void releaseRenderSceneResources() {}
    virtual PhysicsWorld* editorPhysicsWorld() noexcept {return nullptr;}
    virtual std::pair<Object::Id,Object::Id> editorDefaults() const noexcept {return {};}
    virtual void restoreEditorDefaults(std::pair<Object::Id,Object::Id>) noexcept {}
    std::uint64_t editorIdentity() const noexcept {return editorIdentity_;}
    std::uint64_t objectRevision() const noexcept {return objectRevision_;}
    void setMouseTool(MouseTool tool,bool visible) noexcept { if(tool!=mouseTool_||!visible)terrainEditor_.editing=false;const bool enteringBox=tool==MouseTool::BoxSelect&&mouseTool_!=tool;mouseTool_=tool; toolsVisible_=visible;if(enteringBox)selectObjects(selectedIds_); }
    MouseTool mouseTool() const noexcept { return mouseTool_; }
    bool toolsVisible() const noexcept { return toolsVisible_; }
    void setShowIcons(bool visible) noexcept { showIcons_=visible; }
    bool showIcons() const noexcept { return showIcons_; }
    // 查询可见模型的三角形表面，不使用物理碰撞代理。
    virtual Object* raycastModel(glm::vec3,glm::vec3,float&,std::size_t* part=nullptr) { if(part)*part=noNode;return nullptr; }
    bool raycastTerrainTarget(Object::Id id,glm::vec3 origin,glm::vec3 direction,float& distance) {
        const auto* target=findObject(id);
        if(!target||!target->meshRenderer||!target->meshRenderer->terrainEnabled)return false;
        const bool world=target->meshRenderer->terrainOwner==id;
        bool hit=false;glm::vec3 normal;
        for(const auto& object:objects_) {
            const auto* mesh=object->meshRenderer.get();
            if(!mesh||!mesh->terrainEnabled||!mesh->terrain||mesh->terrainResizeHidden)continue;
            if(world?(object->id()==id||mesh->terrainOwner!=id):object->id()!=id)continue;
            if(raycastTerrain(*mesh->terrain,object->terrainMatrix(),origin,direction,distance,normal))hit=true;
        }
        return hit;
    }
    virtual std::vector<Object*> boxSelect(glm::vec2,glm::vec2,glm::vec2){return {};}
    virtual std::vector<SelectionItem> boxSelectItems(glm::vec2 low,glm::vec2 high,glm::vec2 size,bool) {
        std::vector<SelectionItem> items;for(auto* object:boxSelect(low,high,size))items.push_back({object->id(),noNode});return items;
    }
    virtual bool raycastSurface(glm::vec3 origin,glm::vec3 direction,float& distance) { return false; }
    virtual std::string volumetricFogStatus()const{return {};}
    // Main-view submitted object triangles; excludes editor and auxiliary passes.
    virtual std::uint64_t triangleCount()const{return 0;}
    virtual bool rayTracingHardwareSupported(){return false;}
    virtual bool rayTracingHardwareActive()const noexcept{return false;}
    virtual void setRayTracingDiagnostics(bool){}
    virtual std::vector<double> rayTracingDebugSamples()const{return {};}
    virtual std::string rayTracingDebugText()const{return "光追调试信息不可用";}
    virtual std::string rayTracingStatus()const{return {};}
    virtual bool manipulatingObject() const noexcept { return false; }
    void setRenderSettings(const RenderSettings& settings) noexcept { renderSettings_=settings; }
    [[nodiscard]] const RenderSettings& renderSettings() const noexcept { return renderSettings_; }
    void setDebugOptions(bool wireframe,bool paused) noexcept { wireframe_=wireframe; paused_=paused; }
    [[nodiscard]] bool wireframe() const noexcept { return wireframe_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] virtual SceneCamera* camera() noexcept {
        if(auto* object=findObject(activeCameraId_);object&&object->camera) return object->camera.get();
        for(const auto& object:objects_) if(object->camera) {activeCameraId_=object->id();return object->camera.get();}
        return nullptr;
    }
    [[nodiscard]] DirectionalLight* light() noexcept {
        if(auto* object=findObject(activeLightId_);object&&object->light) return object->light.get();
        for(const auto& object:objects_) if(object->light) {activeLightId_=object->id();return object->light.get();}
        return nullptr;
    }
    bool setActiveCamera(Object::Id id) noexcept {
        const auto* object=findObject(id);if(!object||!object->camera)return false;
        activeCameraId_=id;return true;
    }
    bool setActiveLight(Object::Id id) noexcept {
        const auto* object=findObject(id);if(!object||!object->light)return false;
        activeLightId_=id;return true;
    }
    Object& addObject(std::unique_ptr<Object> object) {
        if(!object) throw std::invalid_argument("Cannot add a null object.");
        auto* result=object.get();auto children=std::move(object->pendingChildren_);
        objects_.push_back(std::move(object));resolveParents();
        for(auto& child:children)addObject(std::move(child));return *result;
    }
    void resolveParents() {
        ++objectRevision_;
        objectIndex_.clear();objectIndex_.reserve(objects_.size());for(const auto& object:objects_)objectIndex_.emplace(object->id(),object.get());
        for(const auto& object:objects_)object->parent_=object->parentId_?findObject(object->parentId_):nullptr;
    }
    std::vector<Object*> descendants(Object::Id id) const {
        std::vector<Object*> result;
        for(const auto& object:objects_)if(object->parentId()==id||(object->id()!=id&&object->meshRenderer&&object->meshRenderer->terrainOwner==id)){result.push_back(object.get());auto nested=descendants(object->id());result.insert(result.end(),nested.begin(),nested.end());}
        return result;
    }
    Object& createObject(std::string name) { return addObject(std::make_unique<Object>(std::move(name))); }
    Object& createPointLight(std::string name="PointLight",glm::vec3 position={0,2,0}) {
        auto value=std::make_unique<Object>(std::move(name));value->pointLight=std::make_unique<PointLight>();
        auto transform=value->transform();transform.position=position;value->setTransform(transform);
        return addObject(std::move(value));
    }
    Object& createSpotLight(std::string name="SpotLight",glm::vec3 position={0,2,0}) {
        auto value=std::make_unique<Object>(std::move(name));value->spotLight=std::make_unique<SpotLight>();
        auto transform=value->transform();transform.position=position;value->setTransform(transform);
        return addObject(std::move(value));
    }
    const auto& objects() const noexcept { return objects_; }
    struct SoftStatistics {std::size_t bodies=0,tetrahedra=0;};
    SoftStatistics softStatistics() const noexcept {
        SoftStatistics result;
        for(const auto& object:objects_)if(object->softBody){++result.bodies;result.tetrahedra+=object->softBody->GetSimulationTetrahedronCount();}
        return result;
    }
    virtual void configurePhysics(PhysicsSettings&) {}
    virtual void loadTerrainWorld(const std::filesystem::path&,Object::Id=0){throw std::logic_error("Terrain streaming is unavailable in this scene.");}
    virtual void configureTerrain(Object& object,std::shared_ptr<const TerrainData> data,bool enabled){object.setTerrain(std::move(data),enabled);}
    virtual TerrainStreamingStatistics terrainStreamingStatistics()const{return {};}
    virtual TerrainWorldLod* terrainWorldLod(Object::Id=0){return nullptr;}
    virtual glm::vec2 terrainWorldSize(Object::Id)const{return {};}
    virtual int terrainWorldResolution(Object::Id=0)const{return 1025;}
    virtual void setTerrainResolution(Object::Id,int,const std::function<void(Object&)>& capture={}){throw std::logic_error("Terrain resolution is unavailable.");}
    virtual float terrainHeight(Object::Id id,glm::vec2 uv)const {auto* object=const_cast<Scene*>(this)->findObject(id);return object->meshRenderer->terrain->sample(uv.x-.5f,uv.y-.5f)*object->transform().scale.y;}
    virtual void beginTerrainResize(Object::Id){}
    virtual void finishTerrainResize(Object::Id){}
    virtual void resizeTerrainWorld(Object::Id,glm::vec2,const std::function<void(Object&)>& capture={}){throw std::logic_error("Terrain world resizing is unavailable.");}
    virtual bool sampleTerrainWorld(Object::Id,glm::vec2,float&)const{return false;}
    virtual void brushTerrainWorld(Object::Id,std::span<const glm::vec3>,const TerrainBrush&,float,bool,const std::function<void(Object&)>&){}
    virtual void resetTerrainWorld(Object::Id,const std::function<void(Object&)>&){}
    virtual void handleInput(const Input&,bool /*mouseBlocked*/) {}
    [[nodiscard]] virtual std::size_t objectCount() const noexcept { return objects_.size(); }
    [[nodiscard]] virtual Object* objectAt(std::size_t index) noexcept { return index<objects_.size()?objects_[index].get():nullptr; }
    [[nodiscard]] virtual Object* selectedObject() noexcept { return findObject(selectedId_); }
    std::uint64_t selectionRevision()const noexcept{return selectionRevision_;}
    virtual void selectObject(Object* object) noexcept { if(object&&object->meshRenderer&&object->meshRenderer->terrainOwner)object=selectionRoot(object);if(mouseTool_==MouseTool::BoxSelect&&object&&object->meshRenderer)object=selectionRoot(object);hierarchySelection_=true;++selectionRevision_;selectedId_=object&&findObject(object->id())==object?object->id():0; selectedNode_=noNode; selectedIds_.clear();selectionItems_.clear();if(selectedId_){selectedIds_.push_back(selectedId_);selectionItems_.push_back({selectedId_,noNode});} }
    const std::vector<Object::Id>& selectedIds()const noexcept{return selectedIds_;}
    const std::vector<SelectionItem>& selectionItems()const noexcept{return selectionItems_;}
    std::size_t selectionCount()const noexcept{return selectionItems_.size();}
    bool hierarchySelection()const noexcept{return hierarchySelection_;}
    void markSceneSelection()noexcept{hierarchySelection_=false;}
    bool isSelectionItem(Object::Id id,std::size_t node=noNode)const noexcept{return std::find(selectionItems_.begin(),selectionItems_.end(),SelectionItem{id,node})!=selectionItems_.end();}
    bool isSelected(Object::Id id)const noexcept{return std::find(selectedIds_.begin(),selectedIds_.end(),id)!=selectedIds_.end();}
    Object* selectionRoot(Object* object) noexcept {
        if(object&&object->meshRenderer&&object->meshRenderer->terrainOwner)if(auto* root=findObject(object->meshRenderer->terrainOwner))return root;
        for(std::size_t n=0;object&&object->parentId()&&n<objectCount();++n){auto* p=findObject(object->parentId());if(!p)break;object=p;}
        return object;
    }
    bool boxSelectable(Object* object) {
        return object&&!object->multiSelectionDisabled();
    }
    void selectObjects(const std::vector<Object::Id>& ids) {
        std::vector<Object::Id> valid;
        for(auto id:ids)if(auto* source=findObject(id);boxSelectable(source))if(auto* o=selectionRoot(source);boxSelectable(o)&&std::find(valid.begin(),valid.end(),o->id())==valid.end())valid.push_back(o->id());
        if(valid.empty()&&ids.size()==1)if(auto* object=findObject(ids.front());object&&!boxSelectable(object))valid.push_back(object->id());
        hierarchySelection_=false;++selectionRevision_;selectedIds_=std::move(valid);selectedId_=selectedIds_.empty()?0:selectedIds_.back();selectedNode_=noNode;
        selectionItems_.clear();for(auto id:selectedIds_)selectionItems_.push_back({id,noNode});
    }
    void selectHierarchyItems(const std::vector<SelectionItem>& items) {
        std::vector<SelectionItem> valid;
        for(auto item:items)if(auto* object=findObject(item.id);object&&(item.node==noNode||(object->assembly&&item.node<object->assembly->parts().size()))&&std::find(valid.begin(),valid.end(),item)==valid.end())valid.push_back(item);
        for(std::size_t depth=0;valid.size()>1&&depth<objectCount();++depth) {
            bool children=false,mixed=false;
            for(auto item:valid){const auto* object=findObject(item.id);const auto owner=item.node!=noNode?item.id:object->parentId();
                if(owner)children=true;else mixed=true;
            }
            if(!children||!mixed)break;
            std::vector<SelectionItem> promoted;
            for(auto item:valid){const auto* object=findObject(item.id);if(item.node!=noNode)item.node=noNode;else if(object->parentId())item.id=object->parentId();
                if(std::find(promoted.begin(),promoted.end(),item)==promoted.end())promoted.push_back(item);
            }
            valid=std::move(promoted);
        }
        hierarchySelection_=true;++selectionRevision_;selectionItems_=std::move(valid);selectedIds_.clear();
        for(auto item:selectionItems_)if(std::find(selectedIds_.begin(),selectedIds_.end(),item.id)==selectedIds_.end())selectedIds_.push_back(item.id);
        selectedId_=selectionItems_.empty()?0:selectionItems_.back().id;selectedNode_=selectionItems_.empty()?noNode:selectionItems_.back().node;
    }
    void selectHierarchyObjects(const std::vector<Object::Id>& ids,std::size_t node=noNode) {
        std::vector<SelectionItem> items;for(auto id:ids)items.push_back({id,ids.size()==1?node:noNode});selectHierarchyItems(items);
    }
    void toggleObjects(const std::vector<Object::Id>& ids) {
        std::vector<Object::Id> next,seen;
        for(auto id:selectedIds_)if(boxSelectable(findObject(id)))next.push_back(id);
        for(auto id:ids)if(auto* source=findObject(id);boxSelectable(source))if(auto* o=selectionRoot(source);boxSelectable(o)&&std::find(seen.begin(),seen.end(),o->id())==seen.end()) {
            seen.push_back(o->id());auto it=std::find(next.begin(),next.end(),o->id());if(it==next.end())next.push_back(o->id());else next.erase(it);
        }
        selectObjects(next);
    }
    static constexpr std::size_t noNode=static_cast<std::size_t>(-1);
    std::size_t selectedNode() const noexcept {return selectedNode_;}
    std::size_t selectedModelNode() noexcept {
        auto* object=selectedObject();
        return object&&object->assembly&&selectedNode_<object->assembly->parts().size()?
            object->assembly->parts()[selectedNode_].node:noNode;
    }
    void selectNode(Object* object,std::size_t node) noexcept {
        selectObject(object);
        if(mouseTool_!=MouseTool::BoxSelect&&object&&selectedId_==object->id()&&object->assembly&&node<object->assembly->parts().size())selectedNode_=node;if(selectedNode_!=noNode&&!selectionItems_.empty())selectionItems_.back().node=selectedNode_;
    }
    void selectActor(const physx::PxRigidActor* actor) noexcept {
        Scene::selectObject(nullptr);
        for(const auto& item:objects_)if(item->ownsActor(actor)) {
            Scene::selectObject(item.get());
            if(item->assembly)for(std::size_t i=0;i<item->assembly->parts().size();++i)
                if(item->assembly->parts()[i].body->GetActor()==actor){selectedNode_=i;selectionItems_.back().node=i;break;}
            break;
        }
    }
    [[nodiscard]] Object* findObject(Object::Id id) noexcept {
        if(!id)return nullptr; // Zero is the no-object/no-parent sentinel.
        if(objectCount()==objects_.size()){const auto found=objectIndex_.find(id);return found==objectIndex_.end()?nullptr:found->second;}
        for(std::size_t i=0;i<objectCount();++i) {
            auto* object=objectAt(i);
            if(object && object->id()==id) return object;
        }
        return nullptr;
    }
    virtual bool canLaunchSoftBody(ModelType,glm::vec3,float) { return true; }
    virtual Object* spawnSoftBody(ModelType,glm::vec3,glm::vec3,float,float) { return nullptr; }
    virtual Object* spawnPrefab(std::string_view,glm::vec3,float,bool=true) { return nullptr; }
    void detachObject(Object& object) {
        if(manipulatingObject())throw std::logic_error("Finish the active tool operation before detaching.");
        if(findObject(object.id())!=&object||!object.parentId())return;
        const auto world=object.transform();object.parentId_=0;object.parent_=nullptr;object.setTransform(world);resolveParents();
    }
    Object& detachNode(Object& parent,std::size_t index) {
        if(manipulatingObject())throw std::logic_error("Finish the active tool operation before detaching.");
        if(findObject(parent.id())!=&parent||!parent.assembly||index>=parent.assembly->parts().size()||
           !parent.meshRenderer||!parent.meshRenderer->importedModel)throw std::invalid_argument("No imported child selected.");
        parent.assembly->sync();
        const auto& part=parent.assembly->parts()[index];
        const auto& source=*parent.meshRenderer;
        auto remaining=std::make_shared<ModelData>(*source.importedModel);
        auto detached=std::make_shared<ModelData>();
        detached->animation=source.importedModel->animation;
        const auto animationWorld=parent.matrix()*source.importedModel->animationTransform;
        const auto group=parent.assembly->attachedGroup(index);
        const bool grouped=group.size()>1;
        if(grouped)detached->nodes=source.importedModel->nodes;
        detached->vertices=source.importedModel->nodes.at(part.node).mesh->vertices;
        detached->indices=source.importedModel->nodes.at(part.node).mesh->indices;
        for(auto& v:detached->vertices)v.position=glm::vec3(part.meshTransform*glm::vec4(v.position,1));
        auto object=std::make_unique<Object>(part.name);
        object->meshRenderer=std::make_unique<MeshRenderer>(source);
        auto& mesh=*object->meshRenderer;mesh.materialSlots.clear();
        if(auto* pose=source.pose()){mesh.animator.seek=pose->time;++mesh.animator.seekSerial;}
        mesh.animationPose.reset();
        std::vector<MaterialSlot> remainingMaterials;
        remaining->parts.clear();
        for(std::size_t i=0;i<source.importedModel->parts.size();++i) {
            auto importedPart=source.importedModel->parts[i];
            auto slot=i<source.materialSlots.size()?source.materialSlots[i]:MaterialSlot{importedPart.material,importedPart.color,source.surface};
            const bool included=std::any_of(group.begin(),group.end(),[&](std::size_t n){return parent.assembly->parts()[n].node==importedPart.node;});
            if(included) {
                if(!grouped){importedPart.transform=part.meshTransform;importedPart.node=0;}
                detached->parts.push_back(std::move(importedPart));mesh.materialSlots.push_back(std::move(slot));
            } else {remaining->parts.push_back(std::move(importedPart));remainingMaterials.push_back(std::move(slot));}
        }
        mesh.importedModel=detached;
        objects_.reserve(objects_.size()+1);
        if(grouped)object->assembly=parent.assembly->detachGroup(index,object->body);
        else object->body=parent.assembly->detach(index);
        if(mesh.importedModel->animation)
            detached->animationTransform=glm::inverse(object->matrix())*animationWorld;
        parent.meshRenderer->importedModel=std::move(remaining);
        parent.meshRenderer->materialSlots=std::move(remainingMaterials);
        if(parent.meshRenderer->importedModel->parts.empty())parent.meshRenderer.reset();
        if(parent.assembly->parts().empty()) {
            const auto transform=parent.transform();
            parent.assembly.reset();
            parent.body.reset();
            parent.setTransform(transform);
        }
        auto& result=addObject(std::move(object));selectObject(&result);return result;
    }
    virtual void cancelPrefabPreview() noexcept {}
    virtual bool previewPrefab(std::string_view,float,float,int,int) { return false; }
    virtual bool dropPrefab(std::string_view,float,float,int,int) { return false; }
    virtual bool destroyObject(Object::Id id) {
        std::vector<Object::Id> children;for(const auto& object:objects_)if(object->parentId()==id||(object->id()!=id&&object->meshRenderer&&object->meshRenderer->terrainOwner==id))children.push_back(object->id());
        for(auto child:children)destroyObject(child);
        const auto it=std::find_if(objects_.begin(),objects_.end(),[id](const auto& object){return object->id()==id;});
        if(it==objects_.end())return false;
        std::erase_if(selectionItems_,[&](auto item){return item.id==id;});std::erase(selectedIds_,id);if(selectedId_==id){selectedId_=selectionItems_.empty()?0:selectionItems_.back().id;selectedNode_=selectionItems_.empty()?noNode:selectionItems_.back().node;}++selectionRevision_;
        if(activeCameraId_==id)activeCameraId_=0;
        if(activeLightId_==id)activeLightId_=0;
        objectIndex_.erase(id);objects_.erase(it);++objectRevision_;return true;
    }
    virtual bool loadScript(const std::filesystem::path&) { return false; }
    virtual void stopScript() noexcept {}
    virtual const std::string& scriptError() const noexcept { static const std::string empty; return empty; }
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    void updateAnimations(float dt){for(const auto& object:objects_)if(object->meshRenderer)object->meshRenderer->pose(paused()?0.f:dt);}
    virtual void update(float deltaTime) { (void)deltaTime; }
    virtual void render(float time,int width,int height) = 0;
protected:
    // unique_ptr 保证增加、删除其他对象时，对象和组件地址仍然稳定。
    std::vector<std::unique_ptr<Object>> objects_;
    std::uint64_t selectionRevision_=0;
    Object::Id selectedId_=0;
    std::vector<Object::Id> selectedIds_;
    std::vector<SelectionItem> selectionItems_;bool hierarchySelection_=false;
private:
    std::unordered_map<Object::Id,Object*> objectIndex_;
    std::uint64_t objectRevision_=0;
    inline static std::uint64_t nextEditorIdentity_=0;
    const std::uint64_t editorIdentity_=++nextEditorIdentity_;
    std::size_t selectedNode_=noNode;
    Object::Id activeCameraId_=0,activeLightId_=0;
    MouseOptions mouseOptions_;
    TerrainEditorSettings terrainEditor_;
    MouseTool mouseTool_=MouseTool::Drag;
    bool toolsVisible_=true,showIcons_=true;
    RenderSettings renderSettings_;
    bool wireframe_=false,paused_=false;
};
} // namespace engine
