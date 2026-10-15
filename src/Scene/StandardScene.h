#pragma once
#include "Scene/Scene.h"
#include "Scene/Prefab.h"
#include "Scripting/LuaScript.h"
#include "Rendering/SceneRenderer.h"
#include "Editor/BoxSelection.h"
#include "Editor/SceneInteraction.h"
#include "Editor/SceneObjectGizmos.h"
#include "Editor/PrefabPlacement.h"
#include "Physics/DebugTools/PhysicsLauncher.h"

namespace engine {
// 通用可运行场景：默认相机和灯光，场景内容及游戏逻辑由 Lua 创建。
class StandardScene : public Scene {
public:
    explicit StandardScene(const std::filesystem::path& shaderPath,const std::filesystem::path& scriptPath={},bool useGpu=true,std::shared_ptr<SceneRenderResources> resources={})
        :renderer_(*this,shaderPath,std::move(resources)),interaction_(*this),placement_(*this,renderer_),scriptPath_(scriptPath) {
        auto prefabPath=scriptPath.parent_path()/"Prefabs.lua";
        if(!scriptPath.empty()&&!std::filesystem::exists(prefabPath))prefabPath=scriptPath.parent_path().parent_path()/"Prefabs.lua";
        if(scriptPath.empty()||!std::filesystem::exists(prefabPath))prefabPath=ShaderAssets::rootFromLighting(shaderPath).parent_path()/"Scripts"/"Prefabs.lua";
        Prefab::ensureLoaded(prefabPath,prefabPath.parent_path().parent_path());
        physics_=std::make_unique<PhysicsWorld>(useGpu);settings_.useGpu=useGpu;
        ensureDefaults();
    }
    void setRenderResources(const std::shared_ptr<SceneRenderResources>& resources) override {renderer_.setRenderResources(resources);}
    void releaseRenderSceneResources() override {renderer_.resetRayTracingScene();}
    ~StandardScene() override { onExit();objects_.clear(); }
    void onEnter() override { if(!loadScript({}))throw std::runtime_error(script_.error()); }
    void onExit() noexcept override {
        placement_.cancel();interaction_.clear();launcher_.reset();script_.stop();Scene::selectObject(nullptr);
        for(const auto& object:objects_)if(object->camera)object->camera->reset();
    }
    void configurePhysics(PhysicsSettings& settings) override {
        if(settings.useGpu!=physics_->UsesGpu()) {
            try {
                auto replacement=std::make_unique<PhysicsWorld>(settings.useGpu);
                clearContents();physics_=std::move(replacement);
                if(!loadScript({}))settings.error=script_.error();else settings.error.clear();
            } catch(const std::exception& error) {
                settings.useGpu=physics_->UsesGpu();settings.error=error.what();
            }
        }
        const auto valid=[](float value,float previous,float low,float high){
            return std::isfinite(value)?std::clamp(value,low,high):previous;
        };
        settings.launchSpeed=valid(settings.launchSpeed,settings_.launchSpeed,0,100);
        settings.launchSize=valid(settings.launchSize,settings_.launchSize,.1f,10);
        settings.launchMass=valid(settings.launchMass,settings_.launchMass,.01f,10000);
        if(settings.error==launchError_)settings.error.clear();
        launchError_=launcher_.error();if(!launchError_.empty())settings.error=launchError_;
        settings.softIterations=std::clamp(settings.softIterations,4u,16u);settings.softResolution=std::clamp(settings.softResolution,4u,12u);
        if(settings.softIterations!=settings_.softIterations||settings.softSelfCollision!=settings_.softSelfCollision||settings.softResolution!=settings_.softResolution)
            for(const auto& object:objects_)if(object->softBody)object->softBody->SetSimulationSettings(settings.softIterations,settings.softSelfCollision);
        settings_=settings;
    }
    Object* raycastModel(glm::vec3 origin,glm::vec3 direction,float& distance,std::size_t* part=nullptr) override {
        Object* nearest=nullptr;glm::vec3 normal;if(part)*part=Scene::noNode;
        for(const auto& object:objects_)if(object->meshRenderer) {
            std::size_t node=Scene::noNode;
            if(renderer_.raycastObject(*object,origin,direction,distance,normal,&node)) {
                nearest=object.get();if(part){*part=Scene::noNode;
                    if(object->assembly)for(std::size_t i=0;i<object->assembly->parts().size();++i)
                        if(object->assembly->parts()[i].node==node){*part=i;break;}
                }
            }
        }
        return nearest;
    }
    std::vector<Object*> boxSelect(glm::vec2 low,glm::vec2 high,glm::vec2 size) override {
        std::vector<Object*> result;if(!camera()||size.x<=0||size.y<=0)return result;
        const auto vp=camera()->projection(size.x/size.y)*camera()->view();
        for(const auto& object:objects_) {
            bool hit=false;
            if(object->meshRenderer)renderer_.visitMeshes(*object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart*){
                const auto bounds=mesh.selectionBounds(matrix);
                if(BoxSelection::intersects(vp,bounds.first,bounds.second,size,low,high))hit=true;
            },true,false);

            if(hit){auto* root=selectionRoot(object.get());if(boxSelectable(root)&&std::find(result.begin(),result.end(),root)==result.end())result.push_back(root);}
        }
        return result;
    }
    std::vector<SelectionItem> boxSelectItems(glm::vec2 low,glm::vec2 high,glm::vec2 size,bool parts) override {
        if(!parts)return Scene::boxSelectItems(low,high,size,false);
        std::vector<SelectionItem> result;if(!camera()||size.x<=0||size.y<=0)return result;
        const auto vp=camera()->projection(size.x/size.y)*camera()->view();
        for(const auto& object:objects_)if(object->meshRenderer&&!object->multiSelectionDisabled())renderer_.visitMeshes(*object,[&](const Mesh& mesh,const glm::mat4& matrix,const ImportedPart* part){
            const auto bounds=mesh.selectionBounds(matrix);if(!BoxSelection::intersects(vp,bounds.first,bounds.second,size,low,high))return;
            SelectionItem item{object->id(),Scene::noNode};
            if(part&&object->assembly)for(std::size_t i=0;i<object->assembly->parts().size();++i)if(object->assembly->parts()[i].node==part->node){item.node=i;break;}
            if(std::find(result.begin(),result.end(),item)==result.end())result.push_back(item);
        },true,false);
        return result;
    }
    bool raycastSurface(glm::vec3 origin,glm::vec3 direction,float& distance) override {
        return raycastModel(origin,direction,distance)!=nullptr;
    }
    void handleInput(const Input& input,bool mouseBlocked) override {
        script_.setInput(input,mouseBlocked,ImGui::GetCurrentContext()&&ImGui::GetIO().WantCaptureKeyboard);
        const auto* payload=ImGui::GetCurrentContext()?ImGui::GetDragDropPayload():nullptr;
        const bool placing=payload&&payload->IsDataType("ENGINE_PREFAB");
        launcher_.handleInput(*this,settings_,input,mouseBlocked||placing);
        interaction_.handleInput(input,mouseBlocked||placing,*physics_);
    }
    void update(float dt) override {
        script_.input(dt);
        if(!paused())script_.update(dt);
        for(const auto& object:objects_)if(object->assembly)object->assembly->sync();
        for(const auto& object:objects_)object->forEachCollisionBody([](RigidBody& body){body.pollCollision();});
        if(paused()!=physicsPaused_) {
            interaction_.releasePhysicsDrag();
            for(const auto& object:objects_)if(object->softBody)object->softBody->StopDrag();
            physics_->ClearAccumulator();physicsPaused_=paused();
        }
        const bool hasSoft=physics_->GetScene().getNbDeformableVolumes()!=0;
        physics_->Update(paused()?0.f:dt,[this](float step){
            for(const auto& object:objects_)if(object->softBody&&object->softBody->IsDragging())object->softBody->UpdateDrag(step);
        },hasSoft);
        for(const auto& object:objects_)if(object->softBody)object->softBody->PrepareFrame();
        placement_.update(*physics_);
        std::vector<Object::Id> invalid;
        for(const auto& object:objects_)if(object->body){
            const auto p=object->body->GetPosition();
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))invalid.push_back(object->id());
        }
        for(const auto& object:objects_)if(object->softBody){
            const auto p=object->softBody->GetPosition();
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||p.y < -30||glm::dot(p,p)>10000)invalid.push_back(object->id());
        }
        for(auto id:invalid)destroyObject(id);
    }
    void render(float,int width,int height) override {
        renderer_.render(*physics_,width,height,placement_.object());SceneObjectGizmos::draw(*this);interaction_.drawMoveGizmo();
    }
    void selectObject(Object* object) noexcept override {
        interaction_.clear();Scene::selectObject(object);
    }
    Object* spawnSoftBody(ModelType type,glm::vec3 position,glm::vec3 velocity,float scale,float mass) override {
        auto object=std::make_unique<Object>(std::string("Soft ")+Object::ModelName(type));
        object->meshRenderer=std::make_unique<MeshRenderer>();object->meshRenderer->model=type;
        switch(type) {
        case ModelType::Box: object->meshRenderer->color={.75f,.18f,.10f};object->meshRenderer->surface={.25f,32};break;
        case ModelType::Plane: object->meshRenderer->color={.55f,.60f,.65f};object->meshRenderer->surface={.05f,8};break;
        case ModelType::Sphere: object->meshRenderer->color={.12f,.35f,.85f};object->meshRenderer->surface={.65f,96};break;
        case ModelType::Cylinder: object->meshRenderer->color={.16f,.60f,.28f};object->meshRenderer->surface={.20f,24};break;
        case ModelType::Cone: object->meshRenderer->color={.85f,.55f,.12f};object->meshRenderer->surface={.15f,16};break;
        case ModelType::Capsule: object->meshRenderer->color={.55f,.22f,.75f};object->meshRenderer->surface={.45f,64};break;
        case ModelType::Torus: object->meshRenderer->color={.12f,.65f,.65f};object->meshRenderer->surface={.50f,64};break;
        case ModelType::TriangularPrism: object->meshRenderer->color={.75f,.18f,.10f};object->meshRenderer->surface={.25f,32};break;
        default: throw std::invalid_argument("Unknown soft model material.");
        }
        object->softBody=std::make_shared<SoftBody>(*physics_,type,position,velocity,scale,mass,settings_.softResolution);
        object->softBody->SetSimulationSettings(settings_.softIterations,settings_.softSelfCollision);
        return &addObject(std::move(object));
    }
    Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool collision=true) override {
        const auto* prefab=Prefab::find(name);if(!prefab)return nullptr;
        if(collision)return &addObject(std::make_unique<Object>(prefab->instantiate(*physics_,position,glm::vec3{size})));
        auto display=*prefab;display.physics.collision.mode=CollisionMode::None;
        for(auto& node:display.nodePhysics)node.collision.mode=CollisionMode::None;
        return &addObject(std::make_unique<Object>(display.instantiate(*physics_,position,glm::vec3{size})));
    }
    bool destroyObject(Object::Id id) override {
        auto* object=findObject(id);if(!object)return false;
        interaction_.forget(*object);return Scene::destroyObject(id);
    }
    void cancelPrefabPreview() noexcept override { placement_.cancel(); }
    bool previewPrefab(std::string_view name,float x,float y,int w,int h) override { return placement_.preview(*physics_,name,x,y,w,h); }
    bool dropPrefab(std::string_view name,float x,float y,int w,int h) override { return placement_.drop(*physics_,name,x,y,w,h); }
    bool manipulatingObject() const noexcept override { return interaction_.active(); }
    PhysicsWorld* editorPhysicsWorld() noexcept override {return physics_.get();}
    std::pair<Object::Id,Object::Id> editorDefaults() const noexcept override {return {defaultCamera_,defaultLight_};}
    void restoreEditorDefaults(std::pair<Object::Id,Object::Id> ids) noexcept override {defaultCamera_=ids.first;defaultLight_=ids.second;}
    bool loadScript(const std::filesystem::path& path) override {
        if(!path.empty())scriptPath_=path;
        clearContents();ensureDefaults();renderer_.resetRayTracingScene();
        return scriptPath_.empty()||script_.load(scriptPath_);
    }
    void stopScript() noexcept override { script_.stop(); }
    const std::string& scriptError() const noexcept override { return script_.error(); }
    std::string volumetricFogStatus()const override{return renderer_.volumetricFogStatus();}
    std::uint64_t triangleCount()const override{return renderer_.triangleCount();}
    bool rayTracingHardwareSupported()override{return renderer_.rayTracingHardwareSupported();}
    bool rayTracingHardwareActive()const noexcept override{return renderer_.rayTracingHardwareActive();}
    void setRayTracingDiagnostics(bool value)override{renderer_.setRayTracingDiagnostics(value);}
    std::vector<double> rayTracingDebugSamples()const override{return renderer_.rayTracingDebugSamples();}
    std::string rayTracingDebugText()const override{return renderer_.rayTracingDebugText();}
    std::string rayTracingStatus()const override{return renderer_.rayTracingStatus();}
    Shader& shader() noexcept { return renderer_.shader(); }
private:
    SceneRenderer renderer_;
    std::unique_ptr<PhysicsWorld> physics_;
    SceneInteraction interaction_;
    PrefabPlacement placement_;
    PhysicsSettings settings_;
    PhysicsLauncher launcher_;
    bool physicsPaused_=false;
    std::string launchError_;
    std::filesystem::path scriptPath_;
    LuaScript script_{*this};
    Object::Id defaultCamera_=0,defaultLight_=0;
    void ensureDefaults() {
        if(auto* object=findObject(defaultCamera_);!object||!object->camera){
            auto& camera=createObject("Camera");camera.camera=std::make_unique<SceneCamera>();
            camera.camera->position={9,7,12};camera.camera->lookAt({0,2,0});defaultCamera_=camera.id();
        }
        if(auto* object=findObject(defaultLight_);!object||!object->light){
            auto& light=createObject("Light");light.light=std::make_unique<DirectionalLight>();defaultLight_=light.id();
        }
    }
    void clearContents() {
        onExit();
        // 只保留两个默认对象；脚本额外创建的相机和灯光也随内容一起清理。
        std::erase_if(objects_,[this](const auto& object){
            return object->body||object->softBody||(object->id()!=defaultCamera_&&object->id()!=defaultLight_);
        });
    }
};
} // namespace engine
