#pragma once
#include "Rendering/Graphics/RenderCommon.h"
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Scene/Object.h"
#ifdef ENGINE_BLAST
#include "Physics/Blast/BlastRuntime.h"
#endif
#include "Scene/SpecialObjectType.h"
#include "Diagnostics/RasterDiagnostics.h"
#include "Rendering/TerrainRaycast.h"
#include "Rendering/SceneRenderResources.h"
#include <filesystem>
#include "Rendering/Graphics/RenderSettingsLayers.h"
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
    virtual void surfacePointer(Object::Id,glm::vec3,glm::vec3,bool,bool){}
    virtual PhysicsWorld* editorPhysicsWorld() noexcept {return nullptr;}
    virtual std::pair<Object::Id,Object::Id> editorDefaults() const noexcept {return {};}
    virtual void restoreEditorDefaults(std::pair<Object::Id,Object::Id>) noexcept {}
    std::uint64_t editorIdentity() const noexcept {return editorIdentity_;}
    std::uint64_t objectRevision() const noexcept {return objectRevision_;}
    void setMouseTool(MouseTool tool,bool visible) noexcept { if(tool!=mouseTool_||!visible)terrainEditor_.editing=false;const bool enteringBox=tool==MouseTool::BoxSelect&&mouseTool_!=tool;mouseTool_=tool; toolsVisible_=visible;if(enteringBox)selectObjects(selectedIds_); }
    MouseTool mouseTool() const noexcept { return mouseTool_; }
    bool toolsVisible() const noexcept { return toolsVisible_; }
    void setShowIcons(bool visible) noexcept { showIcons_=visible; }
    bool showIcons() const noexcept { return showIcons_&&!playerView(); }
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
    virtual std::uint64_t shadowTriangleCount()const{return 0;}
    virtual std::uint64_t triangleCount()const{return 0;}
    virtual bool rayTracingHardwareSupported(){return false;}
    virtual bool rayTracingHardwareActive()const noexcept{return false;}
    virtual void setRayTracingDiagnostics(bool){}
    virtual std::vector<double> rayTracingDebugSamples()const{return {};}
    virtual std::string rasterDebugText()const{return {}; }
    virtual RasterDiagnostics::Sample rasterDebugFrame()const noexcept{return {}; }
    virtual std::string rayTracingDebugText()const{return "光追调试信息不可用";}
    virtual std::string rayTracingStatus()const{return {};}
    virtual Object::Id heldRigid()const noexcept{return 0;}
    virtual bool manipulatingObject() const noexcept { return false; }
    void setTerrainPomShadowsDefault(bool enabled) { renderOverrides_["terrainPomShadows"]=enabled; }
    bool terrainPomShadowsDefault() const { return renderOverrides_.value("terrainPomShadows",false); }
    const nlohmann::json& renderOverrides()const noexcept{return renderOverrides_;}
    void setRenderOverrides(const nlohmann::json& patch){RenderSettingsCodec::validate(patch);renderOverrides_=patch;}
    void setRenderSettings(const RenderSettings& settings) {
        // Broadcast on transitions only. Individual material edits remain possible.
        const bool sync=!settings.wireframe &&
            (settings.particleVoxels!=renderSettings_.particleVoxels || renderSettings_.wireframe);
        if(sync)for(auto& o:objects_){
            if(o->particleGenerator.empty())continue;
            if(auto* type=particleGeneratorType(o->particleGenerator);type&&type->setDisplayMode)
                type->setDisplayMode(*o,settings.particleVoxels);
        }
        renderSettings_=settings;
    }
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
        for(const auto& object:objects_)object->childCount_=0;
        for(const auto& object:objects_){
            object->parent_=object->parentId_?findObject(object->parentId_):nullptr;
            if(object->parent_)++object->parent_->childCount_;
        }
    }
    std::vector<Object*> descendants(Object::Id id) const {
        std::vector<Object*> result;
        for(const auto& object:objects_)if(object->parentId()==id||(object->id()!=id&&object->meshRenderer&&object->meshRenderer->terrainOwner==id)){result.push_back(object.get());auto nested=descendants(object->id());result.insert(result.end(),nested.begin(),nested.end());}
        return result;
    }
    // Keep selection on the hierarchy, but attach the mouse spring to its physical base.
    Object* physicsDragTarget(Object* selected,Object* hit) noexcept {
        if(selected->groupKind()!=Object::GroupKind::Hierarchy)return selected;
        for(auto* o=hit;o;o=o->parent_){
            if(o->fixedBaseId){
                auto* base=findObject(o->fixedBaseId);
                if(base&&base->parent_==o&&base->body&&!base->assembly&&!base->softBody)return base;
            }
            if(o==selected)break;
        }
        return selected;
    }
    void syncFixedJoints() {
        auto* world=editorPhysicsWorld();
        if(!world)return;
        std::vector<RigidBody*> members;
        for(auto& owner:objects_){
            auto& group=owner->fixedGroup_;
            if(!owner->fixedBaseId){group.reset();continue;}
            auto* base=findObject(owner->fixedBaseId);
            const auto eligible=[&](const Object* o){
                return o&&o->parent_==owner.get()&&o->body&&!o->assembly&&!o->softBody&&o->body->simulationActor()->getScene();
            };
            if(!eligible(base)){group.reset();continue;}
            members.clear();members.push_back(base->body.get());
            for(auto& o:objects_)if(o.get()!=base&&eligible(o.get()))members.push_back(o->body.get());
            if(members.size()<2||std::none_of(members.begin(),members.end(),[](const RigidBody* body){
                return body->GetActor()->is<physx::PxRigidDynamic>()!=nullptr;
            })){group.reset();continue;}
            if(group&&group->matches(members))continue;
            group.reset();
            std::uint64_t maxFamily=0;
            for(auto& o:objects_)o->forEachCollisionBody([&](const RigidBody& body){maxFamily=std::max(maxFamily,body.collisionFamily());});
            group=FixedJointGroup::bind(*world,members,owner->matrix(),PrefabAssembly::newCollisionFamily(maxFamily));
        }
    }
    void followFixedJoints() {
        for(auto& owner:objects_)if(owner->fixedJointCount()){
            owner->fixedGroup_->project();
            if(owner->groupKind()==Object::GroupKind::Hierarchy)
                owner->setTransform(Object::fromMatrix(owner->fixedGroup_->matrix()));
        }
    }
    // Ordinary children inherit the matrix, but physics actors store a world pose.
    // Apply the editor delta once, never during archive restore or physics updates.
    void setEditorTransform(Object& root,const Transform& next) {
        if(root.groupKind()!=Object::GroupKind::Hierarchy){
            root.setTransform(next);return;
        }
        const auto before=root.transform();
        if(glm::any(glm::lessThanEqual(before.scale,glm::vec3(0)))||
           glm::any(glm::lessThanEqual(next.scale,glm::vec3(0))))throw std::invalid_argument("Group scale must be positive.");
        const auto delta=next.matrix()*glm::inverse(before.matrix());
        const bool rotate=next.rotationDegrees!=before.rotationDegrees;
        const bool resize=next.scale!=before.scale;
        struct Edit {Object* child;Transform oldPose,newPose;};
        std::vector<Edit> edits;
        for(auto* child:descendants(root.id())){
            if(!child->body&&!child->softBody)continue;
            if(child->meshRenderer&&(child->meshRenderer->groundSlab||child->meshRenderer->terrainEnabled))continue;
            const auto pose=child->transform();
            auto target=pose;
            if(rotate||resize){
                target=Object::fromMatrix(delta*pose.matrix());
                if(!resize)target.scale=pose.scale;
            }else target.position+=next.position-before.position;
            edits.push_back({child,pose,target});
        }
        std::size_t applied=0;
        try {
            for(auto& edit:edits){++applied;edit.child->setTransform(edit.newPose);}
            root.setTransform(next);
        }catch(...){
            while(applied){auto& edit=edits[--applied];edit.child->setTransform(edit.oldPose);}
            throw;
        }
    }
    // Prepare every actor before removing any rigid body. A failure leaves the
    // source assembly intact; temporary actors/resources are destroyed normally.
    virtual std::vector<Object::Id> convertToSoft(Object& source,unsigned resolution=4) {
        if(resolution<4||resolution>12)throw std::invalid_argument("Soft precision must be 4..12.");
        auto* world=editorPhysicsWorld();
        if(!world||!world->UsesGpu())throw std::runtime_error("Switch physics to GPU before converting imported models.");
        if(findObject(source.id())!=&source||!source.body||!source.meshRenderer||!source.meshRenderer->importedModel)
            throw std::invalid_argument("Select the imported rigid model root to convert.");
        const auto& renderer=*source.meshRenderer;const auto model=renderer.importedModel;
        if(model->animation)throw std::runtime_error("Animated/skinned models cannot be converted yet.");
        if(source.assembly)source.assembly->sync();
        struct PreparedNode {std::string name;std::unique_ptr<MeshRenderer> meshRenderer;std::shared_ptr<SoftBody> softBody;std::shared_ptr<const SoftBody::Snapshot> softRestState;std::optional<RigidBody::Properties> rigidParameters;};
        std::vector<std::unique_ptr<PreparedNode>> prepared;
        const auto count=source.assembly?source.assembly->parts().size():std::size_t(1);
        for(std::size_t n=0;n<count;++n) {
            const auto* part=source.assembly?&source.assembly->parts()[n]:nullptr;
            const auto node=part?part->node:std::size_t(-1);
            const auto properties=part?part->body->GetProperties():source.body->GetProperties();
            const auto matrix=part?part->meshTransform:glm::mat4(1);
            auto data=std::make_shared<ModelData>();std::vector<MaterialSlot> materials;
            const auto append=[&](const ImportedPart& original,const glm::mat4& transform,const MaterialSlot& material){
                auto mesh=std::make_shared<ModelData>(*original.mesh);mesh->parts.clear();mesh->nodes.clear();mesh->animation.reset();
                bakePartGeometry(*mesh,transform);
                const auto base=static_cast<std::uint32_t>(data->vertices.size());data->vertices.insert(data->vertices.end(),mesh->vertices.begin(),mesh->vertices.end());for(auto i:mesh->indices)data->indices.push_back(i+base);
                auto copy=original;copy.mesh=mesh;copy.transform=glm::mat4(1);copy.node=0;copy.skin=-1;data->parts.push_back(std::move(copy));materials.push_back(material);
            };
            for(std::size_t i=0;i<model->parts.size();++i){const auto& p=model->parts[i];if(part&&p.node!=node)continue;
                append(p,part?matrix:matrix*p.transform,i<renderer.materialSlots.size()?renderer.materialSlots[i]:MaterialSlot{p.material,p.color,renderer.surface});}
            if(model->parts.empty()){ImportedPart p;p.mesh=model;append(p,matrix,{renderer.material,renderer.color,renderer.surface});}
            if(data->vertices.empty())continue;
            const auto label=part?part->name:source.name;
            try {
                auto object=std::make_unique<PreparedNode>();object->name=label;
                object->meshRenderer=std::make_unique<MeshRenderer>(renderer);auto& target=*object->meshRenderer;target.importedModel=data;target.materialSlots=std::move(materials);target.animationPose.reset();target.model=ModelType::Imported;target.modelLabel=label;
                object->rigidParameters=properties;
                object->softBody=std::make_shared<SoftBody>(*world,ModelType::Imported,properties.position,properties.velocity,1.f,properties.isStatic?0.f:properties.mass,resolution,data);
                object->softBody->SetTransform(properties.position,properties.rotationDegrees,properties.scale);
                if(properties.mass>0)object->softBody->SetMass(properties.mass);
                object->softBody->SetMaterial(10.f,.35f);
                object->softBody->SetStatic(properties.isStatic);
                object->softBody->SetLinearDamping(properties.linearDamping);object->softBody->SetDynamicFriction(properties.dynamicFriction);

                object->softRestState=std::make_shared<SoftBody::Snapshot>(object->softBody->capture());
                prepared.push_back(std::move(object));
            }catch(const std::exception& e){throw std::runtime_error("Convert "+label+": "+e.what());}
        }
        if(prepared.empty())throw std::runtime_error("Imported model contains no convertible meshes.");
        std::vector<SoftBody*> bodies;std::vector<std::pair<std::size_t,std::size_t>> authored;
        for(const auto& object:prepared)bodies.push_back(object->softBody.get());
        if(source.assembly)for(const auto& part:source.assembly->parts())if(!part.fixedParent.empty()) {
            auto child=prepared.size(),parent=prepared.size();
            for(std::size_t i=0;i<prepared.size();++i){if(prepared[i]->name==part.name)child=i;if(prepared[i]->name==part.fixedParent)parent=i;}
            if(child<prepared.size()&&parent<prepared.size())authored.emplace_back(child,parent);
        }
        std::vector<SoftBody::AssemblyHinge> hinges;
        if(source.assembly)for(const auto& part:source.assembly->parts())if(part.hinge){
            const auto child=std::find_if(prepared.begin(),prepared.end(),[&](const auto& object){return object->name==part.name;});
            if(child==prepared.end())throw std::runtime_error("Missing soft hinge child.");
            hinges.push_back({static_cast<std::size_t>(child-prepared.begin()),source.body->GetActor()->getGlobalPose()*(part.joint?part.joint->parentFrame():HingeJoint::frame(part.hinge->parent)),part.body->GetActor()->getGlobalPose()*(part.joint?part.joint->childFrame():HingeJoint::frame(part.hinge->child)),part.joint?part.joint->lowerDegrees():part.hinge->lowerDegrees,part.joint?part.joint->upperDegrees():part.hinge->upperDegrees});
        }
        std::shared_ptr<SoftBody> anchor;
        if(source.assembly){
            // Apply whole-object forces through the main support, not the
            // first imported node (which may be foliage or a hinged part).
            std::vector<bool> movable(prepared.size(),false);
            for(const auto& hinge:hinges)movable[hinge.child]=true;
            bool changed=true;
            while(changed){changed=false;for(auto [a,b]:authored)if(movable[a]!=movable[b]){movable[a]=movable[b]=true;changed=true;}}
            std::size_t support=prepared.size();
            for(std::size_t i=0;i<prepared.size();++i){
                if(movable[i])continue;
                if(support==prepared.size()||prepared[i]->softBody->GetMass()>prepared[support]->softBody->GetMass())support=i;
            }
            if(support==prepared.size())throw std::runtime_error("Soft assembly has no supporting mesh.");
            const auto& main=*prepared[support];
            anchor=std::make_shared<SoftBody>(*world,ModelType::Imported,main.softBody->GetPosition(),glm::vec3(0),1.f,1.f,resolution,main.meshRenderer->importedModel);
            anchor->SetTransform(main.softBody->GetPosition(),main.softBody->GetRotation(),main.softBody->GetScaleXYZ());
            bodies.insert(bodies.begin(),anchor.get());for(auto& pair:authored){++pair.first;++pair.second;}authored.push_back({0,support+1});for(auto& hinge:hinges)++hinge.child;
        }
        SoftBody::ConnectAssembly(bodies,authored,hinges,anchor?std::optional<std::size_t>(0):std::nullopt);
        if(!source.assembly) {
            source.rigidCollision=source.body->captureCollision();
            selectObject(nullptr);source.rigidParameters=source.body->GetProperties();source.body.reset();source.meshRenderer=std::move(prepared.front()->meshRenderer);
            source.softRestState=prepared.front()->softRestState;source.softBody=std::move(prepared.front()->softBody);selectHierarchyObjects({source.id()});return {source.id()};
        }
        if(prepared.size()!=source.assembly->parts().size())throw std::runtime_error("Assembly contains an empty mesh node.");
        selectObject(nullptr);
        auto& parts=source.assembly->parts();
        for(std::size_t i=0;i<parts.size();++i){auto& part=parts[i];part.joint.reset();part.fixed.reset();part.softCache=prepared[i]->softBody;part.softRest=prepared[i]->softRestState;part.soft=true;part.body->SetSceneEnabled(false);}
        source.assembly->setSoftAnchor(std::move(anchor));
        selectHierarchyObjects({source.id()});return {source.id()};
    }

    // -1 means mixed, -2 means no physical descendants.
    int physicsStaticState(const Object& source,std::size_t node=static_cast<std::size_t>(-1)) const;
    void setPhysicsStatic(Object& source,bool value,std::size_t node=static_cast<std::size_t>(-1));
    int physicalType(const Object& source,std::size_t node=static_cast<std::size_t>(-1)) const;
    virtual void setPhysicsType(Object& source,bool soft,std::size_t node=static_cast<std::size_t>(-1));
    static bool breakable(const Object& o,std::size_t node=noNode){
        if(!o.specialData.contains("fracture"))return false;
        const auto& cfg=o.specialData.at("fracture");
        if(node==noNode)return cfg.value("body",false);
        if(!o.assembly||node>=o.assembly->parts().size())return false;
        return cfg.contains(std::to_string(o.assembly->parts()[node].node));
    }
    void choosePhysics(Object& object,int type,std::size_t node=noNode);
#ifdef ENGINE_BLAST
    fracture::Cache fractureCache;
    // Indexed by the imported node, never by its compacted assembly index.
    // Immutable actor snapshots survive history copies and subtree transfers.
    struct MemberDamage {
        std::shared_ptr<fracture::Asset> asset;
        std::shared_ptr<const fracture::Family::Snapshot> saved;
        std::shared_ptr<const fracture::Fragment> fragment;
        fracture::Impact pending;
        bool exhausted=false;
    };
    struct BreakState {
        std::map<size_t,MemberDamage> members;
        std::shared_ptr<fracture::Asset> asset;
        const ModelData* source=nullptr;
        ModelType type=ModelType::Count;
        fracture::Impact pending;
        std::shared_ptr<const fracture::Fragment> fragment;
        std::shared_ptr<fracture::Family> family;
        NvBlastActor* actor=nullptr;
        glm::vec3 origin{0};
        std::unordered_map<std::size_t,unsigned> partNodes;
        std::unordered_map<unsigned,unsigned> parents;
        float attachmentDamage=0;
        unsigned generation=0;
        void begin(const std::vector<glm::vec3>& centers,const std::vector<BlastEdge>& edges){
            family=std::make_shared<fracture::Family>(centers,edges);
            actor=family->first;
        }
    };
    std::unordered_map<Object::Id,BreakState> fractureStates;
    std::string fractureError;
    Object::Id fractureErrorOwner=0;
    void prepareFractures();
    virtual void consumeFractureDrag(Object::Id){}
    // The editor commits only successful topology changes, never every contact.
    virtual std::function<void()> beginFractureEdit(Object&){return {};}
    void applyFractures();
    void splitBody(Object&,const fracture::Asset&,const fracture::Impact&,size_t=noNode);
    void queueMember(Object&,size_t,const fracture::Impact&);
#endif
    void makeRigid(Object& object,std::unique_ptr<RigidBody> preserved={});
    void makeSoft(Object& object);

    Object& createObject(std::string name) { return addObject(std::make_unique<Object>(std::move(name))); }
    const auto& particleGeneratorTypes()const noexcept{return particleGeneratorTypes_;}
    const ParticleGeneratorType* particleGeneratorType(std::string_view id)const noexcept{
        for(const auto& type:particleGeneratorTypes_)if(type.id==id)return &type;
        return nullptr;
    }
    void registerParticleGenerator(ParticleGeneratorType type){
        if(type.id.empty()||type.id.size()>128||type.name.empty()||!type.create||
           particleGeneratorType(type.id)||specialObjectType(type.id))
            throw std::invalid_argument("Invalid or duplicate particle generator");
        particleGeneratorTypes_.push_back(std::move(type));
    }
    Object& createParticleGenerator(std::string_view id,glm::vec3 position){
        const auto* type=particleGeneratorType(id);
        if(!type)throw std::invalid_argument("Unknown particle generator");
        const auto typeId=type->id;const auto create=type->create;
        auto object=create(*this,position);
        if(!object)throw std::runtime_error("Particle generator factory returned no object");
        object->particleGenerator=typeId;
        if(renderSettings_.particleVoxels)
            if(auto* def=particleGeneratorType(typeId);def&&def->setDisplayMode)def->setDisplayMode(*object,true);
        return addObject(std::move(object));
    }
    const ObjectTypeDefinition* typeDefinition(const Object& object)const noexcept{
        if(!object.particleGenerator.empty())return particleGeneratorType(object.particleGenerator);
        return specialObjectType(object.specialType);
    }
    nlohmann::json particleGeneratorAction(Object& object,const std::string& action){
        const auto* type=particleGeneratorType(object.particleGenerator);
        if(!type||!type->actions.contains(action))throw std::invalid_argument("Particle action unavailable");
        const auto invoke=type->actions.at(action);return invoke(*this,object,nlohmann::json::object());
    }
    void registerSpecialObjectType(SpecialObjectType type) {
        if(type.id.empty()||type.id.size()>128||type.name.empty()||specialObjectType(type.id)||particleGeneratorType(type.id)||!type.create)throw std::invalid_argument("Invalid or duplicate scene special type");
        specialObjectTypes_.push_back(std::move(type));
    }
    const SpecialObjectType* specialObjectType(std::string_view id)const noexcept {for(const auto& type:specialObjectTypes_)if(type.id==id)return &type;return nullptr;}
    const std::vector<SpecialObjectType>& specialObjectTypes()const noexcept{return specialObjectTypes_;}
    void clearSpecialObjectTypes()noexcept{specialObjectTypes_.clear();}
    Object& createSpecialObject(std::string_view id,std::string name={},glm::vec3 position={0,2,0}) {
        const auto* type=specialObjectType(id);if(!type)throw std::invalid_argument("Special type is not registered in this scene");
        const auto typeId=type->id;const auto create=type->create;auto object=create(*this,position);if(!object)throw std::runtime_error("Special object factory returned no object");
        object->specialType=typeId;if(!name.empty())object->name=std::move(name);return addObject(std::move(object));
    }
    void restoreSpecialObject(Object& object) {if(const auto* type=typeDefinition(object);type&&type->restore){const auto restore=type->restore;restore(*this,object);}}
    nlohmann::json specialObjectAction(Object& object,const std::string& action,const nlohmann::json& args=nlohmann::json::object()) {
        const auto* type=specialObjectType(object.specialType);if(!type||!type->actions.contains(action))throw std::invalid_argument("Scene special action is unavailable");
        const auto invoke=type->actions.at(action);return invoke(*this,object,args);
    }
    void updateSpecialObjects(float dt) {
        std::vector<Object::Id> ids;for(const auto& object:objects_)if(object->hasTypeDefinition())ids.push_back(object->id());
        for(auto id:ids)if(auto* object=findObject(id)){const auto* type=typeDefinition(*object);if(type&&type->update){const auto update=type->update;update(*this,*object,dt);}}
    }
    Object& createBatchGenerator(std::string name="批量生成器",glm::vec3 position={0,2,0}) {
        auto object=std::make_unique<Object>(std::move(name));object->batchGenerator.emplace();
        Transform transform;transform.position=position;transform.scale=BatchGeneratorSettings::defaultScale;object->setTransform(transform);
        return addObject(std::move(object));
    }
    Object& createPlayer(std::string name="玩家",glm::vec3 position={0,2,0}) {
        auto* world=editorPhysicsWorld();if(!world)throw std::runtime_error("Scene physics unavailable");auto object=std::make_unique<Object>(std::move(name));object->player=std::make_unique<PlayerController>(*world,PlayerControllerSettings{},position);object->meshRenderer=std::make_unique<MeshRenderer>();object->meshRenderer->model=ModelType::Capsule;object->meshRenderer->color={.55f,.15f,.8f};object->meshRenderer->importedModel=object->player->surface();auto transform=object->transform();transform.position=position;object->setTransform(transform);return addObject(std::move(object));
    }
    virtual Object::Id playerView()const noexcept{return 0;}
    virtual const SceneCamera* playerViewSourceCamera()const noexcept{return nullptr;}
    virtual bool setPlayerView(Object::Id){return false;}
    virtual bool releasePlayerCursor(){return false;}
    virtual bool playerMouseCaptured()const noexcept{return false;}
    virtual void handlePlayerInput(Input&,float,bool,bool){}
    Object& createCamera(std::string name="Camera") {
        auto value=std::make_unique<Object>(std::move(name));
        value->camera=std::make_unique<SceneCamera>();
        auto* current=camera();
        if(current){
            auto& next=*value->camera;
            next.position=current->position+current->forward()*3.f;
            next.yaw=current->yaw;next.pitch=current->pitch;next.roll=current->roll;
        }
        auto& created=addObject(std::move(value));
        if(!current)setActiveCamera(created.id());
        return created;
    }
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
    virtual bool hasSolverOverride()const{return false;}
    virtual PhysicsSettings physicsSettings()const{return {};}
    virtual void probeParticleButton(const PhysicsSettings&,bool){}
    virtual std::string physicsLaunchStatus()const{return {};}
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
    void selectActor(const physx::PxRigidActor* actor,const physx::PxShape* shape=nullptr) noexcept {
        if(shape)for(const auto& item:objects_)if(item->body&&item->body->simulationActor()==actor)
            for(auto* s:item->body->compoundShapes())if(s==shape){actor=item->body->GetActor();break;}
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
        if(object.body)object.body->disconnectJoints();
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
        bakePartGeometry(*detached,part.meshTransform);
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
    virtual bool duplicateSelection(){return false;}
    virtual void cancelPrefabPreview() noexcept {}
    virtual bool previewPrefab(std::string_view,float,float,int,int) { return false; }
    virtual bool dropPrefab(std::string_view,float,float,int,int) { return false; }
    void replaceReloadedObject(Object& old,std::unique_ptr<Object> replacement) {
        const auto id=old.id();replacement->id_=id;replacement->name=old.name;replacement->persistentId=old.persistentId;replacement->parentId_=old.parentId_;replacement->parent_=old.parent_;replacement->disableMultiSelection_=old.disableMultiSelection_;
        replacement->childCount_=old.childCount_;
        replacement->pendingChildren_.clear();
        auto* next=replacement.get();
        for(auto& child:objects_)if(child->parentId_==id)child->parent_=next;
        for(auto& item:objects_)if(item.get()==&old){item=std::move(replacement);break;}
        objectIndex_[id]=next;++objectRevision_;++selectionRevision_;selectedNode_=noNode;
        for(auto& item:selectionItems_)if(item.id==id)item.node=noNode;
    }
    virtual bool destroyObject(Object::Id id) {
        std::vector<Object::Id> children;for(const auto& object:objects_)if(object->parentId()==id||(object->id()!=id&&object->meshRenderer&&object->meshRenderer->terrainOwner==id))children.push_back(object->id());
        for(auto child:children)destroyObject(child);
        const auto it=std::find_if(objects_.begin(),objects_.end(),[id](const auto& object){return object->id()==id;});
        if(it==objects_.end())return false;
        if(!(*it)->particleGenerator.empty()){
            const auto* type=particleGeneratorType((*it)->particleGenerator);
            if(type&&type->onDestroy)type->onDestroy(*this,**it);
        }
        std::erase_if(selectionItems_,[&](auto item){return item.id==id;});std::erase(selectedIds_,id);if(selectedId_==id){selectedId_=selectionItems_.empty()?0:selectionItems_.back().id;selectedNode_=selectionItems_.empty()?noNode:selectionItems_.back().node;}++selectionRevision_;
        if(activeCameraId_==id)activeCameraId_=0;
        if(activeLightId_==id)activeLightId_=0;
        if(auto* parent=findObject((*it)->parentId());parent&&parent->childCount_)--parent->childCount_;
#ifdef ENGINE_BLAST
        fractureStates.erase(id);
#endif
        objectIndex_.erase(id);objects_.erase(it);++objectRevision_;return true;
    }
    virtual void relocateScript(const std::filesystem::path&) {}
    std::function<bool()> documentLeaveGuard;
    virtual std::uint64_t documentRevision()const{return 0;}
    virtual std::string documentFingerprint(){return {};}
    virtual bool beginDocumentSave(){return false;}
    virtual bool documentSavePending()const{return false;}
    virtual bool finishDocumentSave(bool=false){return false;}
    virtual void saveDocument(){throw std::runtime_error("This scene has no Lua document.");}
    void setEditing(bool value)noexcept{editing_=value;}
    bool editing()const noexcept{return editing_;}
    virtual bool loadScript(const std::filesystem::path&) { return false; }
    virtual void stopScript() noexcept {}
    virtual const std::string& scriptError() const noexcept { static const std::string empty; return empty; }
    virtual void onEnter() {}
    virtual void onExit() noexcept {}
    void updateAnimations(float dt){for(const auto& object:objects_)if(object->meshRenderer)object->meshRenderer->pose(paused()?0.f:dt);}
    virtual void update(float deltaTime) { (void)deltaTime; }
    struct ParticleStats {
        unsigned water=0,sand=0;
        double waterMs=0,sandMs=0,depth=0,shade=0,passes[9]{};
        bool waterReady=false,sandReady=false;
    };
    virtual bool hasDrawableParticles(){return false;}
    virtual ParticleStats particleStats()const{return {};}
    virtual void drawParticles(const glm::mat4&,const glm::mat4&,unsigned,int,int,glm::vec3,const std::function<void(unsigned)>& = {}){}
    virtual void render(float time,int width,int height) = 0;
protected:
    // unique_ptr 保证增加、删除其他对象时，对象和组件地址仍然稳定。
    std::vector<std::unique_ptr<Object>> objects_;
    std::uint64_t selectionRevision_=0;
    Object::Id selectedId_=0;
    std::vector<Object::Id> selectedIds_;
    std::vector<SelectionItem> selectionItems_;bool hierarchySelection_=false;
private:
    // Only bake flattened copies. Drawable imported parts still carry their local transform.
    static void bakePartGeometry(ModelData& mesh,const glm::mat4& transform){
        const glm::mat3 linear(transform);
        const float det=glm::determinant(linear);
        const auto normals=det!=0?glm::transpose(glm::inverse(linear)):glm::mat3(1);
        for(auto& v:mesh.vertices){
            v.position=glm::vec3(transform*glm::vec4(v.position,1));
            auto normal=normals*v.normal;
            if(glm::dot(normal,normal)>0)v.normal=glm::normalize(normal);
            auto t=linear*glm::vec3(v.tangent);
            t-=v.normal*glm::dot(t,v.normal);
            v.tangent=glm::dot(t,t)>1e-20f?glm::vec4(glm::normalize(t),det<0?-v.tangent.w:v.tangent.w):glm::vec4(0);
        }
        if(det<0)for(std::size_t i=0;i+2<mesh.indices.size();i+=3)
            std::swap(mesh.indices[i+1],mesh.indices[i+2]);
    }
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
    nlohmann::json renderOverrides_=nlohmann::json::object();
    RenderSettings renderSettings_;
    std::vector<ParticleGeneratorType> particleGeneratorTypes_;
    std::vector<SpecialObjectType> specialObjectTypes_;
    bool wireframe_=false,paused_=false,editing_=false;
};
} // namespace engine

#include "Scene/ObjectPhysics.inl"
#include "Scene/Fracture.h"
