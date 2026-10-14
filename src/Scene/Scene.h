#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Object.h"
#include "Rendering/SceneRenderResources.h"
#include <filesystem>
#include <string_view>

namespace engine {
class SceneCamera;
class Input;
class Object;
class Scene {
    friend class EditorState;
public:
    enum class MouseTool { Drag,Move,Rotate,Scale };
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
    void setMouseTool(MouseTool tool,bool visible) noexcept { mouseTool_=tool; toolsVisible_=visible; }
    MouseTool mouseTool() const noexcept { return mouseTool_; }
    bool toolsVisible() const noexcept { return toolsVisible_; }
    void setShowIcons(bool visible) noexcept { showIcons_=visible; }
    bool showIcons() const noexcept { return showIcons_; }
    // 查询可见模型的三角形表面，不使用物理碰撞代理。
    virtual Object* raycastModel(glm::vec3,glm::vec3,float&,std::size_t* part=nullptr) { if(part)*part=noNode;return nullptr; }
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
        for(const auto& object:objects_)object->parent_=object->parentId_?findObject(object->parentId_):nullptr;
    }
    std::vector<Object*> descendants(Object::Id id) const {
        std::vector<Object*> result;
        for(const auto& object:objects_)if(object->parentId()==id){result.push_back(object.get());auto nested=descendants(object->id());result.insert(result.end(),nested.begin(),nested.end());}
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
    virtual void configurePhysics(PhysicsSettings&) {}
    virtual void handleInput(const Input&,bool /*mouseBlocked*/) {}
    [[nodiscard]] virtual std::size_t objectCount() const noexcept { return objects_.size(); }
    [[nodiscard]] virtual Object* objectAt(std::size_t index) noexcept { return index<objects_.size()?objects_[index].get():nullptr; }
    [[nodiscard]] virtual Object* selectedObject() noexcept { return findObject(selectedId_); }
    std::uint64_t selectionRevision()const noexcept{return selectionRevision_;}
    virtual void selectObject(Object* object) noexcept { ++selectionRevision_;selectedId_=object&&findObject(object->id())==object?object->id():0; selectedNode_=noNode; }
    static constexpr std::size_t noNode=static_cast<std::size_t>(-1);
    std::size_t selectedNode() const noexcept {return selectedNode_;}
    std::size_t selectedModelNode() noexcept {
        auto* object=selectedObject();
        return object&&object->assembly&&selectedNode_<object->assembly->parts().size()?
            object->assembly->parts()[selectedNode_].node:noNode;
    }
    void selectNode(Object* object,std::size_t node) noexcept {
        selectObject(object);
        if(object&&selectedId_==object->id()&&object->assembly&&node<object->assembly->parts().size())selectedNode_=node;
    }
    void selectActor(const physx::PxRigidActor* actor) noexcept {
        Scene::selectObject(nullptr);
        for(const auto& item:objects_)if(item->ownsActor(actor)) {
            Scene::selectObject(item.get());
            if(item->assembly)for(std::size_t i=0;i<item->assembly->parts().size();++i)
                if(item->assembly->parts()[i].body->GetActor()==actor){selectedNode_=i;break;}
            break;
        }
    }
    [[nodiscard]] Object* findObject(Object::Id id) noexcept {
        for(std::size_t i=0;i<objectCount();++i) {
            auto* object=objectAt(i);
            if(object && object->id()==id) return object;
        }
        return nullptr;
    }
    virtual Object* spawnPrefab(std::string_view,glm::vec3,float,bool=true) { return nullptr; }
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
        std::vector<Object::Id> children;for(const auto& object:objects_)if(object->parentId()==id)children.push_back(object->id());
        for(auto child:children)destroyObject(child);
        const auto it=std::find_if(objects_.begin(),objects_.end(),[id](const auto& object){return object->id()==id;});
        if(it==objects_.end())return false;
        if(selectedId_==id)selectedId_=0;
        if(activeCameraId_==id)activeCameraId_=0;
        if(activeLightId_==id)activeLightId_=0;
        objects_.erase(it);return true;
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
private:
    inline static std::uint64_t nextEditorIdentity_=0;
    const std::uint64_t editorIdentity_=++nextEditorIdentity_;
    std::size_t selectedNode_=noNode;
    Object::Id activeCameraId_=0,activeLightId_=0;
    MouseOptions mouseOptions_;
    MouseTool mouseTool_=MouseTool::Drag;
    bool toolsVisible_=true,showIcons_=true;
    RenderSettings renderSettings_;
    bool wireframe_=false,paused_=false;
};
} // namespace engine
