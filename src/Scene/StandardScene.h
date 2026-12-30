#pragma once
#include "Scene/Scene.h"
#include "Physics/Particle/ParticleGenerators.h"
#include "Physics/Flow/GasGenerator.h"
#include "Scene/SpecialObjectProviders.h"
#include "Scene/TerrainStreaming.h"
#include "Scene/Prefab.h"
#include "Scripting/LuaScript.h"
#include "Editor/SceneDocumentFile.h"
#include "Editor/SceneDocumentSaveJob.h"
#include "Rendering/SceneRenderer.h"
#include "Editor/BoxSelection.h"
#include "Editor/SceneInteraction.h"
#include "Editor/TerrainInteraction.h"
#include "Editor/SceneObjectGizmos.h"
#include "Editor/PrefabPlacement.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/PlayerViewSession.h"
#include "Physics/DebugTools/PhysicsLauncher.h"
#include <fstream>
#include "Physics/SoftBody/SoftContactRecovery.h"
#include "Physics/SoftBody/SurfaceContactRecovery.h"

namespace engine {
// 通用可运行场景：默认相机和灯光，场景数据负责内容，可选 Lua 负责行为。
class StandardScene : public Scene {
public:
    explicit StandardScene(const std::filesystem::path& shaderPath,const std::filesystem::path& scriptPath={},bool useGpu=true,std::shared_ptr<SceneRenderResources> resources={})
        :renderer_(*this,shaderPath,std::move(resources)),interaction_(*this),terrainInteraction_(*this),placement_(*this,renderer_),scriptPath_(scriptPath) {
        auto scripts=scriptPath.empty()?ShaderAssets::rootFromLighting(shaderPath).parent_path()/"Scripts":LuaPaths::scripts(scriptPath);
        if(!std::filesystem::exists(scripts/"Config"/"Prefabs.lua"))scripts=ShaderAssets::rootFromLighting(shaderPath).parent_path()/"Scripts";
        Prefab::ensureLoaded(scripts/"Config"/"Prefabs.lua",scripts.parent_path());
        if(!scriptPath_.empty()){
            const auto config=SceneDataFiles::home(scriptPath_)/"physics.json";
            if(std::filesystem::is_regular_file(config)){
                const auto settings=nlohmann::json::parse(SceneDataFiles::read(config));
                particles_.settings(settings);
                if(settings.value("solver",std::string{})=="PGS"){settings_.solver=PhysicsSolver::PGS;solverOverride_=true;}
                if(settings.contains("clothPairUpdates")){
                    const auto& updates=settings.at("clothPairUpdates");
                    if(!updates.is_number_unsigned()||updates.get<std::uint64_t>()>12)
                        throw std::runtime_error("clothPairUpdates must be an integer in [0,12]");
                    clothPairUpdates_=updates.get<unsigned>();
                }
            }
        }
        physics_=std::make_unique<PhysicsWorld>(useGpu,clothPairUpdates_,settings_.solver);settings_.useGpu=useGpu;
        particles_.install(*this);
        gas::install(*this);
        if(!scriptPath_.empty())SpecialObjectProviders::install(*this,SceneDataFiles::home(scriptPath_));
        ensureDefaults();watchPrefabAssets();
    }
    void setRenderResources(const std::shared_ptr<SceneRenderResources>& resources) override {renderer_.setRenderResources(resources);}
    void releaseRenderSceneResources() override {renderer_.resetRayTracingScene();}
    ~StandardScene() override { sceneSaveJob_.wait();LiveFiles::forget(this);onExit();objects_.clear();clearSpecialObjectTypes(); }
    void onEnter() override { if(!loadScript({}))throw std::runtime_error(scriptError()); }
    void onExit() noexcept override {
        setPlayerView(0);
        terrainInteraction_.clear();terrainEditor().editing=false;placement_.cancel();interaction_.clear();launcher_.reset();script_.stop();Scene::selectObject(nullptr);terrainStreaming_.clear();
        for(const auto& object:objects_)if(object->camera)object->camera->reset();
    }
    std::vector<Object::Id> convertToSoft(Object& source,unsigned resolution=4) override {
        auto ids=Scene::convertToSoft(source,resolution);
        for(auto id:ids)findObject(id)->forEachSoftBody([&](SoftBody& body){body.SetSimulationSettings(settings_.softIterations,settings_.softSelfCollision);});
        return ids;
    }
    void setPhysicsType(Object& source,bool soft,std::size_t node=static_cast<std::size_t>(-1)) override {
        Scene::setPhysicsType(source,soft,node);
        for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){body.SetSimulationSettings(settings_.softIterations,settings_.softSelfCollision);});
    }
    void probeParticleButton(const PhysicsSettings& s,bool down)override{
        launcher_.particleButton(*this,s,down);
        particles_.aim(*this,s,launcher_.firing(),particles::Source::Probe);
    }
    std::string physicsLaunchStatus()const override{return launcher_.status();}
    bool hasSolverOverride()const override{return solverOverride_;}
    PhysicsSettings physicsSettings()const override {auto result=settings_;result.error=launcher_.error();return result;}
    void configurePhysics(PhysicsSettings& settings) override {
        const auto requested=resolveSolver(settings.solver);
        if(settings.useGpu!=physics_->UsesGpu()||requested!=physics_->GetScene().getSolverType()) {
            try {
                if(!settings.useGpu)for(const auto& o:objects_){
                    bool deformable=bool(o->surfaceBody);
                    o->forEachSoftBody([&](SoftBody&){deformable=true;});
                    if(deformable)throw std::runtime_error("当前场景包含软体或布料，需要 GPU 物理世界");
                }
                auto replacement=std::make_unique<PhysicsWorld>(settings.useGpu,clothPairUpdates_,settings.solver);
                clearContents();physics_=std::move(replacement);
                if(!loadScript({}))settings.error=script_.error();else settings.error.clear();
            } catch(const std::exception& error) {
                settings.useGpu=physics_->UsesGpu();settings.solver=settings_.solver;settings.error=error.what();
            }
        }
        const auto valid=[](float value,float previous,float low,float high){
            return std::isfinite(value)?std::clamp(value,low,high):previous;
        };
        settings.particleLimit=std::clamp(settings.particleLimit,1,int(particles::IndexCapacity));
        physics_->particleLimit=unsigned(settings.particleLimit);
        settings.projectileKind=std::clamp(settings.projectileKind,0,1);
        settings.particleType=std::clamp(settings.particleType,0,1);
        for(int i=0;i<2;++i){
            auto& jet=settings.jets[i];
            auto* material=particles::findMaterial(jet.species);
            if(!material||material->solid!=bool(i))jet.species=particles::defaultMaterial(i!=0).species;
            jet.particleRadius=valid(jet.particleRadius,settings_.jets[i].particleRadius,.01f,.25f);
            jet.rate=valid(jet.rate,settings_.jets[i].rate,1,1000000);
            jet.radius=valid(jet.radius,settings_.jets[i].radius,.1f,5);
            jet.speed=valid(jet.speed,settings_.jets[i].speed,0,100);
        }
        settings.launchSpeed=valid(settings.launchSpeed,settings_.launchSpeed,0,100);
        settings.launchSize=valid(settings.launchSize,settings_.launchSize,.1f,10);
        settings.launchMass=valid(settings.launchMass,settings_.launchMass,.01f,10000);
        if(settings.error==launchError_)settings.error.clear();
        launchError_=launcher_.error();if(!launchError_.empty())settings.error=launchError_;
        settings.softIterations=std::clamp(settings.softIterations,4u,16u);settings.softResolution=std::clamp(settings.softResolution,4u,12u);
        if(settings.softIterations!=settings_.softIterations||settings.softSelfCollision!=settings_.softSelfCollision||settings.softResolution!=settings_.softResolution)
            for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){body.SetSimulationSettings(settings.softIterations,settings.softSelfCollision);});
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
        return nearest&&nearest->meshRenderer&&nearest->meshRenderer->terrainOwner?selectionRoot(nearest):nearest;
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
    Object::Id playerView()const noexcept override{return playerView_.active();}
    const SceneCamera* playerViewSourceCamera()const noexcept override{return playerView_.sourceCamera();}
    bool setPlayerView(Object::Id id)override{return playerView_.set(*this,id);}
    bool releasePlayerCursor()override{return playerView_.releaseForEscape();}
    bool playerMouseCaptured()const noexcept override{return playerView_.mouseCaptured();}
    void handlePlayerInput(Input& input,float dt,bool mouseBlocked,bool keyboardBlocked)override{playerView_.input(*this,input,dt,mouseBlocked,keyboardBlocked);}
    void handleInput(const Input& input,bool mouseBlocked) override {
        if(playerView()){script_.setInput(input,true,true);return;}
        if(input.keyPressed(GLFW_KEY_F9))saveSoftDiagnostics("manual F9");
        const auto* payload=ImGui::GetCurrentContext()?ImGui::GetDragDropPayload():nullptr;
        const bool placing=payload&&payload->IsDataType("ENGINE_PREFAB");
        const bool terrainMode=terrainInteraction_.handleInput(input,mouseBlocked||placing);
        script_.setInput(input,mouseBlocked||terrainMode,ImGui::GetCurrentContext()&&ImGui::GetIO().WantCaptureKeyboard);
        launcher_.handleInput(*this,settings_,input,mouseBlocked||placing||terrainInteraction_.active());
        particles_.aim(*this,settings_,launcher_.firing());
        interaction_.handleInput(input,mouseBlocked||placing||terrainMode,*physics_);
    }
    void update(float dt) override {
        for(auto& terrain:terrainStreaming_)terrain->update();
        script_.input(dt);
        if(!paused()){script_.update(dt);updateSpecialObjects(dt);}
        for(const auto& object:objects_)if(object->assembly)object->assembly->sync();
        for(const auto& object:objects_)object->forEachCollisionBody([](RigidBody& body){body.pollCollision();});
        syncFixedJoints();
#ifdef ENGINE_BLAST
        prepareFractures();
#endif
        if(paused()!=physicsPaused_) {
            interaction_.releasePhysicsDrag();
            for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){body.StopDrag();});
            physics_->ClearAccumulator();physicsPaused_=paused();
        }
        std::vector<SurfaceBody*> surfaces;
        for(const auto& o:objects_)if(o->hasSurface()){
            o->prepareSurface(*physics_);
            if(o->surfaceBody)surfaces.push_back(o->surfaceBody.get());
        }
        const auto prepareSurfaces=[&]{
            if(!surfaces.empty())for(const auto& o:objects_)if(o->surfaceBody)
                o->surfaceBody->prepare(o->specialData.at("surfaceBody"));
        };
        if(!paused())prepareSurfaces();
        const auto revision=physics_->SimulationRevision();
        physics_->Update(paused()?0.f:dt,[this,&surfaces](float step){
            gas_.applyRigidForces(*this,physics_->GetScene(),step);
            particles_.step(*this,step);
            for(auto* surface:surfaces)surface->submit();
            for(const auto& object:objects_){
                if(object->player)object->player->simulate(step);
#ifdef ENGINE_BLAST
                if(object->fractureOrigin)object->forEachCollisionBody([&](RigidBody& body){fracture::sweepDebris(body,step,*physics_);});
#endif
            }
            for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){if(body.IsDragging())body.UpdateDrag(step);});
        },[&surfaces]{
            for(auto* surface:surfaces)if(!surface->ready())return false;
            return true;
        },particles_.substeps(*this),[this]{particles_.afterStep(*this);});
        if(physics_->SimulationRevision()!=revision){followFixedJoints();particles_.afterStep(*this);}
        if(!surfaces.empty()&&physics_->SimulationRevision()!=revision){
            SurfaceBody::finish(surfaces,surfaceRecovery_);
            prepareSurfaces();
        }
        for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){body.PrepareFrame();});
        if(!paused()&&softContactRecovery_.due(*physics_)){
            std::vector<SoftBody*> softBodies;for(const auto& object:objects_)object->forEachSoftBody([&](SoftBody& body){softBodies.push_back(&body);});
            softContactRecovery_.update(*physics_,softBodies);
        }
#ifdef ENGINE_BLAST
        if(!paused())applyFractures();
#endif
        gas_.update(*this,physics_->GetScene(),paused()?0.f:dt);
        placement_.update(*physics_);
        std::vector<Object::Id> invalid;
        for(const auto& object:objects_)if(object->body){
            const auto p=object->body->GetPosition();
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))invalid.push_back(object->id());
        }
        for(const auto& object:objects_)if(object->softBody){
            const auto p=object->softBody->GetPosition();
            const auto bounds=object->softBody->GetBounds();
            const auto extent=glm::length(bounds.second-bounds.first);
            if(!softFailureSaved_&&(!std::isfinite(extent)||extent>6.f*object->softBody->GetScale()))saveSoftDiagnostics("extreme soft-body bounds");
            // Large/high-elevation scenes use the same lifetime rules as rigid bodies.
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))invalid.push_back(object->id());
        }
        for(auto id:invalid)destroyObject(id);
        for(const auto& object:objects_)if(object->player)object->player->updateRenderPose(physics_->RenderInterpolationAlpha());
        playerView_.refresh(*this);
    }
    bool hasDrawableParticles()override{return gas_.active()||particles_.populated(*this);}
    ParticleStats particleStats()const override{return particles_.stats;}
    void drawParticles(const glm::mat4& view,const glm::mat4& projection,unsigned environment,int width,int height,glm::vec3 sun,
                       const std::function<void(unsigned)>& transparent = {}) override {
        particles::Camera camera{view,projection,environment};
        if(gas_.active()||transparent)camera.behindWater=[&](unsigned front){
            gas_.draw(*this,camera,width,height,front);
            if(transparent)transparent(front);
        };
        particles_.draw(*this,camera,width,height,sun);
        gas_.draw(*this,camera,width,height);
    }
    void render(float,int width,int height) override {
        for(auto& terrain:terrainStreaming_)terrain->synchronize();
        if(!particles_.reference(*this,width,height))renderer_.render(*physics_,width,height,placement_.object());
        if(!playerView()){SceneObjectGizmos::draw(*this,placement_.object());if(!terrainEditor().editing)interaction_.drawMoveGizmo();terrainInteraction_.draw();}
    }
    void selectObject(Object* object) noexcept override {
        terrainInteraction_.clear();interaction_.clear();Scene::selectObject(object);
    }
    void saveSoftDiagnostics(std::string_view reason) noexcept {
        softFailureSaved_=true;
        try {
            using Json=nlohmann::json;Json report{{"reason",reason},{"scene",scriptPath_.string()},{"time",glfwGetTime()}};
            // Capture the previous rendered GPU buffer before any individual refresh.
            report["render"]=renderer_.softDiagnostics();report["bodies"]=Json::array();
            const auto pack=[](const auto& points){Json data=Json::array();for(auto v:points)data.push_back({v.x,v.y,v.z,v.w});return data;};
            for(const auto& object:objects_)if(object->softBody){
                auto& body=*object->softBody;auto state=body.capture();const auto bounds=body.GetBounds();
                Json item{{"id",object->id()},{"body",reinterpret_cast<std::uintptr_t>(&body)},{"model",int(body.GetModelType())},{"scale",body.GetScale()},{"mass",body.GetMass()},
                    {"bounds",{{bounds.first.x,bounds.first.y,bounds.first.z},{bounds.second.x,bounds.second.y,bounds.second.z}}},
                    {"simulation",pack(state.simulation)},{"velocity",pack(state.velocity)},{"collision",pack(state.collision)},{"rest",pack(state.rest)},
                    {"surfaceIndices",body.GetIndices()},{"youngsModulus",body.GetPhysicalMaterial().getYoungsModulus()},{"dragging",body.IsDragging()},{"sleeping",body.GetActor().isSleeping()},
                    {"bodyFlags",int(static_cast<physx::PxU8>(body.GetActor().getDeformableBodyFlags()))}};
                auto* mesh=body.GetActor().getSimulationMesh();item["simulationRest"]=Json::array();for(physx::PxU32 i=0;i<mesh->getNbVertices();++i){auto v=mesh->getVertices()[i];item["simulationRest"].push_back({v.x,v.y,v.z});}
                item["tetrahedra"]=Json::array();const auto* raw=mesh->getTetrahedrons();const bool shortIds=mesh->getTetrahedronMeshFlags().isSet(physx::PxTetrahedronMeshFlag::e16_BIT_INDICES);
                for(physx::PxU32 i=0;i<mesh->getNbTetrahedrons()*4;++i)item["tetrahedra"].push_back(shortIds?physx::PxU32(static_cast<const physx::PxU16*>(raw)[i]):static_cast<const physx::PxU32*>(raw)[i]);
                report["bodies"].push_back(std::move(item));
            }
            const auto file=std::filesystem::temp_directory_path()/("3DGameEngine-SoftFailure-"+std::to_string(GetCurrentProcessId())+".json");
            std::ofstream output(file);output<<report.dump(2);if(!output)throw std::runtime_error("Cannot save soft-body diagnostic.");
            std::cerr<<"Soft-body diagnostic saved: "<<file.string()<<'\n';
        }catch(const std::exception& e){std::cerr<<"Soft-body diagnostic failed: "<<e.what()<<'\n';}
    }
    bool canLaunchSoftBody(ModelType type,glm::vec3 position,float scale) override {
        // Match SoftMeshLibrary's collision surface, including the thin box
        // used for a plane. This conservative volume query never downloads FEM vertices.
        auto data=ModelBuilder::Create(type==ModelType::Plane?ModelType::Box:type,20,10);
        glm::vec3 low(std::numeric_limits<float>::max()),high=-low;
        for(const auto& vertex:data.vertices){auto p=vertex.position;if(type==ModelType::Plane)p.y=p.y*.12f-.06f;p=position+p*scale;low=glm::min(low,p);high=glm::max(high,p);}
        constexpr float margin=.025f;low-=margin;high+=margin;
        const auto center=(low+high)*.5f,half=(high-low)*.5f;
        physx::PxOverlapBuffer hit;physx::PxQueryFilterData filter(physx::PxQueryFlag::eSTATIC|physx::PxQueryFlag::eDYNAMIC|physx::PxQueryFlag::eANY_HIT);
        if(physics_->GetScene().overlap(physx::PxBoxGeometry(half.x,half.y,half.z),physx::PxTransform({center.x,center.y,center.z}),hit,filter))return false;
        // FEM actors do not expose scene-query shapes; use their current GPU bounds.
        for(const auto& object:objects_){bool overlap=false;object->forEachSoftBody([&](SoftBody& body){body.PrepareFrame();const auto bounds=body.GetBounds();overlap|=glm::all(glm::lessThan(low,bounds.second))&&glm::all(glm::greaterThan(high,bounds.first));});if(overlap)return false;}
        return true;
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
        object->softRestState=std::make_shared<SoftBody::Snapshot>(object->softBody->capture());
        return &addObject(std::move(object));
    }
    Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool collision=true) override {
        const auto* prefab=Prefab::find(name);if(!prefab)return nullptr;
        if(collision){auto& object=addObject(std::make_unique<Object>(prefab->instantiate(*physics_,position,glm::vec3{size})));
            // Scripted soft conversion selects the mesh in the editor. Preserve
            // an empty selection when constructing a scene from a definition.
            const bool unselected=!selectedObject();
            try{prefab->applyPhysics(*this,object);}catch(...){destroyObject(object.id());throw;}
            if(unselected&&object.softBody&&selectedObject()==&object)selectObject(nullptr);
            return &object;}
        auto display=*prefab;display.physics.collision.mode=CollisionMode::None;
        for(auto& node:display.nodePhysics)node.collision.mode=CollisionMode::None;
        return &addObject(std::make_unique<Object>(display.instantiate(*physics_,position,glm::vec3{size})));
    }
    bool destroyObject(Object::Id id) override {
        if(id==playerView())setPlayerView(0);
        auto* object=findObject(id);if(!object)return false;
        if(terrainEditor().target==id)terrainInteraction_.clear();interaction_.forget(*object);return Scene::destroyObject(id);
    }
    bool duplicateSelection()override {
        if(manipulatingObject())return false;
        return ObjectDuplicator::duplicateSelected(*this);
    }
    void cancelPrefabPreview() noexcept override { placement_.cancel(); }
    bool previewPrefab(std::string_view name,float x,float y,int w,int h) override { return placement_.preview(*physics_,name,x,y,w,h); }
    bool dropPrefab(std::string_view name,float x,float y,int w,int h) override { return placement_.drop(*physics_,name,x,y,w,h); }
#ifdef ENGINE_BLAST
    void consumeFractureDrag(Object::Id id)override{interaction_.consumeFractureDrag(id);}
    std::function<void()> beginFractureEdit(Object& object)override{
        // Preserve the pre-grab pose. Destruction releases the picker; its
        // partial movement entry is superseded by the whole split below.
        auto id=object.id();
        auto* drag=interaction_.heldBefore(id);
        auto before=drag?*drag:EditorHistory::captureInteraction(*this,object);
        return [this,id,grab=drag!=nullptr,count=objectCount(),before=std::move(before)]()mutable{
            EditorHistory::finishFracture(*this,std::move(before),id,count,grab);
        };
    }
#endif
    Object::Id heldRigid()const noexcept override{return interaction_.heldRigid();}
    bool manipulatingObject() const noexcept override { return interaction_.active()||terrainInteraction_.active(); }
    void surfacePointer(Object::Id id,glm::vec3 origin,glm::vec3 direction,bool press,bool down)override{
        if(!down){interaction_.releasePhysicsDrag();return;}
        if(press)interaction_.beginPointer(*physics_,origin,direction,id);
        interaction_.movePointer(origin,direction);
    }
    PhysicsWorld* editorPhysicsWorld() noexcept override {return physics_.get();}
    std::pair<Object::Id,Object::Id> editorDefaults() const noexcept override {return {defaultCamera_,defaultLight_};}
    void restoreEditorDefaults(std::pair<Object::Id,Object::Id> ids) noexcept override {defaultCamera_=ids.first;defaultLight_=ids.second;}
    void relocateScript(const std::filesystem::path& path) override {
        if(scriptPath_.lexically_normal()==path.lexically_normal())return;
        LiveFiles::relocate(this,SceneDataFiles::folder(scriptPath_)/"scene.json",SceneDataFiles::folder(path)/"scene.json");LiveFiles::relocate(this,SceneDataFiles::folder(scriptPath_)/"settings-overrides.json",SceneDataFiles::folder(path)/"settings-overrides.json");
        if(scriptPath_.extension()==".json")LiveFiles::relocate(this,SceneDataFiles::home(scriptPath_)/"main.lua",SceneDataFiles::home(path)/"main.lua");
        LiveFiles::relocate(this,scriptPath_,path);scriptPath_=path;script_.relocate(path);
    }
    std::uint64_t documentRevision()const override{return sceneFileRevision_;}
    std::string documentFingerprint()override{return SceneArchive::fingerprint(*this);}
    bool documentSavePending()const override{return sceneSaveJob_.active();}
    bool finishDocumentSave(bool wait=false)override{
        const auto completed=sceneSaveJob_.finish(wait);if(!completed)return false;
        sceneFileContent_=completed->source;sceneDataContent_=completed->data;sceneSettingsContent_=completed->settings;
        LiveFiles::accept(this,SceneDataFiles::folder(scriptPath_)/"settings-overrides.json");LiveFiles::accept(this,scriptPath_);LiveFiles::accept(this,SceneDataFiles::folder(scriptPath_)/"scene.json");return true;
    }
    bool beginDocumentSave()override{
        if(sceneSaveJob_.active())return true;
        // Soft-body capture in the legacy codec touches live GPU/physics state.
        // Keep that path synchronous until it has a separate immutable codec.
        for(const auto& o:objects_)if(o->softBody||o->softSource||o->assembly)return false;
        if(scriptPath_.empty())throw std::runtime_error("This scene has no document entry.");
        auto snapshot=SceneArchive::prepare(*this,sceneCaptureCache_);
        const auto script=scriptPath_;auto source=sceneFileContent_,expectedData=sceneDataContent_,expectedSettings=sceneSettingsContent_;
        sceneSaveJob_.start([this,script,source=std::move(source),expectedData=std::move(expectedData),expectedSettings=std::move(expectedSettings),snapshot=std::move(snapshot)]()mutable{
            const auto folder=SceneDataFiles::folder(script),dataPath=folder/"scene.json",settingsPath=folder/"settings-overrides.json";
            if((std::filesystem::exists(dataPath)?SceneDataFiles::read(dataPath):std::string{})!=expectedData)throw std::runtime_error("Scene instance data changed on disk. Reload or merge before saving.");
            if((std::filesystem::exists(settingsPath)?SceneDataFiles::read(settingsPath):std::string{})!=expectedSettings)throw std::runtime_error("Scene settings changed on disk. Reload or merge before saving.");
            auto data=SceneArchive::encodePrepared(std::move(snapshot),sceneCaptureCache_);SceneDocumentSaveJob::Result result;
            result.source=SceneDocumentFile::save(script,source,std::move(data));result.data=SceneDataFiles::read(dataPath);result.settings=std::filesystem::exists(settingsPath)?SceneDataFiles::read(settingsPath):std::string{};return result;
        });return true;
    }
    void saveDocument()override{
        if(sceneSaveJob_.active())finishDocumentSave(true);
        if(scriptPath_.empty())throw std::runtime_error("This scene has no document entry.");
        const auto dataPath=SceneDataFiles::folder(scriptPath_)/"scene.json";
        const auto existing=std::filesystem::exists(dataPath)?SceneDataFiles::read(dataPath):std::string{};
        if(existing!=sceneDataContent_)throw std::runtime_error("Scene instance data changed on disk. Reload or merge before saving.");
        const auto settingsPath=SceneDataFiles::folder(scriptPath_)/"settings-overrides.json";
        if((std::filesystem::exists(settingsPath)?SceneDataFiles::read(settingsPath):std::string{})!=sceneSettingsContent_)throw std::runtime_error("Scene settings changed on disk. Reload or merge before saving.");
        auto data=SceneArchive::capture(*this,&sceneCaptureCache_);
        sceneFileContent_=SceneDocumentFile::save(scriptPath_,sceneFileContent_,std::move(data));
        sceneDataContent_=SceneDataFiles::read(dataPath);
        sceneSettingsContent_=std::filesystem::exists(settingsPath)?SceneDataFiles::read(settingsPath):std::string{};
        LiveFiles::accept(this,settingsPath);
        LiveFiles::accept(this,scriptPath_);LiveFiles::accept(this,SceneDataFiles::folder(scriptPath_)/"scene.json");
    }
    bool loadScript(const std::filesystem::path& path) override {
        if(sceneSaveJob_.active())finishDocumentSave(true);
        if(!path.empty())scriptPath_=path;
        clearContents();softFailureSaved_=false;ensureDefaults();renderer_.resetRayTracingScene();
        if(!scriptPath_.empty()) {
            const auto reload=[this]{
                if(sceneSaveJob_.active())return;
                // Compile first: a half-written or invalid save must not clear the scene.
                auto* L=luaL_newstate();if(!L)throw std::runtime_error("Cannot validate Lua script");
                const int result=scriptPath_.extension()==".json"?0:luaL_loadfile(L,scriptPath_.string().c_str());std::string error=result==LUA_OK?"":lua_tostring(L,-1);lua_close(L);
                if(!error.empty())throw std::runtime_error(error);
                if(scriptPath_.extension()==".json")(void)nlohmann::json::parse(SceneDataFiles::read(scriptPath_));
                const auto settingsPath=SceneDataFiles::folder(scriptPath_)/"settings-overrides.json";
                if(std::filesystem::exists(settingsPath)){
                    SceneDataFiles::check(settingsPath,SceneDataFiles::root(scriptPath_));const auto settings=nlohmann::json::parse(SceneDataFiles::read(settingsPath));
                    if(settings.at("version")!=1)throw std::runtime_error("Unsupported scene settings version.");RenderSettingsCodec::validate(settings.at("render"));
                }
                if(documentLeaveGuard&&!documentLeaveGuard())return;
                interaction_.clear();placement_.cancel();
                if(!loadScript({}))throw std::runtime_error(script_.error());
            };
            LiveFiles::watch(this,scriptPath_,reload);
            if(scriptPath_.extension()==".json")LiveFiles::watch(this,SceneDataFiles::home(scriptPath_)/"main.lua",reload);
            if(!script_.load(scriptPath_))return false;
            sceneCaptureCache_={};sceneFileContent_=SceneDocumentFile::read(scriptPath_);
            const auto dataPath=SceneDataFiles::folder(scriptPath_)/"scene.json";sceneDataContent_=std::filesystem::exists(dataPath)?SceneDataFiles::read(dataPath):std::string{};++sceneFileRevision_;
            const auto settingsPath=SceneDataFiles::folder(scriptPath_)/"settings-overrides.json";sceneSettingsContent_=std::filesystem::exists(settingsPath)?SceneDataFiles::read(settingsPath):std::string{};
            LiveFiles::watch(this,settingsPath,reload);
            // Reconnect archived terrain roots, including terrain created in the editor.
            terrainStreaming_.clear();
            for(const auto& object:objects_)if(object->meshRenderer&&object->meshRenderer->terrainDefinition&&object->meshRenderer->terrainOwner==object->id())
                terrainStreaming_.push_back(std::make_unique<TerrainStreaming>(*this,*object,object->meshRenderer->terrainDefinition));
            if(std::filesystem::exists(SceneDataFiles::folder(scriptPath_)/"scene.json"))LiveFiles::watch(this,SceneDataFiles::folder(scriptPath_)/"scene.json",reload);
            for(const auto& dependency:script_.dependencies())LiveFiles::watch(this,dependency,reload);
        }
        return true;
    }
    void stopScript() noexcept override { script_.stop(); }
    const std::string& scriptError() const noexcept override { return script_.error(); }
    std::string volumetricFogStatus()const override{return renderer_.volumetricFogStatus();}
    std::uint64_t shadowTriangleCount()const override{return renderer_.shadowTriangleCount();}
    std::uint64_t triangleCount()const override{return renderer_.triangleCount();}
    bool rayTracingHardwareSupported()override{return renderer_.rayTracingHardwareSupported();}
    bool rayTracingHardwareActive()const noexcept override{return renderer_.rayTracingHardwareActive();}
    void setRayTracingDiagnostics(bool value)override{renderer_.setRayTracingDiagnostics(value);}
    std::vector<double> rayTracingDebugSamples()const override{return renderer_.rayTracingDebugSamples();}
    std::string rasterDebugText()const override{return renderer_.rasterDebugText();}
    RasterDiagnostics::Sample rasterDebugFrame()const noexcept override{return renderer_.rasterDebugFrame();}
    std::string rayTracingDebugText()const override{return renderer_.rayTracingDebugText();}
    std::string rayTracingStatus()const override{return renderer_.rayTracingStatus();}
    void loadTerrainWorld(const std::filesystem::path& path,Object::Id target=0) override {
        auto* root=target?findObject(target):nullptr;if(target&&!root)throw std::invalid_argument("Unknown terrain object.");
        if(root&&(!root->meshRenderer||!root->meshRenderer->groundSlab||!root->body||!root->body->GetProperties().isStatic))throw std::logic_error("Terrain requires a static Ground object.");
        if(target&&terrainManager(target))throw std::logic_error("Terrain already has a data source.");
        terrainStreaming_.push_back(std::make_unique<TerrainStreaming>(*this,path,root));
    }
    void configureTerrain(Object& object,std::shared_ptr<const TerrainData> data,bool enabled)override {
        if(!object.meshRenderer||!object.meshRenderer->groundSlab||!object.body||!object.body->GetProperties().isStatic)throw std::logic_error("Terrain requires a static Ground object.");
        if(auto* terrain=terrainManager(object.id())) {
            if(enabled&&data&&data!=object.meshRenderer->terrain){const float scale=object.body->GetProperties().scale.y;if(!terrain->active()&&scale!=1){auto next=std::make_shared<TerrainData>(*data);for(std::size_t i=0;i<next->heights.size();++i)next->heights[i]=data->heights[i]*scale;data=std::move(next);}terrain->assign(std::move(data));}
            if(enabled!=terrain->active())terrain->enabled(enabled);
        } else if(enabled)terrainStreaming_.push_back(std::make_unique<TerrainStreaming>(*this,object,data?std::move(data):std::make_shared<TerrainData>()));
        else object.setTerrain(std::move(data),false);
    }
    TerrainStreamingStatistics terrainStreamingStatistics()const override {
        TerrainStreamingStatistics result;for(const auto& terrain:terrainStreaming_){const auto item=terrain->statistics();result.tiles+=item.tiles;result.detailed+=item.detailed;result.pending+=item.pending;if(!item.error.empty())result.error=item.error;}return result;
    }
    TerrainWorldLod* terrainWorldLod(Object::Id id=0)override{auto* terrain=terrainManager(id);return terrain?terrain->world():nullptr;}
    glm::vec2 terrainWorldSize(Object::Id id)const override{auto* terrain=terrainManager(id);return terrain&&terrain->active()?terrain->size(id):glm::vec2(0);}
    int terrainWorldResolution(Object::Id id=0)const override{auto* terrain=terrainManager(id);return terrain?terrain->resolution():1025;}
    void setTerrainResolution(Object::Id id,int value,const std::function<void(Object&)>& capture={})override{auto* terrain=terrainManager(id);if(!terrain)throw std::logic_error("No terrain object.");terrain->setResolution(value,capture);}
    float terrainHeight(Object::Id id,glm::vec2 uv)const override{auto* terrain=terrainManager(id);return terrain?terrain->height(uv):Scene::terrainHeight(id,uv);}
    void beginTerrainResize(Object::Id id)override{if(auto* terrain=terrainManager(id))terrain->beginResize();}
    void finishTerrainResize(Object::Id id)override{if(auto* terrain=terrainManager(id))terrain->finishResize();}
    void resizeTerrainWorld(Object::Id id,glm::vec2 size,const std::function<void(Object&)>& capture={})override{auto* terrain=terrainManager(id);if(!terrain)throw std::logic_error("No terrain object.");terrain->resize(id,size,capture);}
    bool sampleTerrainWorld(Object::Id id,glm::vec2 point,float& height)const override{auto* terrain=terrainManager(id);return terrain&&terrain->active()&&terrain->sample(id,point,height);}
    void brushTerrainWorld(Object::Id id,std::span<const glm::vec3> points,const TerrainBrush& brush,float dt,bool invert,const std::function<void(Object&)>& capture)override{if(auto* terrain=terrainManager(id);terrain&&terrain->active())terrain->brush(id,points,brush,dt,invert,capture);}
    void resetTerrainWorld(Object::Id id,const std::function<void(Object&)>& capture)override{if(auto* terrain=terrainManager(id))terrain->reset(id,capture);}
    Shader& shader() noexcept { return renderer_.shader(); }
private:
    TerrainStreaming* terrainManager(Object::Id id)const {
        if(id)if(auto* object=const_cast<StandardScene*>(this)->findObject(id);object&&object->meshRenderer&&object->meshRenderer->terrainOwner)id=object->meshRenderer->terrainOwner;
        for(const auto& terrain:terrainStreaming_)if(id?terrain->owner()==id:terrain->active())return terrain.get();return nullptr;
    }
    std::vector<std::unique_ptr<TerrainStreaming>> terrainStreaming_;
    SoftContactRecovery softContactRecovery_;
    SurfaceContactRecovery surfaceRecovery_;
    bool softFailureSaved_=false;
    SceneRenderer renderer_;
    unsigned clothPairUpdates_=0;
    std::unique_ptr<PhysicsWorld> physics_;
    particles::Generators particles_;
    gas::Generators gas_;
    bool solverOverride_=false;
    SceneInteraction interaction_;
    TerrainInteraction terrainInteraction_;
    PrefabPlacement placement_;
    PlayerViewSession playerView_;
    PhysicsSettings settings_;
    PhysicsLauncher launcher_;
    bool physicsPaused_=false;
    std::string launchError_;
    std::filesystem::path scriptPath_;
    SceneArchive::CaptureCache sceneCaptureCache_;
    SceneDocumentSaveJob sceneSaveJob_;
    std::string sceneFileContent_,sceneDataContent_,sceneSettingsContent_;
    std::uint64_t sceneFileRevision_=0;
    void watchPrefabAssets(){
        const auto reload=[this]{
            placement_.cancel();interaction_.clear();
            const auto previousPrefabs=Prefab::all();
            Prefab::load(Prefab::configPath(),Prefab::assetsPath());
            // Rebuild only instances whose source mesh changed; preserve identity and pose.
            struct Replacement {Object* old;std::unique_ptr<Object> object;};std::vector<Replacement> ready;
            for(const auto& old:objects_)if(old->meshRenderer){
                const auto found=std::find_if(Prefab::all().begin(),Prefab::all().end(),[&](const auto& p){return p.modelName==old->meshRenderer->modelLabel;});
                if(found==Prefab::all().end())continue;
                if(found->imported==old->meshRenderer->importedModel){
                    const auto previous=std::find_if(previousPrefabs.begin(),previousPrefabs.end(),[&](const auto& p){return p.templateId==found->templateId;});
                    if(previous!=previousPrefabs.end()){auto& m=*old->meshRenderer;
                        if(m.material==previous->material)m.material=found->material;
                        if(m.materialSlots==previous->materialSlots)m.materialSlots=found->materialSlots;
                        if(m.color==previous->color)m.color=found->color;
                    }continue;
                }
                const auto transform=old->transform();auto next=std::make_unique<Object>(found->instantiate(*physics_,transform.position,transform.scale/found->initialScale));next->setTransform(transform);
                const int kind=physicalType(*old);if(kind==1||kind==-1)Scene::convertToSoft(*next);
                if(old->assembly&&next->assembly){
                    for(std::size_t i=0;i<next->assembly->parts().size();++i){auto& p=next->assembly->parts()[i];
                        const auto foundPart=std::find_if(old->assembly->parts().begin(),old->assembly->parts().end(),[&](const auto& previous){return previous.name==p.name;});
                        if(foundPart==old->assembly->parts().end())continue;
                        if(next->assembly->hasSoftCache())next->assembly->setPartSoft(i,foundPart->soft);
                        if(p.soft){const auto& source=*foundPart->softCache;p.softCache->SetMass(source.GetMass());p.softCache->SetMaterial(source.GetBaseStiffness(),source.GetPhysicalMaterial().getPoissons());p.softCache->SetLinearDamping(source.GetActor().getLinearDamping());p.softCache->SetDynamicFriction(source.GetPhysicalMaterial().getDynamicFriction());p.softCache->SetElasticityDamping(source.GetPhysicalMaterial().getElasticityDamping());p.softCache->SetStatic(source.IsStatic());}
                        else p.body->SetStatic(foundPart->isStatic());
                    }
                    next->body->SetStatic(old->body->GetProperties().isStatic);if(next->assembly->hasSoftCache())next->assembly->rebindSoftCaches();
                }else if(old->softBody&&next->softBody){const auto& source=*old->softBody;next->softBody->SetMass(source.GetMass());next->softBody->SetMaterial(source.GetBaseStiffness(),source.GetPhysicalMaterial().getPoissons());}
                const int fixed=physicsStaticState(*old);if(fixed>=0){if(next->assembly)next->assembly->setStatic(fixed!=0);else if(next->softBody)next->softBody->SetStatic(fixed!=0);else if(next->body)next->body->SetStatic(fixed!=0);}
                ready.push_back({old.get(),std::move(next)});
            }
            for(auto& item:ready)replaceReloadedObject(*item.old,std::move(item.object));
            renderer_.resetRayTracingScene();watchPrefabAssets();
        };
        LiveFiles::watch(this,Prefab::configPath(),reload);LiveFiles::watch(this,Prefab::configPath().parent_path()/"Materials.lua",reload);
        for(const auto& p:Prefab::all())if(p.imported)LiveFiles::watch(this,Prefab::assetsPath()/p.modelName,reload);
    }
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
        softContactRecovery_.clear();
        surfaceRecovery_.clear();
        onExit();
        physics_->particleManager.reset();
        // 只保留两个默认对象；脚本额外创建的相机和灯光也随内容一起清理。
        std::erase_if(objects_,[this](const auto& object){
            return object->body||object->softBody||(object->id()!=defaultCamera_&&object->id()!=defaultLight_);
        });
        resolveParents();
    }
};
} // namespace engine
