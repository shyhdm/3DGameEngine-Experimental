#pragma once
#include "Diagnostics/CudaDiagnostics.h"
#include "Core/RuntimeProbeProtocol.h"
#include "Physics/Particle/ParticleManager.h"
#include "Physics/SoftBody/SoftContactRecovery.h"
#include "Editor/SceneArchiveCodec.h"
#include "Editor/EditorHistory.h"
#include "Physics/DebugTools/PhysicsLauncher.h"
#include "Imgui/ObjectPanels.h"
#include "Rendering/Preview/PrefabPreviewRenderer.h"
#include "Rendering/TerrainSurfaceLibrary.h"
#include "Rendering/TerrainSurfaceGpu.h"
#include "Scene/SceneManager.h"
#include "Rendering/Graphics/RenderSettings.h"
#include "Diagnostics/DrawCalls.h"
#include "Tools/Camera.h"
#include "Physics/DebugTools/MousePicker.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
namespace engine {
// Local development mailbox, polled exclusively on the rendering thread.
// No network, commands, Lua evaluation or arbitrary output paths are accepted.
class RuntimeProbe final {
 using Json=probe::Json;using Clock=std::chrono::steady_clock;using fs=std::filesystem::path;
 struct Sample{double frame,cpu,update,draw,present,gpu;glm::vec3 position;float yaw,pitch;RasterDiagnostics::Sample raster;};
 fs directory_,run_;std::string session_,id_,originalScene_,error_;
 Json profile_,results_=Json::array();RenderSettings settings_,baseSettings_;
 Camera originalCamera_;bool haveCamera_=false,restoreCamera_=false,active_=false,prepared_=false,captured_=false,ready_=false,skipSample_=false,overlayCaptured_=false;
 bool switchPending_=false,announced_=false;
 PhysicsSettings originalPhysics_;
 unsigned physicsSteps_=0;
 double physicsMs_=0,physicsWall_=0;
 bool physicsConfigured_=false;
 void beginPhysics(Scene& scene,const PhysicsSettings& defaults){
    originalPhysics_=defaults;
    auto requested=defaults;
    const auto mode=profile_.at("physics_mode").get<std::string>();
    requested.useGpu=mode.starts_with("GPU");
    requested.solver=mode.ends_with("TGS")?PhysicsSolver::TGS:PhysicsSolver::PGS;
    requested.error.clear();
    physicsConfigured_=true;
    scene.configurePhysics(requested);
    if(!requested.error.empty())throw std::runtime_error(requested.error);
    auto* world=scene.editorPhysicsWorld();
    probe::require(world&&world->UsesGpu()==mode.starts_with("GPU")&&
        (world->GetScene().getSolverType()==physx::PxSolverType::eTGS)==mode.ends_with("TGS"),"Wrong PhysX mode");
    physicsSteps_=0;physicsMs_=physicsWall_=0;
    if(profile_.at("scene")=="Default"){
        for(int i=0;i<8;++i){
            auto* box=scene.spawnPrefab("Cube",{3.f,.55f+1.04f*i,0.f},1.f,true);
            probe::require(box&&box->body,"Missing rigid cube");
            previewIds_.push_back(box->id());
        }
    }
 }
 Json physicsResult(Scene& scene){
    auto& world=*scene.editorPhysicsWorld();
    Json data={{"gpu",world.UsesGpu()},{"solver",world.GetScene().getSolverType()==physx::PxSolverType::eTGS?"TGS":"PGS"},
        {"steps",physicsSteps_},{"wall_ms",physicsWall_},{"step_total_ms",physicsMs_}};
    std::vector<SoftBody*> soft;
    for(const auto& o:scene.objects())if(o->softBody)soft.push_back(o->softBody.get());
    data["soft_count"]=soft.size();
    if(!soft.empty()){
        data["embedded_vertices"]=SoftContactRecovery::embeddedVertices(soft);
        for(auto* b:soft){
            auto [lo,hi]=b->GetBounds();
            data["soft_bounds"].push_back({lo.x,lo.y,lo.z,hi.x,hi.y,hi.z});
        }
    }
    if(profile_.at("scene")=="Default")for(auto id:previewIds_){
        auto* box=scene.findObject(id);
        probe::require(box&&box->body,"Lost rigid cube");
        const auto p=box->transform().position;
        data["rigid_stack"].push_back({p.x,p.y,p.z});
    }
    return data;
 }
 int runWidth_=0,runHeight_=0;
 int appliedVariant_=-1;
 bool rayDiagnostics_=false;
 int variant_=0,warmFrames_=0,stableFrames_=0,width_=0,height_=0;std::uint64_t activation_=0;
 Clock::time_point started_{},phaseStart_{},nextPoll_{},nextStatus_{};
 Json lumaTrace_=Json::array();
 std::vector<unsigned char> thumbnail_;std::vector<Sample> samples_;
 struct MaterialBackup{std::uint64_t id;MaterialSettings material;glm::vec3 color;std::vector<MaterialSlot> slots;};std::vector<MaterialBackup> materials_;
 struct TerrainBackup{std::uint64_t id;std::shared_ptr<const TerrainData> data;};std::vector<TerrainBackup> terrainBackups_;struct SurfaceBackup{bool pom;float height,tile,roughnessScale,roughnessOffset,normalStrength;};std::map<int,SurfaceBackup> pomBackups_;
 void restoreTerrain(Scene& scene){for(const auto& backup:terrainBackups_)if(auto* object=scene.findObject(backup.id);object&&object->meshRenderer&&object->meshRenderer->terrain!=backup.data){if(object->meshRenderer->terrain->heights.sharesStorage(backup.data->heights))object->meshRenderer->terrain=backup.data;else object->setTerrain(backup.data,true);}terrainBackups_.clear();auto& library=TerrainSurfaceLibrary::instance();for(auto [id,saved]:pomBackups_)if(id<int(library.surfaces.size())){library.surfaces[id].pom=saved.pom;library.surfaces[id].heightMeters=saved.height;library.surfaces[id].tileMeters=saved.tile;library.surfaces[id].roughnessScale=saved.roughnessScale;library.surfaces[id].roughnessOffset=saved.roughnessOffset;library.surfaces[id].normalStrength=saved.normalStrength;}pomBackups_.clear();}
 bool terrainReady(const Json& edits){auto& library=TerrainSurfaceLibrary::instance();library.poll();for(const auto& e:edits)if(e.contains("terrain")){const int id=e.at("terrain").at("layer");probe::require(id<int(library.surfaces.size()),"Terrain layer is not configured");library.request(id);probe::require(library.surfaces[id].error.empty(),"Terrain texture decode failed");if(!library.surfaces[id].pixels)return false;}return true;}
 static long long epoch(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
 static void write(const fs& file,const Json& value){
  const fs temp=file.string()+".tmp";{std::ofstream out(temp,std::ios::binary);out<<value.dump(2);if(!out)throw std::runtime_error("Cannot write runtime probe JSON");}
#ifdef _WIN32
  bool published=false;for(int attempt=0;attempt<8&&!published;++attempt){published=MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;if(!published)Sleep(1);}
  if(!published)throw std::runtime_error("Cannot publish runtime probe JSON");
#else
  std::filesystem::rename(temp,file);
#endif
 }
 static Json camera(const Camera& c){return{{"position",{c.position.x,c.position.y,c.position.z}},{"yaw",c.yaw},{"pitch",c.pitch},{"fov",c.fieldOfView}};}
 // Keep the preview out of the saved document and remove it on every exit path.
 Json collisionChecks_=Json::array();
 static Json collisionGeometry(const RigidBody& body){
    using namespace physx;
    const auto* actor=body.GetActor();Json shapes=Json::array();
    auto vec=[](PxVec3 v){return Json::array({v.x,v.y,v.z});};
    auto rot=[](PxQuat q){return Json::array({q.x,q.y,q.z,q.w});};
    for(PxU32 i=0;i<actor->getNbShapes();++i){
        PxShape* shape=nullptr;actor->getShapes(&shape,1,i);
        const auto pose=shape->getLocalPose();
        const auto& g=shape->getGeometry();
        Json s={{"offset",vec(pose.p)},{"rotation",rot(pose.q)}};
        switch(g.getType()){
        case PxGeometryType::eSPHERE:
            s["type"]="sphere";s["radius"]=static_cast<const PxSphereGeometry&>(g).radius;break;
        case PxGeometryType::eBOX:
            s["type"]="box";s["half"]=vec(static_cast<const PxBoxGeometry&>(g).halfExtents);break;
        case PxGeometryType::eCAPSULE:{
            const auto& c=static_cast<const PxCapsuleGeometry&>(g);
            s["type"]="capsule";s["radius"]=c.radius;s["halfHeight"]=c.halfHeight;break;
        }
        case PxGeometryType::eCONVEXMESH:{
            const auto& c=static_cast<const PxConvexMeshGeometry&>(g);
            s["type"]="convex";s["scale"]=vec(c.scale.scale);s["orientation"]=rot(c.scale.rotation);
            const auto& mesh=*c.convexMesh;
            for(PxU32 k=0;k<mesh.getNbVertices();++k)s["vertices"].push_back(vec(mesh.getVertices()[k]));
            for(PxU32 k=0;k<mesh.getNbPolygons();++k){
                PxHullPolygon face;probe::require(mesh.getPolygonData(k,face),"Cannot inspect convex face");
                const auto* indices=mesh.getIndexBuffer()+face.mIndexBase;
                s["faces"].push_back(std::vector<unsigned>(indices,indices+face.mNbVerts));
            }
            break;
        }
        default:throw std::runtime_error("Unsupported round-trip probe geometry");
        }
        shapes.push_back(std::move(s));
    }
    return shapes;
 }
 void roundTrip(Scene& scene,Object& o,const std::string& mode){
    probe::require(o.body&&!o.assembly&&!o.player&&o.meshRenderer&&!o.meshRenderer->groundSlab,"Expected a single rigid model");
    auto selection=scene.selectionItems();const bool hierarchy=scene.hierarchySelection();
    auto restoreSelection=[&]{scene.selectHierarchyItems(selection);if(!hierarchy)scene.markSceneSelection();};
    if(mode=="rotated"){
        auto pose=o.transform();pose.rotationDegrees={27,41,73};pose.scale=glm::vec3(1.37f);o.setTransform(pose);
    }
    if(mode=="box")o.body->SetCollisionShape(BodyShape::Box);
    if(mode=="static")o.body->SetStatic(true);
    if(mode=="convex"||mode=="none"){
        auto settings=o.body->collisionSettings();
        settings.mode=mode=="none"?CollisionMode::None:CollisionMode::SingleConvex;
        o.body->requestCollision(settings);
    }
    if(mode=="compound"){
        auto desc=*o.body->captureCollision();
        auto hulls=std::make_shared<ConvexDecomposition::Hulls>();
        for(float center:{-.24f,.24f}){
            auto& points=hulls->emplace_back();
            for(float x:{-.16f,.16f})for(float y:{-.2f,.2f})for(float z:{-.2f,.2f})points.emplace_back(center+x,y,z);
        }
        desc.generation.mode=CollisionMode::Authored;desc.generatedHulls=desc.authoredHulls=hulls;
        desc.collisionOffset={.04f,.07f,-.02f};
        o.body=std::make_unique<RigidBody>(*scene.editorPhysicsWorld(),desc);
    }
    auto before=collisionGeometry(*o.body);
    const auto id=o.id();const auto shape=o.body->collisionShape();
    const auto generation=o.body->collisionSettings().mode;
    const bool fixed=o.body->GetProperties().isStatic;
    Json result={{"name",o.name},{"case",mode},{"shapes",before.size()},
                 {"type",before.empty()?Json("none"):before.at(0).at("type")}};
    try{
        for(int pass=0;pass<2;++pass){
            scene.setPhysicsType(o,true);
            probe::require(o.softBody&&o.rigidCollision&&!o.body,"Failed to cache collision");
            if(pass){
                SceneArchiveCodec writer,reader;
                o.rigidCollision=reader.decode<std::shared_ptr<const RigidBodyDesc>>(writer.encode(o.rigidCollision));
            }
            scene.setPhysicsType(o,false);
            probe::require(o.body&&o.id()==id&&!o.softBody,"Rigid conversion failed");
            const bool same=before==collisionGeometry(*o.body)&&shape==o.body->collisionShape()&&
                generation==o.body->collisionSettings().mode&&fixed==o.body->GetProperties().isStatic;
            result["matches"].push_back(same);
        }
    }catch(...){restoreSelection();throw;}
    restoreSelection();collisionChecks_.push_back(std::move(result));
 }
 std::vector<Object::Id> previewIds_;
 struct DebrisSample {
    Object::Id id;
    std::uint64_t step;
    float x,y,z,low,high,vx,vy,vz;
    bool asleep;
 };
 std::vector<DebrisSample> debrisSamples_;
 Json impactLog_,inspectorLog_;
 // Inject a command at the actual ImGui control boundary. No synthetic input
 // goes to another window. Always resolve the selection anew after replay.
 void exerciseInspector(Scene& scene,Object::Id id){
    using Request=ObjectPanels::Request;
    inspectorLog_=Json::array();
    int pass=0;
    ImGui::SetNextWindowPos(ImVec2(-4096,-4096));
    ImGui::SetNextWindowSize(ImVec2(480,960));
    ImGui::Begin("##BlastInspectorProbe",nullptr,ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing);
    struct WindowEnd {~WindowEnd(){ImGui::End();}} windowEnd;
    auto draw=[&](Request r){
        ImGui::PushID(++pass);
        struct Pop {~Pop(){ImGui::PopID();}} pop;
        auto* o=scene.selectedObject();probe::require(o!=nullptr,"Inspector lost selection");
        EditorHistory::ObjectEdit edit(o);
        InspectorTarget target(scene,*o);
        probe::require(target.current(),"Invalid current inspector");
        ObjectPanels::inspect(target,nullptr,r);
        if(r==Request::None&&target.rigid){
            probe::require(target.current(),"Inspector changed during read");
            auto p=target.rigid->GetProperties();
            probe::require(std::isfinite(p.position.x+p.position.y+p.position.z),"Invalid inspector pose");
        }
    };
    auto* initial=scene.findObject(id);
    probe::require(initial&&initial->assembly&&initial->assembly->parts().size()>2,"Missing child 2");
    const auto count=initial->assembly->parts().size();
    const auto total=scene.objectCount();
    auto state=[&](size_t node){
        auto* o=scene.findObject(id);probe::require(o&&o->assembly,"Lost test assembly");
        return Json::array({o->assembly->parts().size(),scene.objectCount(),
            scene.physicsStaticState(*o,node),scene.physicalType(*o,node)});
    };
    auto run=[&](size_t node,Request command,const char* name){
        scene.selectHierarchyObjects({id},node);
        const auto before=state(node);
        EditorHistory history;
        history.beginFrame(&scene);
        try{draw(command);}catch(...){history.endFrame();throw;}
        history.endFrame();
        const auto after=state(node);
        auto* selected=scene.selectedObject();
        auto detached=command==Request::Detach&&selected&&selected->id()!=id?selected->id():0;
        if(detached)previewIds_.push_back(detached);
        draw(Request::None);
        if(command==Request::Detach)
            probe::require(detached&&after[0]<count&&scene.objectCount()==total+1,"Detach failed");
        else if(command==Request::ToggleStatic)
            probe::require(after[2]==(before[2]==1?0:1),"Static switch failed");
        else probe::require(after[3]==(command==Request::Rigid?0:2),"Type switch failed");
        probe::require(history.undo()&&state(node)==before,"Inspector undo failed");
        draw(Request::None);
        probe::require(history.redo()&&state(node)==after,"Inspector redo failed");
        draw(Request::None);
        if(detached){
            probe::require(history.undo()&&state(node)==before&&!scene.findObject(detached),"Detach undo failed");
            previewIds_.pop_back();draw(Request::None);
        }
        inspectorLog_.push_back({{"node",node==Scene::noNode?-1:int(node)},{"action",name},{"before",before},{"after",after}});
    };
    for(size_t node:{size_t(2),size_t(Scene::noNode)}){
        for(int k=0;k<4;++k)run(node,Request::ToggleStatic,"static");
        run(node,Request::Rigid,"rigid");run(node,Request::Fracture,"fracture");
    }
    run(2,Request::Detach,"detach");
 }
 std::vector<Scene::SelectionItem> grabSelection_;
 Object::Id grip_=0;
 glm::vec3 grabPoint_{};
 std::uint64_t grabStart_=0;
 bool grabHeld_=false;
 bool grabTest()const{return profile_.contains("blast_test")&&profile_.at("blast_test").value("grab",false);}
#include "../../AI Builder/Tests/BlastGrab.h"
 std::uint64_t impactStart_=0,impactLast_=0;
 std::map<Object::Id,glm::vec3> staticPositions_;
 void resetStaticPositions(Scene& scene){
  for(const auto& [id,pos]:staticPositions_)if(auto* o=scene.findObject(id)){
   auto pose=o->transform();pose.position=pos;o->setTransform(pose);
  }
 }
 bool pressed_=false,released_=false,editedSurface_=false,movedSurface_=false;
 glm::vec3 probeOrigin_{},probeAim_{};
 float maxTravel_=0,heldTravel_=0,peakPivotError_=0;
 Json heldSurface_;
 unsigned clothStart_=0,releaseTick_=0;
 Json throwSample_,beforeRelease_,afterRelease_;
 // Only read GPU diagnostics during a managed density regression.
 std::map<Object::Id,Transform> fillPoses_;
 Json fluidTrace_;
 bool gasJet_=false;
 Json jetStats(Scene& scene){
  Object o("Jet probe");
  o.particleGenerator=profile_.at("jet").at("solid").get<bool>()?"particles.solid":"particles.fluid";
  return scene.particleGeneratorAction(o,"shotStats");
 }
 std::uint64_t fillStart_=0,fillLast_=0;
 void recordFluid(Scene& scene){
  auto tick=scene.editorPhysicsWorld()->SimulationRevision();
  if(tick==fillLast_)return;
  fillLast_=tick;
  for(auto& entry:fillPoses_){
   auto* o=scene.findObject(entry.first);
   if(!o||o->particleGenerator!="particles.fluid"||!o->specialRuntime)continue;
   auto& r=static_cast<particles::Population&>(*o->specialRuntime);
   Json row={{"tick",tick-fillStart_},{"ms",PhysicsWorld::FrameMilliseconds()},{"support",r.loadSteps}};
   if((tick-fillStart_)%5==0){
    const auto& g=*r.gpu;
    probe::require(g.Count()&&r.sweep,"Missing water in density test");
    auto m=r.sweep->measure(*g.buffer(),2*g.ActiveParticleRadius());
    row["occupancy"]=m.occupancy;row["peak"]=m.peak;row["speed"]=m.speed;
    row["mean_y"]=scene.particleGeneratorAction(*o,"stats").at("mean_y");
   }
   fluidTrace_.push_back(std::move(row));
  }
 }
 std::map<Object::Id,Json> particleBackup_;
 Json stackChecks_;
 unsigned stackLast_=0;
 bool dropTrace_=false;
 Json dropSamples_,placementSamples_;
 void restore(SceneManager& scenes){
  if(profile_.contains("particle_test")&&scenes.current()&&scenes.activationRevision()==activation_){
   auto& scene=*scenes.current();
   if(gasJet_)scene.probeParticleButton(scene.physicsSettings(),false);
   if(auto* p=scene.editorPhysicsWorld();p&&p->particleManager)
      p->particleManager->clear(particles::Source::Probe);
   for(auto& [id,data]:particleBackup_)if(auto* o=scene.findObject(id)){
    if(auto* physics=scene.editorPhysicsWorld();physics&&physics->particleManager)
        physics->particleManager->clear(particles::Source::Generator,id);
    o->specialRuntime.reset();o->specialData=data;
    if(auto it=fillPoses_.find(id);it!=fillPoses_.end())o->setTransform(it->second);
   }
  }
  gasJet_=false;particleBackup_.clear();fillPoses_.clear();fluidTrace_=nullptr;
  CudaDiagnostics::reset();
  if(pressed_&&!released_&&(profile_.contains("cloth_drag")||profile_.contains("cloth_stack"))&&scenes.current()&&scenes.activationRevision()==activation_)
    scenes.current()->surfacePointer({}, {}, {},false,false);
  if(scenes.current()&&scenes.activationRevision()==activation_){
   if(profile_.contains("blast_test")&&!previewIds_.empty()){
    if(grabTest()){
        if(grabHeld_)scenes.current()->surfacePointer(0,{},{},false,false);
        grip_=0;grabHeld_=false;
        scenes.current()->selectHierarchyItems(grabSelection_);grabSelection_.clear();
    }
    auto target=previewIds_.front();
    EditorHistory{}.collectProbe(*scenes.current(),target,false);
    for(auto& o:scenes.current()->objects())if(o->fractureOrigin==target)previewIds_.push_back(o->id());
   }
   for(auto id:previewIds_)scenes.current()->destroyObject(id);
  }
  previewIds_.clear();
  if(scenes.current()&&scenes.activationRevision()==activation_)resetStaticPositions(*scenes.current());
  staticPositions_.clear();
  if(scenes.currentName()==profile_.value("scene",std::string{})&&scenes.current())restoreTerrain(*scenes.current());
  if(scenes.currentName()==profile_.value("scene",std::string{})&&scenes.current())for(const auto& saved:materials_)for(const auto& o:scenes.current()->objects())if(o->id()==saved.id&&o->meshRenderer){o->meshRenderer->material=saved.material;o->meshRenderer->color=saved.color;o->meshRenderer->materialSlots=saved.slots;}
  materials_.clear();
  if(physicsConfigured_){
    physicsConfigured_=false;
    if(scenes.current()&&scenes.activationRevision()==activation_)scenes.current()->configurePhysics(originalPhysics_);
  }
  if(scenes.currentName()==originalScene_){if(haveCamera_&&scenes.current()&&scenes.current()->camera())static_cast<Camera&>(*scenes.current()->camera())=originalCamera_;}
  else if(!originalScene_.empty()){scenes.requestSwitch(originalScene_);restoreCamera_=haveCamera_;}
 }
 void finish(SceneManager& scenes,const std::string& failure={}){
  if(!active_)return;
  Json response={{"protocol",2},{"session",session_},{"id",id_},{"status",failure.empty()?"completed":"failed"},{"error",failure},{"run_directory",run_.generic_string()},{"variants",results_},{"profile",profile_},{"takeover_image","takeover.ppm"},{"restoration",{{"original_scene",originalScene_},{"scene_switch_may_rebuild_objects",originalScene_!=profile_.at("scene").get<std::string>()},{"render_settings","original settings were never overwritten"}}}};
  restore(scenes);active_=false;prepared_=false;error_=failure;write(run_/"result.json",response);write(directory_/"response.json",response);
 }
 std::vector<unsigned char> pixels(int width,int height){
  GLint framebuffer=0,buffer=0,alignment=0,readBuffer=0;glGetIntegerv(0x8CAA,&framebuffer);glGetIntegerv(0x88ED,&buffer);glGetIntegerv(GL_PACK_ALIGNMENT,&alignment);glGetIntegerv(0x0C02,&readBuffer);
  gl::BindFramebuffer(0x8CA8,0);glReadBuffer(GL_BACK);gl::BindBuffer(0x88EB,0);glPixelStorei(GL_PACK_ALIGNMENT,1);
  std::vector<unsigned char> data(std::size_t(width)*height*3);glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,data.data());
  glPixelStorei(GL_PACK_ALIGNMENT,alignment);gl::BindBuffer(0x88EB,buffer);gl::BindFramebuffer(0x8CA8,framebuffer);glReadBuffer(readBuffer);return data;
 }
 Clock::time_point textureStart_{},textureReady_{};
 double pumpPeak_=0,waitFramePeak_=0;
 int textureFrames_=0;
 bool panelReady(const Json& preview){
  const auto* model=Prefab::find(preview.at("name").get<std::string>());
  probe::require(model!=nullptr,"Missing panel model");
  if(textureStart_==Clock::time_point{})textureStart_=Clock::now();
  bool ready=false;
  if(preview.contains("material")){
   const auto* material=MaterialLibrary::find(preview.at("material").get<std::string>());
   probe::require(material!=nullptr,"Missing panel material");
   ready=TextureResources::prepare(material->settings);
  }else ready=TextureResources::prepareModel(*model);
  if(auto* pool=TextureResources::current())pumpPeak_=std::max(pumpPeak_,pool->lastPumpMs);
  if(ready&&textureReady_==Clock::time_point{})textureReady_=Clock::now();
  if(!ready)++textureFrames_;
  return ready;
 }
 bool freezeImpact_=false;
 static Json fractureSurface(const Object& obj){
    Json data;
    if(!obj.meshRenderer)return data;
    const auto& r=*obj.meshRenderer;
    data["id"]=r.material.id;data["gem"]=r.material.diamond;data["transmission"]=r.material.transmission;
    data["slots"]=Json::array();
    for(const auto& slot:r.materialSlots)data["slots"].push_back({slot.material.id,slot.material.texture.filename().string(),
        slot.material.normalTexture.filename().string(),slot.material.roughnessTexture.filename().string()});
    if(const auto& m=r.importedModel){
        data["triangles"]=m->indices.size()/3;
        for(const auto& part:m->parts)data["parts"].push_back(part.mesh->indices.size()/3);
    }
    return data;
 }
 void resetPhase(){freezeImpact_=false;textureStart_=textureReady_={};textureFrames_=0;waitFramePeak_=pumpPeak_=0;warmFrames_=stableFrames_=0;thumbnail_.clear();lumaTrace_=Json::array();samples_.clear();captured_=ready_=false;skipSample_=true;phaseStart_=Clock::now();}
 static Json stats(const std::vector<double>& data){if(data.empty())return nullptr;auto sorted=data;std::sort(sorted.begin(),sorted.end());double sum=0;for(double v:sorted)sum+=v;return{{"count",sorted.size()},{"mean_ms",sum/sorted.size()},{"p95_ms",sorted[std::size_t(std::ceil(sorted.size()*.95))-1]},{"max_ms",sorted.back()}};}
 static void patchSettings(RenderSettings& out,const Json& values){
  for(auto i=values.begin();i!=values.end();++i){const auto& k=i.key();const auto& v=i.value();
   if(k=="ao")out.ambientOcclusion.enabled=v.get<bool>();else if(k=="ssr")out.screenSpaceReflections.enabled=v.get<bool>();else if(k=="ssgi")out.screenSpaceGI.enabled=v.get<bool>();else if(k=="bloom")out.bloom.enabled=v.get<bool>();else if(k=="fog")out.volumetricFog.enabled=v.get<bool>();else if(k=="lens_flare")out.lensFlare.enabled=v.get<bool>();else if(k=="skybox")out.skybox=v.get<bool>();else if(k=="ray_tracing")out.rayTracing=v.get<bool>();
   else if(k=="fog_reference")out.volumetricFog.referenceFogSampling=v.get<bool>();
   else if(k=="fog_adaptive")out.volumetricFog.adaptiveSunScatter=v.get<bool>();
   else if(k=="fog_sun")out.volumetricFog.sunScatter=v.get<float>();
   else if(k=="fog_local")out.volumetricFog.localScatter=v.get<float>();
   else if(k=="fog_ambient")out.volumetricFog.ambientScatter=v.get<float>();
   else if(k=="fog_sky")out.volumetricFog.skyInfluence=v.get<float>();
   else if(k=="fog_density")out.volumetricFog.density=v.get<float>();
   else if(k=="depth_test")out.depthTest=v.get<bool>();else if(k=="depth_write")out.depthWrite=v.get<bool>();else if(k=="cull_back_faces")out.cullBackFaces=v.get<bool>();
   else if(k=="sky_environment")out.skyEnvironment=v.get<std::string>()=="museum"?SkyEnvironment::Museum:v.get<std::string>()=="spongebob"?SkyEnvironment::SpongeBob:SkyEnvironment::Sky;
   else if(k=="aa"){const auto a=v.get<std::string>();out.antiAliasing.mode=a=="off"?AntiAliasingMode::Off:a=="fxaa"?AntiAliasingMode::FXAA:a=="smaa"?AntiAliasingMode::SMAA:AntiAliasingMode::TAA;}
   else if(k=="ray_resolution")out.rayParameters.resolution=v.get<float>();
   else if(k=="ray_samples")out.rayParameters.samples=v.get<int>();
   else if(k=="ray_gi_samples")out.rayParameters.giSamples=v.get<int>();
   else if(k=="ray_bounces")out.rayParameters.bounces=v.get<int>();
   else if(k=="gi_mode")out.rayParameters.radianceCascades=v.get<std::string>()=="radiance_cascades";
   else if(k=="terrain_pom_shadows")out.terrainPomShadows=v.get<bool>();
   else if(k=="exposure")out.lighting().exposureEV=v.get<float>();else if(k=="ambient")out.lighting().environmentStrength=v.get<float>();else if(k=="shadow_distance")out.directionalShadows.distance=v.get<float>();
   else if(k=="anisotropic_filtering")out.anisotropicFiltering=v.get<int>();
   else if(k=="ao_quality")out.ambientOcclusion.quality=v.get<int>();else if(k=="ssr_quality")out.screenSpaceReflections.quality=v.get<int>();else if(k=="ssgi_quality")out.screenSpaceGI.quality=v.get<int>();
   else if(k=="ao_radius")out.ambientOcclusion.radius=v.get<float>();else if(k=="ssgi_radius")out.screenSpaceGI.radius=v.get<float>();else if(k=="ssr_distance")out.screenSpaceReflections.distance=v.get<float>();
   else if(k=="ao_strength")out.ambientOcclusion.strength=v.get<float>();else if(k=="ssr_strength")out.screenSpaceReflections.strength=v.get<float>();else if(k=="ssgi_strength")out.screenSpaceGI.strength=v.get<float>();
  }
 }
 void patchObjects(Scene& scene,const Json& edits){
  for(const auto& edit:edits){Object* object=nullptr;for(const auto& o:scene.objects())if(o->name==edit.at("name").get<std::string>()){probe::require(object==nullptr,"Object selector is ambiguous");object=o.get();}probe::require(object&&object->meshRenderer,"Material target not found");
   if(std::none_of(materials_.begin(),materials_.end(),[&](const auto& b){return b.id==object->id();}))materials_.push_back({object->id(),object->meshRenderer->material,object->meshRenderer->color,object->meshRenderer->materialSlots});
   if(edit.contains("static_position")){
    probe::require(profile_.value("pause_simulation",true)&&object->body&&object->body->GetProperties().isStatic
        &&!object->assembly&&!object->softBody&&!object->surfaceBody,"Position override requires a paused static rigid object");
    auto pose=object->transform();staticPositions_.try_emplace(object->id(),pose.position);
    const auto& xyz=edit.at("static_position");
    pose.position={xyz[0].get<float>(),xyz[1].get<float>(),xyz[2].get<float>()};
    object->setTransform(pose);
   }
   if(edit.contains("terrain")){
    probe::require(object->meshRenderer->terrainEnabled,"Terrain target is not enabled");const auto& t=edit.at("terrain");const int layer=t.at("layer");auto& surface=TerrainSurfaceLibrary::instance().surfaces[layer];pomBackups_.try_emplace(layer,SurfaceBackup{surface.pom,surface.heightMeters,surface.tileMeters,surface.roughnessScale,surface.roughnessOffset,surface.normalStrength});surface.pom=t.value("pom",surface.pom)&&surface.hasHeightMap;if(t.contains("height_meters"))surface.heightMeters=t.at("height_meters").get<float>();if(t.contains("tile_meters"))surface.tileMeters=t.at("tile_meters").get<float>();if(t.contains("roughness_scale"))surface.roughnessScale=t.at("roughness_scale").get<float>();if(t.contains("roughness_offset"))surface.roughnessOffset=t.at("roughness_offset").get<float>();if(t.contains("normal_strength"))surface.normalStrength=t.at("normal_strength").get<float>();
    TerrainBrush brush;brush.tool=TerrainTool::Texture;brush.texture=layer;brush.radius=t.at("radius");brush.strength=8;
    const glm::vec3 point(t.at("position")[0].get<float>(),t.at("position")[1].get<float>(),t.at("position")[2].get<float>());
    const auto capture=[&](Object& o){if(std::none_of(terrainBackups_.begin(),terrainBackups_.end(),[&](const auto& b){return b.id==o.id();}))terrainBackups_.push_back({o.id(),o.meshRenderer->terrain});};
    if(object->meshRenderer->terrainOwner){for(const auto& o:scene.objects())if(o->meshRenderer&&o->meshRenderer->terrainEnabled&&o->meshRenderer->terrain)capture(*o);const std::array<glm::vec3,1> points{point};scene.brushTerrainWorld(object->meshRenderer->terrainOwner,points,brush,.75f,false,capture);}
    else{capture(*object);auto data=std::make_shared<TerrainData>(*object->meshRenderer->terrain);const auto matrix=object->terrainMatrix();data->brush(glm::vec3(glm::inverse(matrix)*glm::vec4(point,1)),object->transform().scale,brush,.75f);object->meshRenderer->terrain=std::move(data);}
   }
   const auto values=edit.value("material",Json::object());auto patch=[&](MaterialSettings& m,glm::vec3& color){for(auto i=values.begin();i!=values.end();++i){if(i.key()=="roughness")m.roughness=i.value().get<float>();else if(i.key()=="metallic")m.metallic=i.value().get<float>();else if(i.key()=="transmission")m.transmission=i.value().get<float>();
    else if(i.key()=="volume_scatter")m.volumeScatter=i.value().get<float>();
    else if(i.key()=="clearcoat")m.clearcoat=i.value().get<float>();
    else if(i.key()=="opacity")m.opacity=i.value().get<float>();else if(i.key()=="color")color={i.value()[0].get<float>(),i.value()[1].get<float>(),i.value()[2].get<float>()};}};
   patch(object->meshRenderer->material,object->meshRenderer->color);for(auto& slot:object->meshRenderer->materialSlots)patch(slot.material,slot.color);
  }
 }
 static Json terrainGeometry(const Object& object){
  const auto& m=*object.meshRenderer;const auto& data=*m.terrain;const auto region=data.baseGridRegion();
  Json value={{"base_vertices",std::size_t(region.z-region.x+1)*(region.w-region.y+1)},{"base_triangles",std::size_t(region.z-region.x)*(region.w-region.y)*2},{"collision_triangles",0},{"collision_heightfield_samples",0}};
  if(object.body){const auto* actor=object.body->GetActor();for(physx::PxU32 i=0;i<actor->getNbShapes();++i){physx::PxShape* shape=nullptr;actor->getShapes(&shape,1,i);const auto& geometry=shape->getGeometry();if(geometry.getType()==physx::PxGeometryType::eTRIANGLEMESH)value["collision_triangles"]=value["collision_triangles"].get<std::size_t>()+static_cast<const physx::PxTriangleMeshGeometry&>(geometry).triangleMesh->getNbTriangles();if(geometry.getType()==physx::PxGeometryType::eHEIGHTFIELD){const auto* field=static_cast<const physx::PxHeightFieldGeometry&>(geometry).heightField;value["collision_heightfield_samples"]=value["collision_heightfield_samples"].get<std::size_t>()+std::size_t(field->getNbRows())*field->getNbColumns();}}}
  if(m.terrainLodGpu){std::size_t count=0,budget=0;bool complete=true;for(const auto& patch:m.terrainLodGpu->patches()){const auto indices=patch.mesh->indices();budget+=indices.size()/3;if(budget>200000){complete=false;break;}const auto vertices=patch.mesh->vertices();for(std::size_t i=0;i+2<indices.size();i+=3){const auto a=vertices[indices[i]].position,b=vertices[indices[i+1]].position,c=vertices[indices[i+2]].position;const auto normal=glm::cross(b-a,c-a);if(glm::dot(normal,normal)>1e-18f)++count;}}if(complete)value["local_render_surface_triangles"]=count;}
  return value;
 }
 static Json snapshot(SceneManager& scenes,const RenderSettings& settings){
  Json value={{"raster_debug",scenes.current()?scenes.current()->rasterDebugText():std::string{}},{"scene",scenes.currentName()},{"activation",scenes.activationRevision()},{"objects",Json::array()},{"settings",{{"skybox",settings.skybox},{"sky_environment",settings.skyEnvironment==SkyEnvironment::Museum?"museum":settings.skyEnvironment==SkyEnvironment::SpongeBob?"spongebob":"sky"},{"ao",settings.ambientOcclusion.enabled},{"ssr",settings.screenSpaceReflections.enabled},{"ssgi",settings.screenSpaceGI.enabled},{"ray_tracing",settings.rayTracing},{"gi_mode",settings.rayParameters.radianceCascades?"radiance_cascades":"per_pixel"},{"fog",settings.volumetricFog.enabled},{"fog_density",settings.volumetricFog.density},{"fog_sun",settings.volumetricFog.sunScatter},{"fog_local",settings.volumetricFog.localScatter},{"fog_ambient",settings.volumetricFog.ambientScatter},{"fog_sky",settings.volumetricFog.skyInfluence},{"shadow_distance",settings.directionalShadows.distance},{"terrain_pom_shadows",settings.terrainPomShadows}}},{"scene_default_pom_shadows",scenes.current()?scenes.current()->terrainPomShadowsDefault():false}};
  if(auto* scene=scenes.current()){if(scene->camera())value["camera"]=camera(*scene->camera());value["script_error"]=scene->scriptError();const auto physics=scene->physicsSettings();value["physics"]={{"gpu",physics.useGpu},{"launch_status",scene->physicsLaunchStatus()},{"terrain_editing",scene->terrainEditor().editing},{"middle_launch",physics.middleLaunch},{"projectile_type",physics.projectileType},{"projectile_model",physics.projectile},{"launch_size",physics.launchSize},{"launch_speed",physics.launchSpeed},{"soft_resolution",physics.softResolution},{"error",physics.error},{"paused",scene->paused()}};value["ray_status"]=scene->rayTracingDebugText();
   value["special_types"]=Json::array();for(const auto& type:scene->specialObjectTypes())value["special_types"].push_back({{"id",type.id},{"name",type.name}});
   for(const auto& o:scene->objects()){if(value["objects"].size()>=4096){value["objects_truncated"]=true;break;}const auto t=o->transform();Json item={{"id",o->id()},{"name",o->name},{"position",{t.position.x,t.position.y,t.position.z}},{"rigid_body",bool(o->body)},{"soft_body",bool(o->softBody)}};if(!o->particleGenerator.empty()){item["particle_generator"]=o->particleGenerator;item["generator_data"]=o->specialData;}if(!o->specialType.empty()){item["special_type"]=o->specialType;item["special_data"]=o->specialData;}if(o->meshRenderer){const auto& m=*o->meshRenderer;if(m.terrainEnabled&&m.terrain)item["terrain"]={{"surface_mask",m.terrain->surfaceMask},{"resolution",m.terrain->resolution},{"surface_revision",m.terrain->surfaces.revision()},{"geometry",terrainGeometry(*o)}};item["material"]={{"roughness",m.material.roughness},{"metallic",m.material.metallic},{"color",{m.color.x,m.color.y,m.color.z}},{"slots",m.materialSlots.size()}};}value["objects"].push_back(item);}
  }value["terrain_textures"]=Json::array();for(const auto& s:TerrainSurfaceLibrary::instance().surfaces)value["terrain_textures"].push_back({{"id",s.id},{"name",s.name},{"pom",s.pomEnabled()},{"has_height_map",s.hasHeightMap},{"has_normal_map",s.hasNormalMap},{"has_roughness_map",s.hasRoughnessMap},{"has_ao_map",s.hasAOMap},{"height_meters",s.heightMeters},{ "tile_meters",s.tileMeters},{"roughness_scale",s.roughnessScale},{"roughness_offset",s.roughnessOffset},{"normal_strength",s.normalStrength},{"effective_normal_strength",s.effectiveNormalStrength()},{"load_starts",s.loadStarts},{"decode_loads",s.decodeLoads},{"disk_loads",s.diskLoads},{"last_load_ms",s.pixels?s.pixels->loadMilliseconds:0.0}});value["anisotropic_filtering"]={{"requested",TextureFiltering::requested()},{"effective",TextureFiltering::effective()},{"maximum",TextureFiltering::maximum()},{"terrain_actual",TerrainSurfaceGpu::acquire()->appliedFiltering()}};value["terrain_gpu_uploads"]=TerrainSurfaceGpu::acquire()->uploads();value["terrain_texture_resolution"]=TerrainSurfaceLibrary::instance().resolution;const auto streaming=scenes.current()?scenes.current()->terrainStreamingStatistics():TerrainStreamingStatistics{};value["terrain_streaming"]={{"tiles",streaming.tiles},{"detailed",streaming.detailed},{"pending",streaming.pending},{"error",streaming.error}};const auto bounds=TerrainSurfaceGpu::acquire()->auditHeightBounds();value["terrain_height_bounds"]={{"layers",bounds.layers},{"levels",bounds.levels},{"mismatched_levels",bounds.mismatchedLevels}};return value;
 }
 void saveImage(const fs& path,int width,int height){writeImage(path,width,height,pixels(width,height));}
 std::unique_ptr<PrefabPreviewRenderer> panel_;
 Clock::time_point releasePanel_{};
 static void previewMaterial(auto& target,const Json& preview){
  if(!preview.contains("material"))return;
  const auto* d=MaterialLibrary::find(preview.at("material").get<std::string>());
  probe::require(d!=nullptr,"Unknown preview material");
  target.material=d->settings;target.color=d->color;target.surface=d->surface;
  for(auto& slot:target.materialSlots)slot={d->settings,d->color,d->surface};
 }
 void capturePanel(SceneManager& scenes,const Json& preview){
  const auto* prefab=Prefab::find(preview.at("name").get<std::string>());
  probe::require(prefab!=nullptr,"Panel prefab unavailable");
  // Run the UI renderer on the current GL context after scene timing has finished.
  constexpr int width=900,height=720;
  const bool cold=!panel_;
  const auto start=Clock::now();
  bool reused=false;
  auto draft=Prefab::prepare(*prefab,&reused);previewMaterial(draft,preview);
  if(preview.contains("ground_size")){
      const auto size=preview.at("ground_size").get<float>();
      draft.initialScale*=glm::vec3(size,1,size);
      results_.back()["ground_tiling"]={draft.material.tiling.x,draft.material.tiling.y};
  }
  if(!panel_)panel_=std::make_unique<PrefabPreviewRenderer>(Prefab::assetsDirectory(),scenes.renderResources()->lighting);
  const auto uploads=panel_->modelUploads(),reuses=panel_->modelReuses();
  panel_->setModel(draft);
  const auto prepared=Clock::now();
  const auto& light=settings_.lighting();
  const auto texture=panel_->render(draft,width,height,.6f,.3f,1.f,settings_.lightingModel,
      light.exposureEV,light.environmentStrength,true,false,false,false,false,settings_.rayTracing,
      settings_.rayParameters,settings_.caustics,settings_.bloom,
      PreviewIllumination::from(scenes.current(),scenes.renderResources()->environment.get(),scenes.renderResources()->lighting));
  const auto submitted=Clock::now();
  releasePanel_=Clock::now()+std::chrono::seconds(10);
  std::vector<unsigned char> data(width*height*3);
  GLint oldTexture=0,pack=0,alignment=0;
  glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTexture);glGetIntegerv(0x88ED,&pack);
  glGetIntegerv(GL_PACK_ALIGNMENT,&alignment);
  gl::BindBuffer(0x88EB,0);glPixelStorei(GL_PACK_ALIGNMENT,1);
  glBindTexture(GL_TEXTURE_2D,texture);glGetTexImage(GL_TEXTURE_2D,0,GL_RGB,GL_UNSIGNED_BYTE,data.data());
  glBindTexture(GL_TEXTURE_2D,oldTexture);glPixelStorei(GL_PACK_ALIGNMENT,alignment);gl::BindBuffer(0x88EB,pack);
  const auto ms=[&](auto end){return std::chrono::duration<double,std::milli>(end-start).count();};
  const auto readback=Clock::now();
  if(auto* pool=TextureResources::current()){
   results_.back()["resources"]={{"texture_hits",pool->hits},{"direct",pool->direct},{"started",pool->started},
      {"streamed",pool->streamed},{"slices",pool->slices},{"stream_bytes",pool->uploadedBytes},
      {"urgent",pool->urgentLoads},{"failed",pool->failed},{"pump_total_ms",pool->totalPumpMs},
      {"pump_peak_ms",pumpPeak_},{"waiting_frame_max_ms",waitFramePeak_},{"waiting_frames",textureFrames_},
      {"load_ms",std::chrono::duration<double,std::milli>(textureReady_-textureStart_).count()},
      {"request_to_readback_ms",std::chrono::duration<double,std::milli>(readback-textureStart_).count()}};
  }
  if(auto* programs=ProgramResources::current())
   results_.back()["program_cache"]={{"hits",programs->hits()},{"compiled",programs->compiled()},
      {"saved",programs->saved()},{"prewarmed",programs->warmed},{"draw_variants",programs->drawVariants},{"draw_warmup_ms",programs->drawWarmupMs},{"async",programs->asynchronous()}};
  results_.back()["preview_geometry"]={{"imported",bool(draft.imported)},{"source_reused",reused},
      {"parses",draft.imported&&!reused?1:0},{"mesh_uploads",panel_->modelUploads()-uploads},
      {"mesh_reuses",panel_->modelReuses()-reuses}};
  results_.back()["preview_timing"]={{"cold",cold},{"linked_passes_reused",panel_->reusedLighting()},
      {"prepare_ms",ms(prepared)},{"submitted_ms",ms(submitted)},{"readback_complete_ms",ms(readback)}};
  if(auto lighting=scenes.renderResources()->lighting){
      results_.back()["surface_cache"]=lighting->surfaceStats();
      for(const auto& [pass,program]:lighting->passes())results_.back()["lighting_programs"][pass]=program;
  }
  writeImage(run_/(std::to_string(variant_)+"-panel.ppm"),width,height,data);
 }
 static void writeImage(const fs& path,int width,int height,const std::vector<unsigned char>& data){std::ofstream out(path,std::ios::binary);out<<"P6\n"<<width<<' '<<height<<"\n255\n";for(int y=height-1;y>=0;--y)out.write(reinterpret_cast<const char*>(data.data()+std::size_t(y)*width*3),width*3);if(!out)throw std::runtime_error("Cannot save probe image");}
public:
 float frameDelta(float value)const{return active_&&profile_.value("pause_simulation",true)?0.f:value;}
 float renderTime(float value)const{return active_&&!profile_.value("fixed_time",Json(0)).is_null()?profile_.value("fixed_time",Json(0)).get<float>():value;}
 bool paused()const{return active_&&(profile_.value("pause_simulation",true)||freezeImpact_);}
 void afterOverlay(int width,int height){if(active_)announced_=true;if(active_&&prepared_&&!overlayCaptured_&&!ready_){saveImage(run_/"takeover.ppm",width,height);overlayCaptured_=true;}}
 explicit RuntimeProbe(const fs& base){
#ifdef _WIN32
  const auto pid=GetCurrentProcessId();
#else
  const auto pid=0;
#endif
  directory_=base/std::to_string(pid);CudaDiagnostics::setLog(directory_/"cuda-errors.log");std::filesystem::create_directories(directory_);session_=std::to_string(epoch())+"-"+std::to_string(Clock::now().time_since_epoch().count());
 }
 ~RuntimeProbe(){CudaDiagnostics::reset();std::error_code ec;std::filesystem::remove(directory_/"status.json",ec);}
 bool active()const noexcept{return active_;}
 bool rayDiagnostics()const noexcept{return active_&&rayDiagnostics_&&settings_.rayTracing;}
 const RenderSettings& settings()const{return settings_;}
 void poll(SceneManager& scenes,const RenderSettings& defaults,const std::string& engineError){
  if(panel_&&!active_&&Clock::now()>=releasePanel_)panel_.reset();
  const auto now=Clock::now();
  if(active_&&switchPending_&&announced_){scenes.requestSwitch(profile_.at("scene").get<std::string>());switchPending_=false;}
  if(active_&&(!engineError.empty()||std::chrono::duration<double>(now-started_).count()>profile_.at("timeout_seconds").get<double>()))finish(scenes,engineError.empty()?"Runtime test timed out (scene not ready, minimized window or unstable picture)":engineError);
  if(now>=nextPoll_){nextPoll_=now+std::chrono::milliseconds(100);const auto request=directory_/"request.json";
   if(std::filesystem::exists(request)){
    Json command;try{
     probe::require(std::filesystem::file_size(request)<256*1024,"Request is too large");std::ifstream in(request);in>>command;in.close();std::filesystem::remove(request);probe::validate(command);probe::require(command.at("session")==session_,"Runtime session changed; reconnect");
     if(command.at("command")=="inspect"){write(directory_/"response.json",{{"protocol",2},{"session",session_},{"id",command.at("id")},{"status","inspected"},{"snapshot",snapshot(scenes,defaults)}});}
     else if(command.at("command")=="cancel"){if(active_&&command.at("id")==id_)finish(scenes,"Cancelled by client");}
     else{
      probe::require(!active_,"Runtime probe is busy");id_=command.at("id");profile_=command.at("profile");run_=directory_/"runs"/id_;probe::require(!std::filesystem::exists(run_),"Request id was already used");
      originalScene_=scenes.currentName();haveCamera_=scenes.current()&&scenes.current()->camera();if(haveCamera_)originalCamera_=*scenes.current()->camera();
      switchPending_=true;announced_=false;std::filesystem::create_directories(run_);baseSettings_=profile_.value("settings_base",std::string("current"))=="defaults"?RenderSettings{}:defaults;
      settings_=baseSettings_;appliedVariant_=-1;overlayCaptured_=false;
      rayDiagnostics_=false;variant_=0;results_=Json::array();materials_.clear();active_=true;prepared_=false;error_.clear();started_=now;activation_=0;runWidth_=runHeight_=0;resetPhase();
     }
    }catch(const std::exception& e){std::error_code ec;std::filesystem::remove(request,ec);const auto badId=command.is_object()&&command.contains("id")&&command["id"].is_string()?command["id"].get<std::string>():std::string{};write(directory_/"response.json",{{"session",session_},{"id",badId},{"status","failed"},{"error",e.what()}});}
   }
  }
  if(now>=nextStatus_){nextStatus_=now+std::chrono::milliseconds(500);Json status={{"protocol",2},{"session",session_},{"heartbeat_ms",epoch()},{"busy",active_},{"takeover",active_},{"scene",scenes.currentName()},{"width",width_},{"height",height_},{"phase",active_?(ready_?"sampling":"warming"):"idle"},{"error",engineError.empty()?error_:engineError},{"id",id_},{"gpu",reinterpret_cast<const char*>(glGetString(GL_RENDERER))}};if(scenes.current()&&scenes.current()->camera())status["camera"]=camera(*scenes.current()->camera());write(directory_/"status.json",status);}
 }
 bool testingPhysics() const {return physicsConfigured_;}
 void beforeScene(Scene& scene,SceneManager& scenes,const PhysicsSettings& defaults){
  if(!active_){if(restoreCamera_&&scenes.currentName()==originalScene_&&scene.camera()){static_cast<Camera&>(*scene.camera())=originalCamera_;scene.camera()->reset();restoreCamera_=false;}return;}if(switchPending_)return;probe::require(scenes.currentName()==profile_.at("scene").get<std::string>(),"Scene changed during capture");
  if(!prepared_){
   activation_=scenes.activationRevision();prepared_=true;collisionChecks_=Json::array();
   if(profile_.contains("cuda_diagnostics")){
    const auto mode=profile_.at("cuda_diagnostics").get<std::string>();
    CudaDiagnostics::reset(mode.starts_with("sync"),mode.ends_with("_no_pairs"));
   }
   if(profile_.contains("physics_mode"))beginPhysics(scene,defaults);
   if(profile_.contains("particle_test")){
    probe::require(scene.editorPhysicsWorld()&&scene.editorPhysicsWorld()->UsesGpu(),"Particle tests require GPU mode");
    const auto mode=profile_.at("particle_test");
    const bool densityRun=mode=="densewater"||mode=="sparsemix"||mode=="sparseoutside";
    if(densityRun){
     fillStart_=fillLast_=scene.editorPhysicsWorld()->SimulationRevision();
     fluidTrace_=Json::array();
    }
    gasJet_=mode=="gasjet";
    if(gasJet_){
     fillStart_=fillLast_=scene.editorPhysicsWorld()->SimulationRevision();
     fluidTrace_=Json::array();
     scene.probeParticleButton(defaults,false);
    }else if(mode=="waternear"||mode=="waterfar"){
     auto* selected=scene.selectedObject();
     float x=profile_.at("camera").at("position").at(0).get<float>();
     auto& o=scene.createParticleGenerator("particles.fluid",{x,1.8f,mode=="waternear"?2.f:-2.f});
     previewIds_.push_back(o.id());
     scene.selectObject(selected);
     particleBackup_[o.id()]=o.specialData;
     auto pose=o.transform();pose.scale={2.21f,1.61f,.21f};o.setTransform(pose);
     o.specialData["particleRadius"]=.1f;
     scene.particleGeneratorAction(o,"generate");
    }else if(mode=="gasboth"||mode=="gasswap"||mode=="gasfar"||mode=="gasverify"){
     auto* previous=scene.selectedObject();
     fillStart_=fillLast_=scene.editorPhysicsWorld()->SimulationRevision();
     fluidTrace_=Json::array();
     try{
      for(bool solid:{false,true}){
       float side=(solid!=(mode=="gasswap"))?5.f:-5.f;
       auto& o=scene.createParticleGenerator(solid?"particles.solid":"particles.fluid",{side,3.f,mode=="gasfar"?8.f:0.f});
       previewIds_.push_back(o.id());
       particleBackup_[o.id()]=o.specialData;
       auto t=o.transform();t.scale={1.201f,.601f,1.201f};o.setTransform(t);
       o.specialData["particleRadius"]=.03f;
       scene.particleGeneratorAction(o,"generate");
      }
     }catch(...){scene.selectObject(previous);throw;}
     scene.selectObject(previous);
    }else if(mode=="placement"){
     auto* previous=scene.selectedObject();
     try{
      for(const char* name:{"particles.fluid","particles.solid"}){
       probe::require(scene.previewPrefab(name,720,450,1440,900)&&scene.dropPrefab(name,720,450,1440,900),"Generator placement failed");
       auto* obj=scene.selectedObject();
       probe::require(obj!=nullptr,"Missing generator");
       previewIds_.push_back(obj->id());
       probe::require(obj->particleGenerator==name&&obj->specialBox&&!obj->specialRuntime,"Invalid generator preview");
       auto pose=obj->transform();
       pose.position={0,obj->particleGenerator=="particles.solid"?2.5f:1.f,0};
       pose.rotationDegrees={12,31,4};pose.scale={2.3f,.95f,1.55f};obj->setTransform(pose);
       particleBackup_[obj->id()]=obj->specialData;
       const auto first=scene.particleGeneratorAction(*obj,"generate");
       probe::require(scene.particleGeneratorAction(*obj,"generate")==first,"Regeneration changed count");
       if(obj->particleGenerator=="particles.solid"){
        auto* fluid=scene.findObject(previewIds_[previewIds_.size()-2]);
        probe::require(fluid&&fluid->particleGenerator=="particles.fluid","Missing placed fluid");
        const auto originalData=obj->specialData;
        const auto fluidBefore=scene.particleGeneratorAction(*fluid,"stats");
        for(bool resized:{true,false}){
         if(resized)obj->specialData["particleRadius"]=.05f;
         else obj->specialData=originalData;
         scene.particleGeneratorAction(*obj,"generate");
         const auto stats=scene.particleGeneratorAction(*fluid,"stats");
         probe::require(stats.at("count")==fluidBefore.at("count")&&stats.at("radius")==fluidBefore.at("radius"),"Solid resize changed fluid");
        }
        auto& extra=scene.createParticleGenerator("particles.solid",{0,2,0});
        previewIds_.push_back(extra.id());
        scene.particleGeneratorAction(extra,"generate");
        std::weak_ptr<ObjectRuntime> owned=extra.specialRuntime;
        auto extraId=extra.id();scene.destroyObject(extraId);
        previewIds_.pop_back();
        probe::require(owned.expired(),"Deleted generator retained its particles");
        probe::require(scene.particleGeneratorAction(*obj,"stats").at("count")==first,"Deletion changed another population");
       }
      }
     }catch(...){scene.cancelPrefabPreview();scene.selectObject(previous);throw;}
     scene.selectObject(previous);
    }else for(auto& obj:scene.objects())if(obj->particleGenerator=="particles.fluid"||obj->particleGenerator=="particles.solid"){
     const bool solid=obj->particleGenerator=="particles.solid";
     if(solid&&mode=="densewater")continue;
     if((solid&&(mode=="water"||mode=="thresholds"))||(!solid&&mode=="sand"))continue;
     probe::require(!obj->specialRuntime,"Particle generator already in use");
     particleBackup_[obj->id()]=obj->specialData;
     if(mode=="shot"){
      probe::require(scene.particleGeneratorAction(*obj,"testShot")==83,"Expected 83 particles for the first 5000/s frame");
      continue;
     }
     if(mode=="thresholds"){
      obj->specialData["thin"]=.348f;
      obj->specialData["deep"]=.081f;
     }
     if(densityRun){
      auto t=obj->transform();
      fillPoses_[obj->id()]=t;
      t.scale=solid?glm::vec3(1.351f,.901f,.901f):glm::vec3(5.6f,2.403f,3.6f);
      t.position=solid?glm::vec3(1.1f,2.55f,mode=="sparseoutside"?3.25f:0.f):glm::vec3(0,1.712175f,0);
      obj->setTransform(t);
      obj->specialData["particleRadius"]=solid?.045f:.027f;
      if(solid)continue;
     }
     obj->specialData["points"]=mode=="points";
     scene.particleGeneratorAction(*obj,"generate");
    }
   }
   auto spawn=[&](const Json& preview){
    const auto& p=preview.at("position");
    auto* object=scene.spawnPrefab(preview.at("name").get<std::string>(),{p[0].get<float>(),p[1].get<float>(),p[2].get<float>()},preview.value("ground_size",1.f),profile_.contains("cuda_diagnostics")||preview.contains("collision_roundtrip"));
    probe::require(object!=nullptr,"Preview prefab unavailable");previewIds_.push_back(object->id());
    if(preview.contains("scale")||preview.contains("rotation")){
     auto pose=object->transform();
     const auto vector=[](const Json& a){return glm::vec3(a[0].get<float>(),a[1].get<float>(),a[2].get<float>());};
     if(preview.contains("scale"))pose.scale=vector(preview.at("scale"));
     if(preview.contains("rotation"))pose.rotationDegrees=vector(preview.at("rotation"));
     object->setTransform(pose);
    }
    if(preview.contains("collision_roundtrip"))roundTrip(scene,*object,preview.at("collision_roundtrip").get<std::string>());
    if(object->meshRenderer)previewMaterial(*object->meshRenderer,preview);
    if(preview.contains("pbr")){
        probe::require(bool(object->meshRenderer),"PBR overrides require a mesh");
        auto& renderer=*object->meshRenderer;
        const auto& values=preview.at("pbr");
        renderer.color={values[0].get<float>(),values[1].get<float>(),values[2].get<float>()};
        auto apply=[&](auto& m){m.roughness=values[3].get<float>();m.metallic=values[4].get<float>();};
        apply(renderer.material);
        for(auto& slot:renderer.materialSlots)apply(slot.material);
    }
   };
   if(profile_.contains("preview_prefab")&&!profile_.at("preview_prefab").value("panel_only",false))spawn(profile_.at("preview_prefab"));
   dropTrace_=false;
   if(profile_.contains("cloth_drop")){
    const auto mode=profile_.at("cloth_drop").get<std::string>();
    dropTrace_=!mode.ends_with("_time");
    dropSamples_=Json::object();stackLast_=0;
    int j=0;
    for(const auto& preset:clothPresets){
     auto* o=scene.spawnPrefab(preset.label,{-6.f+4.f*j++,6.f,8.f},.87f,true);
     probe::require(o!=nullptr,"Missing drop prefab");
     previewIds_.push_back(o->id());
     probe::require(o->surfaceBody&&o->surfaceBody->cloth(),"Missing drop cloth");
     if(mode=="controls"){
      // Exercise the inspector configuration path on temporary actors only.
      auto& cfg=o->specialData["surfaceBody"];
      cfg["clothThickness"]=.0011f;cfg["bendDamping"]=.035f;
      cfg["airFlutter"]=.35f;cfg["airCupping"]=1.4f;cfg["airLateral"]=.2f;
      o->prepareSurface(*scene.editorPhysicsWorld());
      probe::require(o->surfaceBody&&o->surfaceError.empty(),"Cloth controls failed");
     }
     o->surfaceBody->referenceAirForProbe(mode.starts_with("reference"));
     if(dropTrace_)dropSamples_[preset.id].push_back(o->surfaceBody->flightSample());
    }
   }
   if(profile_.contains("cloth_stack")){
    stackChecks_=Json::array();stackLast_=0;pressed_=released_=false;
    int j=0;
    for(const auto& preset:clothPresets){
     auto* o=scene.spawnPrefab(preset.label,{-5.f+.04f*j,.12f+.18f*j,5.f+.035f*j},.87f,true);
     probe::require(o!=nullptr,"Missing stack prefab");
     previewIds_.push_back(o->id());
     probe::require(o->surfaceBody&&o->surfaceBody->cloth(),"Missing stack actor");
     if(profile_.contains("cloth_tuning")){
      const auto& key=profile_.at("cloth_tuning");
      o->surfaceBody->tuneClothForProbe(key=="12x2"?12:key=="6x1"?6:8,key=="12x2"||key=="8x2"?2:1,key=="8x1-native");
     }
     ++j;
    }
   }
   if(profile_.contains("cloth_drag")){
    stackChecks_=Json::array();stackLast_=0;
    pressed_=released_=false;maxTravel_=0;heldSurface_=nullptr;throwSample_=beforeRelease_=afterRelease_=nullptr;
   }
   if(profile_.contains("surface_test")){
    const auto& t=profile_.at("surface_test");
    pressed_=released_=editedSurface_=movedSurface_=false;maxTravel_=heldTravel_=peakPivotError_=0;heldSurface_=nullptr;
    const int count=t.at("count").get<int>();
    previewIds_.reserve(count);
    for(int i=0;i<count;++i){
        const int cols=count>4?4:count;
        auto* instance=scene.spawnPrefab("泡泡",
            {2.8f+1.65f*(float(i%cols)-.5f*(cols-1)),2.4f,-1.75f*(i/cols)},1.f,true);
        probe::require(instance!=nullptr,"Missing surface prefab");
        auto& o=*instance;
        previewIds_.push_back(o.id());
        probe::require(o.surfaceBody!=nullptr,"Missing prefab surface physics");
        auto& config=o.specialData.at("surfaceBody");
        for(auto key:{"pressure","volume"})config[key]=t.at(key);
        for(auto key:{"tension","gasDensity","linearDamping","collisionLoss","filmStiffness","damping"})
            if(t.contains(key))config[key]=t.at(key);
        if(t.contains("launch"))o.surfaceBody->launchForProbe(t.at("launch").get<float>());
        if(t.at("squeeze").get<bool>())o.surfaceBody->squeeze();
    }
   }
   if(profile_.contains("temporary_generator")){
    // Only opt-in, append-only scene generators. Never edit the saved generator.
    const auto& g=profile_.at("temporary_generator");
    const auto* type=scene.specialObjectType(g.at("type").get<std::string>());
    probe::require(type&&type->actions.contains("preview_generate"),"Generator preview not supported");
    auto vec=[](const Json& a){return glm::vec3(a[0].get<float>(),a[1].get<float>(),a[2].get<float>());};
    auto source=type->create(scene,vec(g.at("position")));
    source->specialType=type->id;source->specialData=g.at("options");source->specialData["count"]=g.at("count");
    auto pose=source->transform();pose.scale=vec(g.at("size"));source->setTransform(pose);
    const auto first=scene.objectCount(),count=g.at("count").get<std::size_t>();
    previewIds_.reserve(count);
    try{
     scene.specialObjectAction(*source,"preview_generate",g);
     probe::require(scene.objectCount()==first+count,"Generator capacity below requested count");
    }catch(...){while(scene.objectCount()>first)scene.destroyObject(scene.objectAt(scene.objectCount()-1)->id());throw;}
    for(auto i=first;i<scene.objectCount();++i)previewIds_.push_back(scene.objectAt(i)->id());
   }
   if(profile_.contains("blast_test")){
    const auto& t=profile_.at("blast_test");
    auto vec=[](const Json& v){return glm::vec3(v[0].get<float>(),v[1].get<float>(),v[2].get<float>());};
    auto pos=vec(t.at("position")),velocity=vec(t.at("velocity"));
    auto previous=scene.selectionItems();
    auto surface=t.value("surface",std::string{});
    Object* target=nullptr;
    if(t.contains("launch_model")){
        // Exercise the real launch path without recording a user creation command.
        PhysicsSettings s;
        s.middleLaunch=true;s.projectileType=2;s.projectile=t.at("launch_model").get<int>();
        s.launchSpeed=glm::length(velocity);s.launchMass=t.value("mass",10.f);
        probe::require(scene.camera()&&s.launchSpeed>0,"Invalid launcher camera or velocity");
        scene.camera()->position=pos;scene.camera()->lookAt(pos+velocity);
        PhysicsLauncher launcher;
        probe::require(launcher.fireObject(scene,s),"Projectile launch failed");
        target=scene.objects().back().get();previewIds_.push_back(target->id());
        probe::require(target->body&&scene.physicalType(*target)==2,"Projectile is not breakable");
    }else target=scene.spawnPrefab(surface=="diamond"?std::string("大钻石"):t.at("target").get<std::string>(),pos,1.f,true);
    probe::require(target&&target->body,"Missing test target");if(!t.contains("launch_model"))previewIds_.push_back(target->id());
    if(surface=="glass"||surface=="multi"){
        auto& r=*target->meshRenderer;
        if(surface=="glass"){
            auto* glass=MaterialLibrary::find("material.glass.clear");probe::require(glass,"Missing glass material");
            r.material=glass->settings;r.color=glass->color;r.surface=glass->surface;
        }else{
            auto data=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Box));
            auto indices=std::move(data->indices);data->indices.clear();
            for(auto id:{"material.checkerboard","material.marble.grid"}){
                auto* mat=MaterialLibrary::find(id);probe::require(mat,"Missing test texture");
                auto part=std::make_shared<ModelData>();part->vertices=data->vertices;
                for(size_t i=data->parts.size()*6;i<indices.size();i+=12)
                    for(size_t j=i;j<i+6&&j<indices.size();++j)part->indices.push_back(indices[j]);
                data->indices.insert(data->indices.end(),part->indices.begin(),part->indices.end());
                auto& draw=data->parts.emplace_back();draw.mesh=part;draw.material=mat->settings;
                r.materialSlots.push_back({mat->settings,data->parts.size()==1?glm::vec3(.2f,.65f,1.f):glm::vec3(1.f,.4f,.12f),mat->surface});
            }
            auto& node=data->nodes.emplace_back();node.name="Two materials";node.mesh=std::make_shared<ModelData>();
            node.mesh->vertices=data->vertices;node.mesh->indices=data->indices;
            r.model=ModelType::Imported;r.importedModel=data;
        }
    }
    if(t.contains("material_id")&&target->meshRenderer)
        target->meshRenderer->material.id=t.at("material_id").get<std::string>();
    if(grabTest())grabSelection_=previous;
    if(!t.contains("launch_model")){
        scene.setPhysicsStatic(*target,!grabTest());
        scene.choosePhysics(*target,t.at("enabled").get<bool>()?2:0,t.value("node",Scene::noNode));
    }
    if(t.value("inspector",false)){
        try{exerciseInspector(scene,target->id());}catch(...){scene.selectHierarchyItems(previous);throw;}
    }
    scene.selectHierarchyItems(previous);
    if(!t.contains("launch_model")&&glm::length(velocity)>0){
        auto* shot=scene.spawnPrefab("Sphere",pos+vec(t.at("offset")),.55f,true);
        probe::require(shot&&shot->body,"Missing impactor");
        previewIds_.push_back(shot->id());
        scene.setPhysicsStatic(*shot,true);
    }
   }
   if(profile_.contains("temporary_prefabs")){
    previewIds_.reserve(profile_.at("temporary_prefabs").size());
    for(const auto& item:profile_.at("temporary_prefabs"))spawn(item);
   }
   resetPhase();
  }
  probe::require(activation_==scenes.activationRevision(),"Scene was reloaded during capture");
  const auto& variant=profile_["variants"][variant_];
  if(appliedVariant_!=variant_){
   if(!terrainReady(profile_.value("objects",Json::array()))||!terrainReady(variant.value("objects",Json::array())))return;
   restoreTerrain(scene);
   // Start a fresh timing window even for material-only comparisons.
   scene.setRayTracingDiagnostics(false);
   rayDiagnostics_=variant.value("settings",Json::object()).value("ray_diagnostics",
       profile_.value("settings",Json::object()).value("ray_diagnostics",false));
   settings_=baseSettings_;if(profile_.at("scene").get<std::string>()!=originalScene_)settings_.terrainPomShadows=scene.terrainPomShadowsDefault();patchSettings(settings_,profile_.value("settings",Json::object()));patchSettings(settings_,variant.value("settings",Json::object()));
   resetStaticPositions(scene);
   for(const auto& saved:materials_)for(const auto& o:scene.objects())if(o->id()==saved.id&&o->meshRenderer){o->meshRenderer->material=saved.material;o->meshRenderer->color=saved.color;o->meshRenderer->materialSlots=saved.slots;}
   patchObjects(scene,profile_.value("objects",Json::array()));patchObjects(scene,variant.value("objects",Json::array()));appliedVariant_=variant_;
  }
  auto* c=scene.camera();probe::require(c!=nullptr,"Scene has no camera");
  Json config=variant.value("camera",profile_.at("camera"));
  if(variant.contains("camera_path")){const double t=ready_?std::min(1.,double(samples_.size())/std::max(1,profile_.at("sample_frames").get<int>()-1)):0.;config=probe::pathCamera(variant.at("camera_path"),t);}
  c->position={config["position"][0].get<float>(),config["position"][1].get<float>(),config["position"][2].get<float>()};c->yaw=config["yaw"].get<float>();c->pitch=config["pitch"].get<float>();c->fieldOfView=config["fov"].get<float>();c->reset();
  if(gasJet_){
   auto s=scene.physicsSettings();
   auto& j=profile_.at("jet");
   s.projectileKind=1;s.middleLaunch=true;s.particleType=j.at("solid").get<bool>()?1:0;
   auto& jet=s.jets[s.particleType];
   jet.particleRadius=j.at("radius").get<float>();jet.speed=20;jet.rate=150;jet.radius=.5f;
   scene.probeParticleButton(s,scene.editorPhysicsWorld()->SimulationRevision()-fillStart_<90);
  }
  if(!fillPoses_.empty()&&scene.editorPhysicsWorld()->SimulationRevision()-fillStart_>=60){
   for(auto& e:fillPoses_)if(auto* o=scene.findObject(e.first);o&&o->particleGenerator=="particles.solid"&&!o->specialRuntime)
    scene.particleGeneratorAction(*o,"generate");
  }
  if(profile_.contains("placement_test")&&previewIds_.empty()){
   const auto& mode=profile_.at("placement_test");
   placementSamples_=Json::array();
   auto* previous=scene.selectedObject();
   try{
    for(const char* name:{mode=="bubble"?"泡泡":mode=="volume"?"橡胶":"皮革","丝绸"}){
     probe::require(scene.previewPrefab(name,720,450,1440,900)&&scene.dropPrefab(name,720,450,1440,900),"Prefab drop failed");
     auto* body=scene.selectedObject();
     probe::require(body!=nullptr,"Dropped object missing");
     previewIds_.push_back(body->id());
     probe::require(body->surfaceBody||body->softBody,"Expected soft placement");
     auto [lo,hi]=body->surfaceBody?body->surfaceBody->placementBounds():body->softBody->GetBounds();
     placementSamples_.push_back({{"name",name},{"low",lo.y},{"high",hi.y},{"x",(lo.x+hi.x)*.5f},{"z",(lo.z+hi.z)*.5f}});
    }
   }catch(...){scene.cancelPrefabPreview();scene.selectObject(previous);throw;}
   scene.selectObject(previous);
  }
  if(profile_.contains("cloth_stack")){
   auto* o=scene.findObject(previewIds_.back());
   auto& body=*o->surfaceBody;
   const unsigned tick=body.steps();
   if(tick!=stackLast_&&tick<=450&&tick%5==0&&profile_.at("cloth_stack")=="geometry"){
    stackLast_=tick;
    Json cuts=Json::array(),self=Json::array(),speed=Json::array();
    for(auto id:previewIds_){
     auto& cloth=*scene.findObject(id)->surfaceBody;
     self.push_back(cloth.verifyGeometry(cloth.center()).at("crossings"));
     speed.push_back(cloth.peakSpeedForProbe());
    }
    for(size_t i=0;i<previewIds_.size();++i)for(size_t j=i+1;j<previewIds_.size();++j)
     cuts.push_back(scene.findObject(previewIds_[i])->surfaceBody->pairCrossings(*scene.findObject(previewIds_[j])->surfaceBody));
    stackChecks_.push_back({{"tick",tick},{"pairs",cuts},{"self",self},{"peak_speed",speed}});
   }
   if(tick>=150&&!released_){
    const float t=float(tick-150);
    const float a=.085f*t;
    const glm::vec3 offset=t<120?glm::vec3(.75f*std::sin(a),.36f-.42f*std::cos(a),.38f*std::sin(2*a)):
       glm::mix(glm::vec3(.75f*std::sin(10.2f),.36f-.42f*std::cos(10.2f),.38f*std::sin(20.4f)),
                glm::vec3(0,-.14f,0),std::min(1.f,(t-120.f)/35.f));
    const auto origin=glm::vec3(-4.88f,3.f,5.105f)+offset;
    scene.surfacePointer(o->id(),origin,{0,-1,0},!pressed_,tick<330);
    pressed_=true;released_=tick>=330;
    probe::require(released_||body.dragging(),"Stack pick failed");
   }
  }
  if(profile_.contains("cloth_drag")&&(!released_||(profile_.value("cloth_throw",false)&&throwSample_.is_null()))){
   for(const auto& o:scene.objects()){
    if(!o->surfaceBody||!o->surfaceBody->cloth()||profile_.at("cloth_drag")!=o->surfaceBody->cloth()->id)continue;
    auto& body=*o->surfaceBody;
    const bool throwing=profile_.value("cloth_throw",false);
    if(released_){
     if(body.steps()>releaseTick_&&afterRelease_.is_null())afterRelease_=body.verifyGeometry(body.center());
     if(body.steps()-releaseTick_>=30)throwSample_=body.verifyGeometry(body.center());
     break;
    }
    if(body.steps()<(throwing?210u:120u))break;
    if(!pressed_){clothStart_=body.steps();probeAim_=body.center();probeOrigin_={probeAim_.x,3.f,probeAim_.z};}
    const auto elapsed=body.steps()-clothStart_;
    const float a=(profile_.value("cloth_fold",false)?.19f:.045f)*elapsed;
    auto origin=probeOrigin_+glm::vec3(.85f*std::sin(a),.55f-.65f*std::cos(a),.42f*std::sin(2*a));
    if(throwing){
     // Lift, hold, then flick away from the other supports over nine 60 Hz steps.
     const float f=std::clamp((float(elapsed)-89.f)/9.f,0.f,1.f);
     origin=probeOrigin_+glm::vec3((probeAim_.x<0?-1.35f:1.35f)*f,1.2f*std::min(1.f,elapsed/70.f)+.36f*f,0);
    }
    maxTravel_=std::max(maxTravel_,glm::distance(body.center(),probeAim_));
    if(throwing&&elapsed==98&&beforeRelease_.is_null())beforeRelease_=body.verifyGeometry(body.center());
    if(profile_.value("cloth_fold",false)&&elapsed%5==0&&stackLast_!=body.steps()){
     stackLast_=body.steps();
     stackChecks_.push_back(body.verifyGeometry(body.center()).at("crossings"));
    }
    if(elapsed>=(throwing?99u:120u)){
     releaseTick_=body.steps();
     heldSurface_=body.verifyGeometry(body.center());
     scene.surfacePointer(o->id(),origin,{0,-1,0},false,false);released_=true;
    }else{
     scene.surfacePointer(o->id(),origin,{0,-1,0},!pressed_,true);
     pressed_=true;
     probe::require(body.dragging(),"Cloth pick or drag failed");
    }
    break;
   }
  }
  if(profile_.contains("surface_test")&&profile_.at("surface_test").contains("interaction")&&!previewIds_.empty()){
   auto* o=scene.findObject(previewIds_.front());
   probe::require(o&&o->surfaceBody,"Missing probe surface");
   const auto& mode=profile_.at("surface_test").at("interaction");
   auto& body=*o->surfaceBody;
   const auto tick=body.steps();
   auto pose=o->transform();
   const float travel=glm::length(pose.position-glm::vec3(2.8f,2.4f,0));
   maxTravel_=std::max(maxTravel_,travel);
   peakPivotError_=std::max(peakPivotError_,glm::length(pose.position-body.center()));
   if((mode=="freeze"||mode=="release")&&!editedSurface_&&tick>=3){
    pose.scale={1.1f,1.3f,1.5f};o->setTransform(pose);
    o->specialData.at("surfaceBody")["static"]=true;
    o->setMultiSelectionDisabled(true);editedSurface_=true;
   }
   if(mode=="release"&&editedSurface_&&!movedSurface_&&tick>=45){
    o->specialData.at("surfaceBody")["static"]=false;movedSurface_=true;
   }
   if(mode=="edit"&&!editedSurface_&&tick>=3){
    pose.scale=glm::vec3(1.1f);
    o->setTransform(pose);editedSurface_=true;
   }
   else if(mode=="edit"&&editedSurface_&&!movedSurface_&&tick>=8){
    pose.position+=glm::vec3(.45f,.25f,0);pose.rotationDegrees.y=30;
    o->setTransform(pose);movedSurface_=true;
   }
   if(mode=="drag"&&tick>=3&&!released_){
    if(!pressed_){probeOrigin_=c->position;probeAim_=pose.position;}
    const float fraction=std::clamp((float(tick)-3)/36.f,0.f,1.f);
    const auto ray=glm::normalize(probeAim_+glm::vec3(.8f*fraction,.18f*fraction,0)-probeOrigin_);
    if(tick>=50){
     heldTravel_=travel;heldSurface_=body.verifyGeometry(pose.position);
     scene.surfacePointer(o->id(),probeOrigin_,ray,false,false);released_=true;
    }else{
     scene.surfacePointer(o->id(),probeOrigin_,ray,!pressed_,true);
     probe::require(body.dragging(),"Surface pick or drag failed");
     pressed_=true;
    }
   }
  }
 }
 void afterScene(SceneManager& scenes,int width,int height){
  width_=width;height_=height;if(!active_||!prepared_||appliedVariant_!=variant_)return;
  probe::require(scenes.current()&&scenes.current()->camera(),"Scene camera disappeared during probe");
  if(!fillPoses_.empty())recordFluid(*scenes.current());
  else if(fluidTrace_.is_array()&&(gasJet_||!particleBackup_.empty())&&profile_.at("scene")=="GasTest"){
   auto& scene=*scenes.current();
   auto tick=scene.editorPhysicsWorld()->SimulationRevision();
   if(tick!=fillLast_&&(tick-fillStart_)%5==0&&tick-fillStart_<=120){
    fillLast_=tick;
    Json row={{"tick",tick-fillStart_}};
    for(auto& o:scene.objects())if(o->particleGenerator=="particles.gas"){
     row["flow"]=scene.particleGeneratorAction(*o,(profile_.at("particle_test")=="gasverify"||(gasJet_&&profile_.at("jet").at("verify").get<bool>()))?"gasParticleVerify":"gasParticleStats");break;
    }
    if(gasJet_)row["jet"]=jetStats(scene);
    for(auto& [id,data]:particleBackup_)if(auto* o=scene.findObject(id))
     row[o->particleGenerator]=scene.particleGeneratorAction(*o,"stats");
    fluidTrace_.push_back(std::move(row));
   }
  }
  if(!runWidth_){runWidth_=width;runHeight_=height;}probe::require(width==runWidth_&&height==runHeight_,"Framebuffer resized during capture");
  probe::require(scenes.current()->scriptError().empty(),"Scene Lua error during capture");
  const auto streaming=scenes.current()->terrainStreamingStatistics();probe::require(streaming.error.empty(),"Terrain streaming failed");if(streaming.pending){stableFrames_=0;return;}
  if(profile_.contains("preview_prefab")&&profile_.at("preview_prefab").value("prefetch",false)&&textureReady_==Clock::time_point{})
   panelReady(profile_.at("preview_prefab"));
  if(dropTrace_){
   auto* first=scenes.current()->findObject(previewIds_.front());
   probe::require(first&&first->surfaceBody,"Lost drop cloth");
   const unsigned tick=first->surfaceBody->steps();
   if(tick!=stackLast_&&tick<=300&&tick%2==0){
    stackLast_=tick;
    for(auto id:previewIds_){
     auto* o=scenes.current()->findObject(id);
     probe::require(o&&o->surfaceBody,"Lost drop cloth");
     const auto& cloth=*o->surfaceBody;
     dropSamples_[cloth.cloth()->id].push_back(cloth.flightSample());
    }
   }
  }
  if(!ready_){
   const auto image=pixels(width,height);std::vector<unsigned char> thumb;thumb.reserve(32*24*3);for(int y=0;y<24;++y)for(int x=0;x<32;++x){const auto offset=(std::size_t(y*height/24)*width+x*width/32)*3;thumb.insert(thumb.end(),image.begin()+offset,image.begin()+offset+3);}
   double change=0;if(thumb.size()==thumbnail_.size()){for(std::size_t i=0;i<thumb.size();++i)change+=std::abs(int(thumb[i])-int(thumbnail_[i]));change/=thumb.size();}else change=255;thumbnail_=std::move(thumb);++warmFrames_;stableFrames_=change<=.1?stableFrames_+1:0;
   SoftBody::resetReadbackStats();
   ready_=warmFrames_>=profile_.at("warmup_frames").get<int>()&&(!profile_.value("require_stable_image",true)||stableFrames_>=8)&&std::chrono::duration<double>(Clock::now()-phaseStart_).count()>=profile_.at("warmup_seconds").get<double>();
   if(ready_&&grabTest()){
       impactStart_=impactLast_=scenes.current()->editorPhysicsWorld()->SimulationRevision();
       impactLog_=Json::array();grip_=0;grabHeld_=false;debrisSamples_.clear();
   }
   if(ready_&&profile_.contains("blast_test")&&previewIds_.size()==2){
       auto& scene=*scenes.current();auto* shot=scene.findObject(previewIds_[1]);
       probe::require(shot&&shot->body,"Missing impactor");
       impactStart_=impactLast_=scene.editorPhysicsWorld()->SimulationRevision();
       debrisSamples_.clear();
       impactLog_=Json::array({{{"step",0},{"target",previewIds_.front()},{"pieces",0}}});
       const auto& v=profile_.at("blast_test").at("velocity");
       scene.setPhysicsStatic(*shot,false);
       if(profile_.at("blast_test").contains("mass"))shot->body->SetMass(profile_.at("blast_test").at("mass").get<float>());
       impactLog_.back()["mass"]=shot->body->GetProperties().mass;
       shot->body->SetVelocity({v[0].get<float>(),v[1].get<float>(),v[2].get<float>()});
   }
   return;
  }
  if(grabTest()&&ready_)driveGrab(*scenes.current(),width,height);
  if(profile_.contains("blast_test")&&previewIds_.size()==2){
    auto& scene=*scenes.current();const auto tick=scene.editorPhysicsWorld()->SimulationRevision();
    if(tick!=impactLast_){
        impactLast_=tick;
        const auto& test=profile_.at("blast_test");
        if(test.contains("freeze_step")&&tick-impactStart_>=test.at("freeze_step").get<unsigned>())freezeImpact_=true;
        if(impactLog_.size()<test.value("shots",1u)&&tick-impactStart_>=impactLog_.size()*38){
            // Reuse the same physical projectile. Track the largest remaining body after a split.
            auto* shot=scene.findObject(previewIds_[1]);
            auto* root=scene.findObject(previewIds_[0]);
            auto* aim=root;
#ifdef ENGINE_BLAST
            const bool follow=root&&!impactLog_.empty()&&test.value("branch",false);
            if(follow){
                Object* released=nullptr;
                for(auto& o:scene.objects())if(o->fractureOrigin==previewIds_[0]&&o->body&&!o->assembly&&scene.breakable(*o)){
                    if(!released||o->body->GetProperties().mass>released->body->GetProperties().mass)released=o.get();
                }
                if(released)aim=released;
                else for(auto& o:scene.objects())if(o->fractureOrigin==previewIds_[0]&&o->assembly){aim=o.get();break;}
            }
            if(!root&&test.value("branch",false)){
                for(auto& o:scene.objects())if(o->fractureOrigin==previewIds_[0]&&o->body&&scene.breakable(*o)){
                    if(!aim||o->body->GetProperties().mass<aim->body->GetProperties().mass)aim=o.get();
                }
            }
#endif
            const bool selectedBranch=aim!=nullptr;
            unsigned pieces=0;
            for(auto& o:scene.objects())if(o->fractureOrigin==previewIds_[0]&&o->body){
                ++pieces;
                if(!selectedBranch&&(!aim||o->body->GetProperties().mass>aim->body->GetProperties().mass))aim=o.get();
            }
            if(aim&&shot&&shot->body){
                auto vec=[](const Json& v){return glm::vec3(v[0].get<float>(),v[1].get<float>(),v[2].get<float>());};
                if(impactLog_.size()==1&&!root&&test.value("cycle",false)){
                    auto previous=scene.selectionItems();
                    scene.choosePhysics(*aim,0);
#ifdef ENGINE_BLAST
                    // Simulate loss of the transient scene entry, as after an editor restore.
                    scene.fractureStates.erase(aim->id());
#endif
                    scene.choosePhysics(*aim,2);
                    scene.selectHierarchyItems(previous);
                }
                auto pos=aim->transform().position;
                auto offset=vec(test.at("offset")),v=vec(test.at("velocity"));
                if(root&&aim!=root){
                    auto box=aim->body->GetActor()->getWorldBounds(1.f);
                    if(aim->assembly)for(auto& part:aim->assembly->parts()){
                        auto bounds=part.body->GetActor()->getWorldBounds(1.f);
                        if(box.isEmpty()||bounds.getExtents().magnitude()>box.getExtents().magnitude())box=bounds;
                    }
                    auto c=box.getCenter();pos={c.x,c.y,c.z};
                    offset=-glm::normalize(v)*(.75f+box.getExtents().magnitude());
                    v+=aim->body->GetProperties().velocity;
                }else if(test.at("target")=="CarConcept"){
                    pos=vec(test.at("position"));
                    offset.z+=impactLog_.size()%2?1.15f:-.75f;
                }else if(!root){
                    auto box=aim->body->GetActor()->getWorldBounds(1.f);
                    auto c=box.getCenter();pos={c.x,box.maximum.y-.5f,c.z};
                    offset.x=0;offset.z=0;
                    v+=aim->body->GetProperties().velocity;
                }
                shot->body->SetPose(pos+offset,glm::vec3(0));
                shot->body->SetAngularVelocity(glm::vec3(0));
                shot->body->SetVelocity(v);
                impactLog_.push_back({{"step",tick-impactStart_},{"target",aim->id()},{"pieces",pieces}});
#ifdef ENGINE_BLAST
                auto entry=scene.fractureStates.find(aim->id());
                if(entry!=scene.fractureStates.end()&&entry->second.actor){
                    auto& s=entry->second;
                    impactLog_.back()["generation"]=s.generation;
                    impactLog_.back()["chunks"]=NvBlastActorGetGraphNodeCount(s.actor,nullptr);
                    if(s.asset){
                        auto* health=NvBlastActorGetBondHealths(s.actor,nullptr);
                        if(health&&!s.generation&&!s.asset->edges.empty())
                            impactLog_.back()["min_health"]=*std::min_element(health,health+s.asset->edges.size());
                    }
                }
#endif
            }
        }
        for(const auto& o:scene.objects())if(o->fractureOrigin==previewIds_.front()&&o->body){
            auto* actor=o->body->GetActor()->is<physx::PxRigidDynamic>();
            if(!actor||!actor->getScene())continue;
            const auto p=actor->getGlobalPose().p,v=actor->getLinearVelocity();
            auto bounds=actor->getWorldBounds(1.f);
            if(o->assembly)for(auto& part:o->assembly->parts())
                bounds.include(part.body->GetActor()->getWorldBounds(1.f));
            debrisSamples_.push_back({o->id(),tick-impactStart_,p.x,p.y,p.z,bounds.minimum.y,bounds.maximum.y,v.x,v.y,v.z,actor->isSleeping()});
        }
    }
  }
  // Opt-in diagnostic only: synchronous readback invalidates throughput timings.
  if(!skipSample_&&!captured_&&profile_.value("sample_luma",false)&&samples_.size()<profile_.at("sample_frames").get<std::size_t>()){
   const auto rgb=pixels(width,height);
   std::array<double,12> sums{};
   std::array<unsigned,12> counts{};
   for(int y=0;y<height;y+=3)for(int x=0;x<width;x+=3){
    const auto i=(std::size_t(y)*width+x)*3;
    const int tile=4*(y*3/height)+x*4/width;
    sums[tile]+=.2126*rgb[i]+.7152*rgb[i+1]+.0722*rgb[i+2];
    ++counts[tile];
   }
   for(int i=0;i<12;++i)if(counts[i])sums[i]=std::round(100*sums[i]/counts[i])*.01;
   lumaTrace_.push_back(sums);
  }
  if(!captured_&&samples_.size()>=profile_.at("sample_frames").get<std::size_t>()){
   saveImage(run_/(std::to_string(variant_)+".ppm"),width,height);captured_=true;
  }
 }
 void afterFrame(SceneManager& scenes,const DrawCalls& calls,double frame,double cpu,double update,double draw,double present,double gpu){
  if(!active_||!prepared_||appliedVariant_!=variant_)return;
  probe::require(scenes.current()&&scenes.current()->camera(),"Scene camera disappeared during probe");
  std::set<std::string> passes;for(const auto& event:calls.frame().events)passes.insert(event.pass);
  const auto expected=profile_["variants"][variant_].value("expected_passes",Json::object());
  for(auto it=expected.begin();it!=expected.end();++it)if(passes.contains(it.key())!=it.value().get<bool>()){
   if(!samples_.empty())throw std::runtime_error("Render pass assertion changed during measurement: "+it.key());ready_=false;stableFrames_=0;return;
  }
  if(textureFrames_&&textureReady_==Clock::time_point{})waitFramePeak_=std::max(waitFramePeak_,frame);
  if(!ready_)return;if(skipSample_){skipSample_=false;return;}
  if(captured_&&profile_.contains("preview_prefab")&&profile_.at("preview_prefab").value("panel",false)&&!panelReady(profile_.at("preview_prefab")))return;
  if(physicsConfigured_&&!captured_){
    const auto t=PhysicsWorld::CurrentFrameTiming();
    physicsSteps_+=t.steps;physicsMs_+=t.milliseconds;physicsWall_+=frame;
  }
  if(!captured_){const auto* c=scenes.current()->camera();samples_.push_back({frame,cpu,update,draw,present,gpu,c->position,c->yaw,c->pitch,scenes.current()->rasterDebugFrame()});return;}
  Json timing;const char* names[]={"frame","cpu_before_present","scene_update","render_submit","present","scene_gpu"};for(int column=0;column<6;++column){std::vector<double> values;for(const auto& s:samples_){const double v=column==0?s.frame:column==1?s.cpu:column==2?s.update:column==3?s.draw:column==4?s.present:s.gpu;if(v>=0&&std::isfinite(v))values.push_back(v);}timing[names[column]]=stats(values);}
  Json rasterTiming=Json::object(),rasterCounters=Json::object();
  for(int phase=0;phase<RasterDiagnostics::Count;++phase){std::vector<double> values;for(const auto& s:samples_)if(s.raster.valid)values.push_back(s.raster.ms[phase]);rasterTiming[RasterDiagnostics::names[phase]]=stats(values);}
  for(int counter=0;counter<RasterDiagnostics::CounterCount;++counter){std::vector<double> values;for(const auto& s:samples_)if(s.raster.valid)values.push_back(double(s.raster.counters[counter]));rasterCounters[RasterDiagnostics::counterNames[counter]]=stats(values);}
  std::ofstream csv(run_/(std::to_string(variant_)+".csv"));csv<<"frame_ms,cpu_before_present_ms,scene_update_ms,render_submit_ms,present_ms,scene_gpu_ms,x,y,z,yaw,pitch\n";for(const auto& s:samples_)csv<<s.frame<<','<<s.cpu<<','<<s.update<<','<<s.draw<<','<<s.present<<','<<s.gpu<<','<<s.position.x<<','<<s.position.y<<','<<s.position.z<<','<<s.yaw<<','<<s.pitch<<'\n';
  csv.flush();if(!csv)throw std::runtime_error("Cannot save probe frame times");csv.close();
  Json passStats=Json::object();
  for(const auto& event:calls.frame().events){
    auto& row=passStats[event.pass.empty()?"unlabeled":event.pass];
    if(row.is_null())row={{"draws",0},{"batches",0},{"instances",0}};
    row["draws"]=row.at("draws").get<int>()+1;
    if(event.instances>1){
        row["batches"]=row.at("batches").get<int>()+1;
        row["instances"]=row.at("instances").get<std::uint64_t>()+event.instances;
    }
  }
  std::uint64_t decalDraws=0,decalInstances=0,batches=0,batchedInstances=0;
  for(const auto& event:calls.frame().events)if(event.mesh=="TransparentBatch"){++batches;batchedInstances+=event.instances;}
  for(const auto& event:calls.frame().events)if(event.mesh=="CausticDecals"){++decalDraws;decalInstances+=event.instances;}
  std::uint64_t terrainDraws=0,terrainInstances=0;for(const auto& event:calls.frame().events)if(event.mesh=="TerrainBatch"){++terrainDraws;terrainInstances+=event.instances;}
  Json surfaces=Json::array();
  if(profile_.contains("surface_test"))for(auto id:previewIds_){
    auto* o=scenes.current()->findObject(id);
    probe::require(o&&o->surfaceBody,"Missing deformable surface");
    surfaces.push_back(o->surfaceBody->stats());
    if(profile_.at("surface_test").contains("interaction")){
        auto pose=o->transform();
        surfaces.back()["interaction"]={{"pressed",pressed_},{"released",released_},{"edited",editedSurface_},
          {"max_travel",maxTravel_},{"held_travel",heldTravel_},{"held",heldSurface_},{"pivot_sync_error",peakPivotError_},
          {"fixed",o->surfaceBody->fixed()},{"single",o->multiSelectionDisabled()},{"scale",pose.scale.x},{"yaw",pose.rotationDegrees.y},{"geometry",o->surfaceBody->verifyGeometry(pose.position)}};
    }
  }
  results_.push_back({{"surfaces",surfaces},{"raster_cpu",rasterTiming},{"raster_counters",rasterCounters},{"draw_calls",calls.frame().events.size()},{"pass_draws",passStats},{"transparent_batch",{{"batches",batches},{"instances",batchedInstances}}},{"decals",{{"draws",decalDraws},{"instances",decalInstances}}},{"terrain_batch_draws",terrainDraws},{"terrain_patch_instances",terrainInstances},{"scene_triangles",scenes.current()->triangleCount()},{"shadow_triangles",scenes.current()->shadowTriangleCount()},{"name",profile_["variants"][variant_]["name"]},{"settings",profile_["variants"][variant_].value("settings",Json::object())},{"observed_passes",passes},{"ray_status",scenes.current()->rayTracingDebugText()},{"hardware_ray_tracing",scenes.current()->rayTracingHardwareActive()},{"width",width_},{"height",height_},{"warmup_frames",warmFrames_},{"stable_frames",stableFrames_},{"samples",samples_.size()},{"camera_end",camera(*scenes.current()->camera())},{"timings",timing},{"anisotropic_filtering",{{"requested",TextureFiltering::requested()},{"effective",TextureFiltering::effective()},{"terrain_actual",TerrainSurfaceGpu::acquire()->appliedFiltering()}}},{"terrain_gpu_uploads",TerrainSurfaceGpu::acquire()->uploads()},{"image",std::to_string(variant_)+".ppm"},{"csv",std::to_string(variant_)+".csv"}});
  if(profile_.contains("cuda_diagnostics")){
   const auto& t=CudaDiagnostics::trace();
   auto& info=results_.back()["cuda"];
   info={{"sync",t.sync},{"skip_pairs",t.skipPairs},{"pairs_skipped",t.skipped},{"maps",t.maps}};
   for(unsigned k=0;k<CudaDiagnostics::Count;++k)
    info["kernels"][CudaDiagnostics::names[k]]={{"submitted",t.launches[k]},{"sync_verified",t.completed[k]}};
  }
  if(profile_.contains("particle_test")){
   auto& scene=*scenes.current();
   if(fluidTrace_.is_array())results_.back()["fluid_trace"]=fluidTrace_;
   if(gasJet_)results_.back()["jet"]=jetStats(scene);
   else probe::require(!particleBackup_.empty(),"No generators in particle test");
   for(auto& [id,data]:particleBackup_)if(auto* o=scene.findObject(id))
    results_.back()["particles"][o->particleGenerator]=scene.particleGeneratorAction(*o,profile_.at("particle_test")=="shot"?"shotStats":"stats");
  }
  const auto readbacks=SoftBody::readbackStats();
  if(profile_.contains("placement_test")){
   results_.back()["placement"]=placementSamples_;
   auto* a=scenes.current()->findObject(previewIds_.front());
   auto* b=scenes.current()->findObject(previewIds_.back());
   if(a&&b&&a->surfaceBody&&a->surfaceBody->cloth()&&b->surfaceBody)
    results_.back()["placement_crossings"]=a->surfaceBody->pairCrossings(*b->surfaceBody);
  }
  if(dropTrace_)results_.back()["cloth_drop"]=dropSamples_;
  if(profile_.contains("blast_test")&&!previewIds_.empty()){
   auto& scene=*scenes.current();auto target=previewIds_.front();auto& report=results_.back()["blast"];
   report["editing"]=scene.editing();report["pieces"]=Json::array();
   if(profile_.at("blast_test").value("inspector",false))report["inspector"]=inspectorLog_;
   if(grabTest()){
       report["grabs"]=impactLog_;
       report["steps"]=impactLast_-impactStart_;
   }
   if(previewIds_.size()==2){
     report["shots"]=impactLog_;
     report["steps"]=impactLast_-impactStart_;
     std::ofstream stream(run_/"debris.csv");
     stream.precision(9);
     stream<<"id,step,x,y,z,min_y,max_y,vx,vy,vz,sleeping\n";
     for(auto& s:debrisSamples_)stream<<s.id<<','<<s.step<<','<<s.x<<','<<s.y<<','<<s.z<<','<<s.low<<','<<s.high<<','<<s.vx<<','<<s.vy<<','<<s.vz<<','<<s.asleep<<'\n';
   }
#ifdef ENGINE_BLAST
   report["error"]=scene.fractureError;
   if(auto i=scene.fractureStates.find(target);i!=scene.fractureStates.end()&&i->second.asset)report["ready"]=i->second.asset->ready;
#endif
   for(auto& o:scene.objects())if(o->id()==target||o->fractureOrigin==target||(previewIds_.size()>1&&o->id()==previewIds_[1])){
     auto p=o->transform().position;
     Json item={{"name",o->name},{"position",{p.x,p.y,p.z}},{"type",scene.physicalType(*o)},{"nodes",o->assembly?o->assembly->parts().size():0}};
     if(o->body&&!o->assembly){
        item["id"]=o->id();
        auto props=o->body->GetProperties();
        item["friction"]={props.staticFriction,props.dynamicFriction};
        item["sleeping"]=props.sleeping;
        auto bounds=o->body->GetActor()->getWorldBounds(1.f);
        item["min_y"]=bounds.minimum.y;item["max_y"]=bounds.maximum.y;
     }
     if(o->assembly&&profile_.at("blast_test").value("branch",false)){
         item["id"]=o->id();
         for(size_t i=0;i<o->assembly->parts().size();++i)
             item["member_types"][o->assembly->parts()[i].name]=scene.physicalType(*o,i);
     }
     if(o->id()==target&&o->assembly){
         for(auto& part:o->assembly->parts())item["parts"].push_back(part.name);
     }
     if(profile_.at("blast_test").contains("surface")||profile_.at("blast_test").value("branch",false))item["surface"]=fractureSurface(*o);
     if(o->id()==target)report["target"]=item;
     else if(o->fractureOrigin==target)report["pieces"].push_back(item);
     else report["shot"]=item;
   }
#ifdef ENGINE_BLAST
   if(profile_.at("blast_test").value("history",false)){
       EditorHistory timeline;
       timeline.collectProbe(scene,target,true);
       auto snapshot=[&](){
           Json items=Json::object();
           for(auto& obj:scene.objects())if(obj->id()==target||obj->fractureOrigin==target){
               auto it=scene.fractureStates.find(obj->id());
               auto* actor=it==scene.fractureStates.end()?nullptr:it->second.actor;
               auto& entry=items[std::to_string(obj->id())];
               entry={scene.physicalType(*obj),
                   obj->assembly?obj->assembly->parts().size():0,actor?NvBlastActorGetGraphNodeCount(actor,nullptr):0};
               if(profile_.at("blast_test").contains("surface")||profile_.at("blast_test").value("branch",false))entry.push_back(fractureSurface(*obj));
               if(obj->assembly&&profile_.at("blast_test").value("branch",false)){
                   Json parts=Json::object();
                   for(size_t i=0;i<obj->assembly->parts().size();++i){
                       auto& part=obj->assembly->parts()[i];
                       size_t remaining=0;
                       if(it!=scene.fractureStates.end()){
                           auto m=it->second.members.find(part.node);
                           if(m!=it->second.members.end()&&m->second.fragment)remaining=m->second.fragment->nodes.size();
                       }
                       parts[part.name]={scene.physicalType(*obj,i),remaining};
                   }
                   entry.push_back(std::move(parts));
               }
           }
           return items;
       };
       auto& log=report["history"];log["initial"]=snapshot();
       for(int i=0;i<2;i++){
           while(timeline.canUndo()){
               if(!timeline.undo())throw std::runtime_error(timeline.error());
               log["undo"].push_back(snapshot());
           }
           while(timeline.canRedo()){
               if(!timeline.redo())throw std::runtime_error(timeline.error());
               log["redo"].push_back(snapshot());
           }
       }
   }
#endif
  }
  if(physicsConfigured_)results_.back()["physics"]=physicsResult(*scenes.current());
  results_.back()["fog_status"]=scenes.current()->volumetricFogStatus();
  if(profile_.contains("cloth_stack")){
   auto& check=results_.back()["cloth_stack"];
   check={{"samples",stackChecks_},{"released",released_}};
   for(auto id:previewIds_){
    auto& cloth=*scenes.current()->findObject(id)->surfaceBody;
    check["bodies"].push_back({{"preset",cloth.cloth()->id},{"stats",cloth.clothDiagnostics()},{"geometry",cloth.verifyGeometry(cloth.center())}});
   }
  }
  for(const auto& o:scenes.current()->objects())if(o->surfaceBody&&o->surfaceBody->cloth()&&o->meshRenderer){
   auto& body=*o->surfaceBody;
   results_.back()["cloth_bodies"].push_back({{"name",o->name},{"preset",body.cloth()->id},
      {"material",o->meshRenderer->material.id},{"geometry",body.verifyGeometry(body.center())}});
   auto& test=results_.back()["cloth_bodies"].back()["test"];
   test=body.clothDiagnostics();
   if(profile_.contains("cloth_drag")&&profile_.at("cloth_drag")==body.cloth()->id){
    if(profile_.value("cloth_fold",false))test["fold_crossings"]=stackChecks_;
    test["released"]=released_;test["max_travel"]=maxTravel_;test["held"]=heldSurface_;
    if(profile_.value("cloth_throw",false)&&released_){
     test["before_release"]=beforeRelease_;
     test["after_release"]=afterRelease_;
     test["after_throw"]=throwSample_;
     const float x=heldSurface_.at("mean_x").get<float>();
     if(!throwSample_.is_null())test["distance_30"]=std::abs(throwSample_.at("mean_x").get<float>()-x);
     test["distance_end"]=std::abs(results_.back()["cloth_bodies"].back()["geometry"]["mean_x"].get<float>()-x);
    }
   }
  }
  if(!lumaTrace_.empty())results_.back()["luma_tiles_4x3"]=std::move(lumaTrace_);
  if(!collisionChecks_.empty())results_.back()["collision_roundtrip"]=collisionChecks_;
  results_.back()["volume_readbacks"]={{"calls",readbacks.calls},{"bytes",readbacks.bytes}};
  if(scenes.current())for(const auto& o:scenes.current()->objects())if(o->softBody&&o->meshRenderer){
   const auto& b=*o->softBody;const auto& m=b.GetPhysicalMaterial();const auto [lo,hi]=b.GetBounds();
   results_.back()["soft_bodies"].push_back({{"name",o->name},{"material",o->meshRenderer->material.id},
     {"mesh",o->meshRenderer->modelLabel},{"imported",b.IsImported()},
     {"slot",o->meshRenderer->materialSlots.empty()?std::string{}:o->meshRenderer->materialSlots.front().material.id},
     {"stiffness",b.GetBaseStiffness()},{"poisson",m.getPoissons()},{"damping",m.getElasticityDamping()},
     {"low",{lo.x,lo.y,lo.z}},{"high",{hi.x,hi.y,hi.z}}});
  }
  if(profile_.contains("preview_prefab")&&profile_.at("preview_prefab").value("panel",false))
      capturePanel(scenes,profile_.at("preview_prefab"));
  if(++variant_>=profile_["variants"].size())finish(scenes);else resetPhase();
 }
 void fail(SceneManager& scenes,const std::string& message)noexcept{try{finish(scenes,message);}catch(...){CudaDiagnostics::reset();active_=false;}}
};
}
