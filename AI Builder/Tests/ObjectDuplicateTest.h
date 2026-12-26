#include "Core/Window.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/SceneArchive.h"
#include "Editor/SceneObjectGizmos.h"
#include "Imgui/PrefabPanel.h"
#include "Imgui/ObjectPanels.h"
#include "Physics/Particle/ParticleGenerators.h"
#include "Physics/Flow/GasGenerator.h"
#include "Editor/EditorHistory.h"
#include <iostream>
using namespace engine;
static void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
class DuplicateScene final:public Scene{
public:
 explicit DuplicateScene(bool gpu=false):physics(gpu){}
 PhysicsWorld physics;
 Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool collision)override{
    if(name!="Ground"||!collision)return nullptr;
    Prefab ground;ground.name="Ground";ground.model=ModelType::Plane;ground.groundSlab=true;ground.isStatic=true;ground.initializeParameters();
    return &addObject(std::make_unique<Object>(ground.instantiate(physics,position,glm::vec3(size))));
 }
 ~DuplicateScene(){objects_.clear();}
 void render(float,int,int)override{}
 PhysicsWorld* editorPhysicsWorld()noexcept override{return &physics;}
 bool duplicateSelection()override{return ObjectDuplicator::duplicateSelected(*this);}
};
struct Ui{
 PrefabPanel panel;EditorHistory history;bool editing=false,focus=false;char text[64]="test";
 Ui(){ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={800,600};io.DeltaTime=1.f/60;io.ConfigInputTrickleEventQueue=false;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);}
 ~Ui(){ImGui::DestroyContext();}
 void frame(DuplicateScene& scene){ImGui::NewFrame();if(editing){ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({200,100});ImGui::Begin("Text input");if(focus){ImGui::SetKeyboardFocusHere();focus=false;}ImGui::InputText("Name",text,sizeof(text));ImGui::End();}history.beginFrame(&scene);panel.drop(&scene);history.endFrame();ImGui::Render();}
 void key(DuplicateScene& scene,ImGuiKey key,bool down){ImGui::GetIO().AddKeyEvent(key,down);frame(scene);}
};
#include "SettingsDefaultsTest.h"
static void rightClickDefaults(){
 using namespace particles;
 DuplicateScene scene;
 Generators generators;generators.install(scene);
 auto& water=scene.createParticleGenerator("particles.fluid",glm::vec3(0));
 const auto id=water.id();
 water.specialData["adhesion"]=.35f;water.specialData["viscosity"]=.23f;
 auto& io=ImGui::GetIO();
 EditorHistory edits;
 const auto click=[&](int row,auto draw,int button=1,float x=40.f){
    ImVec2 origin{};float height=0;
    auto frame=[&]{
        ImGui::NewFrame();edits.beginFrame(&scene);
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({600,570});
        ImGui::Begin("Parameter reset",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
        origin=ImGui::GetCursorScreenPos();height=ImGui::GetFrameHeightWithSpacing();
        draw();
        ImGui::End();edits.endFrame();ImGui::Render();
    };
    frame();io.AddMousePosEvent(origin.x+x,origin.y+(row+.4f)*height);frame();
    io.AddMouseButtonEvent(button,true);frame();io.AddMouseButtonEvent(button,false);frame();
 };
 click(7,[&]{configure(*scene.findObject(id),nullptr,Section::Physics);});
 auto data=[&]()->auto&{return scene.findObject(id)->specialData;};
 require(!data().contains("adhesion")&&data().at("viscosity")==.23f,"Water single-property reset");
 require(edits.undo()&&data().at("adhesion")==.35f,"Water reset undo");
 require(edits.redo()&&!data().contains("adhesion"),"Water reset redo");
 auto draw=[&]{configure(*scene.findObject(id),nullptr,Section::Material);};
 data()["deep"]=.9f;data()["thin"]=.55f;data()["foamLifetime"]=2.f;
 click(4,draw);
 require(data().at("deep")==.001f&&data().at("thin")==0.f,"Depth reset left an invalid interval");
 data()["color"]={1.f,1.f,1.f};click(1,draw);
 require(!data().contains("color")&&data().at("foamLifetime")==2.f,"Water color reset");
 click(16,draw);
 require(!data().contains("foamLifetime"),"Foam lifetime reset");
 auto& sand=scene.createParticleGenerator("particles.solid",glm::vec3(0));
 sand.specialData["roughness"]=.78f;
 click(3,[&]{configure(sand,nullptr,Section::Material);});
 require(!sand.specialData.contains("roughness"),"Sand roughness reset");
 MaterialSettings m;glm::vec3 color(.3f);glm::vec2 surface(.25f,32);
 ImportedPart original;original.material=m;original.material.roughness=.37f;
 m.roughness=.82f;m.metallic=.14f;m.wettability=.12f;
 auto material=[&]{MaterialEditor::draw(m,color,surface,true,&original);};
 click(4,material);
 require(m.roughness==.37f&&m.metallic==.14f,"Imported roughness reset");
 click(5,material);
 require(m.wettability==original.material.wettability,"Wettability reset");
 auto& sun=scene.createObject("Sun");sun.light=std::make_unique<DirectionalLight>();
 const auto sunId=sun.id();sun.light->intensity=19;sun.light->azimuth=120;
 auto light=[&]{auto* o=scene.findObject(sunId);EditorHistory::ObjectEdit scope(o);LightProperties::draw(*o);};
 click(1,light);
 require(sun.light->azimuth==DirectionalLight{}.azimuth&&sun.light->intensity==19,"Directional light defaults");
 require(edits.undo()&&scene.findObject(sunId)->light->azimuth==120,"Light reset undo");
 require(edits.redo()&&scene.findObject(sunId)->light->azimuth==DirectionalLight{}.azimuth,"Light reset redo");
 auto& eye=scene.createObject("Camera");eye.camera=std::make_unique<SceneCamera>();
 eye.camera->position={1,4,8};eye.camera->fieldOfView=74;
 auto camera=[&]{CameraProperties::draw(scene,eye);};
 click(1,camera);
 require(eye.camera->position==SceneCamera{}.position&&eye.camera->fieldOfView==74,"Camera position reset");
 click(6,camera);
 require(eye.camera->fieldOfView==SceneCamera{}.fieldOfView,"Camera lens reset");
 auto& second=scene.createCamera("Other");
 auto inspectSecond=[&]{CameraProperties::draw(scene,second);};
 const float gridX=ImGui::GetFrameHeight()+ImGui::GetStyle().ItemInnerSpacing.x+ImGui::CalcTextSize("设置为场景相机").x+ImGui::GetStyle().ItemSpacing.x+5;
 click(4,inspectSecond,0,gridX);
 require(second.camera->debugGrid&&!eye.camera->debugGrid&&scene.camera()==eye.camera.get(),"Camera grid did not toggle independently");
 require(edits.undo()&&!second.camera->debugGrid&&edits.redo()&&second.camera->debugGrid,"Camera grid history");
 click(4,inspectSecond,1,gridX);require(!second.camera->debugGrid,"Camera grid right-click reset");
 std::cout<<"PASS camera grid same row, independent toggle, history and reset"<<std::endl;
 require(scene.camera()==eye.camera.get(),"New camera stole focus");
 click(4,inspectSecond,0);
 require(scene.camera()==second.camera.get(),"Scene camera checkbox did not switch");
 require(edits.undo()&&scene.camera()==eye.camera.get(),"Camera switch undo");
 require(edits.redo()&&scene.camera()==second.camera.get(),"Camera switch redo");
 click(4,inspectSecond,0);
 require(scene.camera()==second.camera.get(),"Active camera was unchecked");
 click(4,inspectSecond);
 require(scene.camera()==eye.camera.get(),"Right-click restore first camera");
 std::cout<<"PASS scene camera checkbox, exclusive selection, undo, redo and reset"<<std::endl;
 Prefab prefab;prefab.name=prefab.modelName="Cube";prefab.initializeParameters();
 auto& cube=scene.addObject(std::make_unique<Object>(prefab.instantiate(scene.physics,{1,2,3},{2,3,4})));
 const float mass=cube.body->GetProperties().mass;
 cube.body->SetMass(2*mass);std::string error;
 click(4,[&]{EditorHistory::ObjectEdit scope(&cube);RigidBodyProperties::draw(*cube.body,error);});
 require(cube.body->GetProperties().mass==mass,"Reset rigid mass using collision volume");
 glm::vec3 scale(2,3,4);click(0,[&]{ScaleEditor::draw("Scale",scale,true);});
 require(scale==glm::vec3(1),"Linked scale reset");
 scale={7,3,8};click(0,[&]{ScaleEditor::draw("Ground",scale,false,true,nullptr,glm::vec3(20));});
 require(scale==glm::vec3(20,3,20),"Ground dimensions reset");
 CollisionSettings collision;collision.mode=CollisionMode::Decomposition;collision.maxVertices=90;
 bool committed=false;
 click(1,[&]{committed|=CollisionEditor::draw(collision);});
 require(committed&&collision.maxVertices==CollisionSettings{}.maxVertices,"Collision immediate commit");
 click(0,[&]{CollisionEditor::draw(collision);});
 require(collision.mode==CollisionSettings{}.mode,"Collision combo reset");
 PrefabPhysics physics;physics.density=42;
 click(0,[&]{PrefabPhysicsEditor::draw(physics);});
 require(physics.density==PhysicsDefaults::density,"Prefab density reset");
 bool enabled=false;click(0,[&]{EditWidgets::parameter(enabled,true,EditWidgets::Checkbox("Enabled",&enabled));});
 require(enabled,"Boolean reset");
 std::cout<<"PASS component parameters, camera, light history, mass, linked scale, collisions and prefab"<<std::endl;
 std::cout<<"PASS parameter right-click defaults and undo/redo"<<std::endl;
}

static void gasDuplicate(const std::filesystem::path& file){
 for(float x:{-1.3903147f,13.99f,13.f}){
    DuplicateScene scene;
    gas::install(scene);
    std::ifstream input(file);
    SceneArchive::restore(scene,nlohmann::json::parse(input),file.parent_path());
    Prefab p;p.name=p.modelName="Cube";p.initializeParameters();
    const glm::vec3 origin{x,1.034998894f,5.4832587f};
    auto& source=scene.addObject(std::make_unique<Object>(p.instantiate(scene.physics,origin,glm::vec3(2.07f))));
    Ui ui;ui.frame(scene);
    std::vector<Object*> placed{&source};
    for(int i=0;i<(x<0?4:1);++i){
        scene.selectObject(&source);
        const auto before=scene.objectCount();
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,true);ui.key(scene,ImGuiKey_D,true);
        auto* copy=scene.selectedObject();
        require(scene.objectCount()==before+1&&copy&&copy->body,"GasTest Ctrl+D failed");
        const auto pos=copy->body->GetPosition();
        std::cout<<"GasTest Ctrl+D "<<i<<" at "<<pos.x<<","<<pos.y<<","<<pos.z<<std::endl;
        require(glm::length(pos-origin)<2.13f&&std::abs(pos.y-origin.y)<.002f,"Copy left first ring");
        if(!i)require(x<0?pos.x>x+2:pos.x<x-2,"Wrong support or edge placement");
        for(auto* other:placed){
            glm::vec3 c;
            require(!copy->body->PlacementSeparation(*other->body,c),"Copy overlaps another cube");
        }
        placed.push_back(copy);
        ui.key(scene,ImGuiKey_D,false);ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,false);ui.frame(scene);
    }
    auto& world=scene.physics.GetScene();
    for(int i=0;i<180;++i){world.simulate(1.f/60);require(world.fetchResults(true),"PhysX step failed");}
    for(auto* cube:placed){
        auto pos=cube->body->GetPosition();
        require(std::abs(pos.y-origin.y)<.01f&&std::abs(pos.z)<15&&std::abs(pos.x)<15,"Cube fell off GasTest platform");
    }
    std::cout<<"GasTest settled "<<placed.size()<<" cubes after 180 steps"<<std::endl;
 }
}
int main(int argc,char** argv)try{
 if(argc>=2&&std::string_view(argv[1])!="--defaults"){
    const auto file=std::filesystem::path(argv[1]).parent_path().parent_path().parent_path()/"Scripts/Scene/Test/GasTest/data/scene.json";
    gasDuplicate(file);
 }
 // CUDA interop buffers must be released before their owning GL context.
 const bool testSoft=argc>2&&std::string_view(argv[2])=="--gpu-inspector";
 std::unique_ptr<Window> context;
 if(testSoft){WindowConfig config;config.visible=false;context=std::make_unique<Window>(config);}
 DuplicateScene scene;auto camera=std::make_unique<Object>("Camera");camera->camera=std::make_unique<SceneCamera>();camera->camera->position={0,5,10};camera->camera->yaw=-90;camera->camera->pitch=-30;scene.addObject(std::move(camera));
 Prefab p;p.name=p.modelName="Cube";p.isStatic=true;p.physics.isStatic=true;p.initializeParameters();
 auto& source=scene.addObject(std::make_unique<Object>(p.instantiate(scene.physics,{20,2,0},{2,3,4})));source.meshRenderer->color={.2f,.3f,.4f};source.meshRenderer->material.roughness=.87f;auto original=source.transform();original.rotationDegrees={0,27,0};source.setTransform(original);scene.selectObject(&source);
 auto clone=ObjectDuplicator::copy(scene,source);
 require(clone->name==source.name,"Copy changed original name");require(clone->id()!=source.id()&&clone->persistentId!=source.persistentId,"Copy reused object identity");require(clone->body->GetActor()!=source.body->GetActor(),"Copy shared original actor");require(!clone->body->GetActor()->getScene(),"Preview participates in physics");require(clone->transform().scale==source.transform().scale,"Scale not copied");require(clone->meshRenderer->material.roughness==.87f,"Material not copied");
 clone->meshRenderer->color={1,0,0};require(source.meshRenderer->color==glm::vec3(.2f,.3f,.4f),"Instance edits affected source");clone.reset();
 Ui ui;rightClickDefaults();settingsDefaultsTest();if(argc==2&&std::string_view(argv[1])=="--defaults")return 0;ImGui::GetIO().AddMousePosEvent(400,300);ui.frame(scene);
 ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,true);ui.key(scene,ImGuiKey_D,true);
 require(scene.objectCount()==3,"Ctrl+D must create immediately without a click");
 auto* placed=scene.selectedObject();const auto copiedId=placed->id();require(placed->name==source.name,"Ctrl+D added a name suffix");require(placed!=&source&&placed->body->GetActor()->getScene(),"Copy is not enabled/selected");
 require(glm::length(placed->transform().position-original.position)<.00001f,"Static copy must stay exactly at source position");
 require(glm::length(placed->transform().scale-original.scale)<.00001f&&glm::length(placed->transform().rotationDegrees-original.rotationDegrees)<.001f,"Static copy transform changed");
 ui.key(scene,ImGuiKey_D,false);ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,false);ui.frame(scene);
 require(glm::length(source.transform().position-original.position)<.00001f,"Source moved during copy");require(ui.history.undo()&&scene.objectCount()==2&&!scene.findObject(copiedId),"Undo did not remove copy");require(ui.history.redo()&&scene.objectCount()==3&&scene.findObject(copiedId),"Redo did not restore copy");
 scene.selectObject(&source);const auto typingCount=scene.objectCount();ui.editing=ui.focus=true;ui.frame(scene);ui.frame(scene);require(ImGui::GetActiveID()!=0,"Text field did not receive keyboard focus");ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,true);ui.key(scene,ImGuiKey_D,true);require(scene.objectCount()==typingCount,"Text input triggered duplicate");ui.key(scene,ImGuiKey_D,false);ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,false);ui.editing=false;ImGui::ClearActiveID();ui.frame(scene);
 Prefab dynamic;dynamic.name=dynamic.modelName="Dynamic";dynamic.initializeParameters();auto& moving=scene.addObject(std::make_unique<Object>(dynamic.instantiate(scene.physics,{-20,3,0},{2,2,2})));auto before=moving.transform();moving.body->SetVelocity({10,0,0});scene.selectObject(&moving);
 ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,true);ui.key(scene,ImGuiKey_D,true);auto* dynamicCopy=scene.selectedObject();require(dynamicCopy!=&moving&&glm::length(dynamicCopy->transform().position-before.position)>.1f,"Dynamic copy stayed at the overlapping source position");glm::vec3 correction;require(!dynamicCopy->body->PlacementSeparation(*moving.body,correction),"Dynamic copy overlaps source");require(glm::length(moving.transform().position-before.position)<.00001f&&moving.body->GetProperties().velocity==glm::vec3(10,0,0),"Dynamic source was modified to make room");require(dynamicCopy->body->GetProperties().velocity==glm::vec3(0),"New dynamic copy inherited launch velocity");
 const auto dynamicId=dynamicCopy->id();ui.key(scene,ImGuiKey_D,false);ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,false);ui.frame(scene);require(ui.history.undo()&&!scene.findObject(dynamicId),"Dynamic copy undo failed");require(ui.history.redo()&&scene.findObject(dynamicId),"Dynamic copy redo failed");
 // Occupied preferred side: choose another free position, preserving every existing actor.
 RigidBodyDesc obstacle;obstacle.isStatic=true;obstacle.position={before.position.x+2.05f,before.position.y,before.position.z};obstacle.size={2,2,2};auto& blocker=scene.addObject(std::make_unique<Object>(scene.physics,obstacle,ModelType::Box,glm::vec3(1),"Blocker"));const auto blockPosition=blocker.transform().position;
 scene.selectObject(&moving);require(scene.duplicateSelection(),"Crowded dynamic duplication failed");auto* crowded=scene.selectedObject();for(const auto& other:scene.objects())if(other.get()!=crowded&&other->body)require(!crowded->body->PlacementSeparation(*other->body,correction),"Copy overlaps an existing obstacle");require(blocker.transform().position==blockPosition,"Obstacle moved during copy");
 if(argc>=2){Prefab road;road.modelName="Models/SpongeBobRoad/SpongeBobRoad.glb";road.model=ModelType::Imported;road.isStatic=true;road.imported=std::make_shared<ModelData>(GlbImporter::Load(argv[1]));road.initializeParameters();auto& originalRoad=scene.addObject(std::make_unique<Object>(road.instantiate(scene.physics,{30,0,0},{2,1,3})));auto copy=ObjectDuplicator::copy(scene,originalRoad);auto transform=copy->transform();transform.scale={3,1,5};copy->setTransform(transform);require(copy->meshRenderer->roadScale==transform.scale&&originalRoad.meshRenderer->roadScale==glm::vec3(2,1,3),"Road scaling behavior not isolated after duplication");}
 auto& child=scene.createPointLight("ChildLight",{0,1,0});const auto childId=child.id();auto childState=EditorState::object(child,0,false);childState.parentId=source.id();EditorState::restoreObject(scene,childId,childState);
 scene.selectObject(&source);const auto beforeChildren=scene.objectCount();require(scene.duplicateSelection(),"Hierarchy copy did not create immediately");auto* hierarchyCopy=scene.selectedObject();auto children=scene.descendants(hierarchyCopy->id());require(scene.objectCount()==beforeChildren+2&&children.size()==1,"Hierarchy children not copied");require(children[0]->id()!=childId&&children[0]->pointLight.get()!=scene.findObject(childId)->pointLight.get(),"Child identity/light is shared with source");
 // Empty hierarchy parents share group controls with prefab assemblies.
 {
  DuplicateScene groups(testSoft);
  auto& parent=groups.createObject("Group");
  const auto parentId=parent.id();
  for(int i=0;i<6;++i){
   RigidBodyDesc desc;desc.isStatic=true;desc.position={float(i),1,0};
   auto& piece=groups.addObject(std::make_unique<Object>(groups.physics,desc,ModelType::Box,glm::vec3(1),"Piece"));
   auto state=EditorState::object(piece,i+1,false);state.parentId=parentId;
   EditorState::restoreObject(groups,piece.id(),state);
  }
  groups.selectObject(&parent);
  require(parent.groupKind()==Object::GroupKind::Hierarchy&&parent.hasChildren()&&!parent.multiSelectionDisabled(),"Parent selection locked");
  require(!SceneObjectGizmos::hasIcon(parent),"Group presented as an empty object");
  const auto pieces=groups.descendants(parentId);
  require(pieces.size()==6&&SelectionMaterials::targets(groups).empty(),"Single selection must not expand into manual multi-selection");
  auto settings=groups.renderSettings();settings.lightingModel=LightingModel::CookTorranceGGX;groups.setRenderSettings(settings);
  for(auto* piece:pieces){auto& m=piece->meshRenderer->material;m.transmission=1.f;m.thickness=.5f;}
  auto pose=parent.transform();pose.position={3,0,0};
  groups.setEditorTransform(parent,pose);
  require(pieces.front()->transform().position==glm::vec3(3,1,0),"Group did not move actor");
  groups.setPhysicsStatic(parent,false);require(groups.physicsStaticState(parent)==0,"Group dynamic switch failed");
  groups.setPhysicsStatic(parent,true);require(groups.physicsStaticState(parent)==1,"Group static switch failed");
  EditorHistory edits;
  const auto checkPanel=[&](const char* log,std::initializer_list<const char*> required,bool groupFields=true,Object* emitter=nullptr,const char* folded=nullptr){
   std::filesystem::remove(log);
   ImGui::NewFrame();edits.beginFrame(&groups);ImGui::LogToFile(emitter?0:4,log);
   ImGui::SetNextWindowSize({720,1800});ImGui::Begin("Group properties");
   if(emitter){
    ImGui::PushID(std::to_string(emitter->id()).c_str());
    for(auto title:{"生成器参数","物理参数","材质参数"})
     ImGui::GetStateStorage()->SetInt(ImGui::GetID(title),!(folded&&std::string_view(title)==folded));
    ImGui::PopID();
   }
   ObjectPanels::drawProperties(&groups);
   const auto& vertices=ImGui::GetWindowDrawList()->VtxBuffer;
   std::ofstream(std::string(log)+".vertices",std::ios::binary).write(reinterpret_cast<const char*>(vertices.Data),sizeof(ImDrawVert)*vertices.Size);
   ImGui::End();ImGui::LogFinish();edits.endFrame();ImGui::Render();
   std::ifstream input(log);std::string text((std::istreambuf_iterator<char>(input)),{});
   if(groupFields)for(auto label:{"物理类型","静态","禁止多选","位置","缩放"})
    require(text.find(label)!=std::string::npos,label);
   for(auto label:required)require(text.find(label)!=std::string::npos,label);
   return text;
  };
  pieces.front()->meshRenderer->material.roughness=.37f;
  const auto parentPanel=checkPanel("hierarchy-ui.log",{"对象组"});
  for(auto label:{"物理参数","材质参数","静摩擦","Shader","子对象 "})
   require(parentPanel.find(label)==std::string::npos,"Unowned controls exposed on parent");
  pieces.front()->meshRenderer->material.roughness=pieces.back()->meshRenderer->material.roughness;
  checkPanel("shared-parent-ui.log",{"材质参数","材质","Shader","折射率","透射强度","吸收颜色","色散"});
  auto shared=SelectionMaterials::sharedChildren(groups,parent);
  require(shared.size()==6,"Homogeneous child slots missing");
  pieces.front()->meshRenderer->material.id="different";
  require(SelectionMaterials::sharedChildren(groups,parent).empty(),"Different presets merged");
  pieces.front()->meshRenderer->material.id=pieces.back()->meshRenderer->material.id;
  pieces.front()->meshRenderer->color.x=.5f;
  require(SelectionMaterials::sharedChildren(groups,parent).empty(),"Different tints merged");
  pieces.front()->meshRenderer->color=pieces.back()->meshRenderer->color;
  groups.selectObject(pieces.front());
  checkPanel("glass-child-ui.log",{"材质参数","折射率","透射强度","吸收距离","色散"});
  if(argc>=2){
   const auto path=std::filesystem::path(argv[1]).parent_path().parent_path()/"Pineapple_House_20K.glb";
   Prefab house;house.name=house.modelName="Pineapple_House";house.model=ModelType::Imported;house.isStatic=true;
   house.imported=std::make_shared<ModelData>(GlbImporter::Load(path.string()));house.initializeParameters();
   auto& prefab=groups.addObject(std::make_unique<Object>(house.instantiate(groups.physics,{20,0,0},glm::vec3(1))));
   require(prefab.groupKind()==Object::GroupKind::Assembly&&prefab.isGroup()&&prefab.hasChildren()&&!SceneObjectGizmos::hasIcon(prefab),"Prefab group icon or hierarchy mismatch");groups.selectObject(&prefab);
   const auto panel=checkPanel("assembly-ui.log",{"预置件组","模型","整体颜色"});
   require(panel.find("Shader")==std::string::npos&&panel.find("静摩擦")==std::string::npos,"Assembly exposed child parameters");
   const auto savedSlots=prefab.meshRenderer->materialSlots;
   require(savedSlots.size()>1&&SelectionMaterials::sharedChildren(groups,prefab).empty(),"Mixed assembly must stay limited");
   for(auto& slot:prefab.meshRenderer->materialSlots)slot={*shared.front().material,*shared.front().color,*shared.front().surface};
   checkPanel("shared-assembly-ui.log",{"整体颜色","材质参数","Shader","折射率","透射强度","吸收颜色","色散"});
   auto imported=SelectionMaterials::sharedChildren(groups,prefab);
   require(imported.size()==savedSlots.size(),"Not all imported slots resolved");
   SelectionMaterials::editShared(imported,[](MaterialSlot& d){d.material.dispersion=1.3f;});
   for(auto& slot:prefab.meshRenderer->materialSlots)require(slot.material.dispersion==1.3f,"Imported material patch missed slot");
   prefab.meshRenderer->materialSlots=savedSlots;
   groups.selectNode(&prefab,0);
   checkPanel("assembly-part-ui.log",{"所属对象","脱离父对象","材质参数"},false);
   if(testSoft){
    groups.setPhysicsType(prefab,true,0);
    groups.selectNode(&prefab,0);
    checkPanel("soft-part-ui.log",{"所属对象","物理材质","材质参数"},false);
    groups.setPhysicsType(prefab,false,0);
   }
  }
  const auto inspect=[&](Object& item,const char* log){
   groups.selectObject(&item);return checkPanel(log,{"名称","ID"},false);
  };
  inspect(groups.createObject("Empty"),"empty-ui.log");
  inspect(*groups.spawnPrefab("Ground",{0,0,0},20,true),"ground-ui.log");
  auto& actor=groups.addObject(std::make_unique<Object>(dynamic.instantiate(groups.physics,{1,7,0},glm::vec3(1))));
  const auto actorId=actor.id();
  inspect(actor,"dynamic-ui.log");
  if(testSoft){
   require(groups.physics.UsesGpu(),"GPU inspector test requires GPU PhysicsWorld");
   groups.setPhysicsType(actor,true);
   auto* soft=groups.findObject(actorId);
   require(soft&&soft->softBody,"Soft conversion failed");
   groups.selectObject(soft);
   checkPanel("soft-ui.log",{"物理材质","材质参数"},false);
   groups.setPhysicsType(*soft,false);
   require(groups.findObject(actorId)->body!=nullptr,"Rigid conversion failed");
   std::cout<<"PASS GPU volume inspector and rigid roundtrip\n";
  }
  auto& cam=groups.createObject("Camera");cam.camera=std::make_unique<SceneCamera>();inspect(cam,"camera-ui.log");
  auto& sun=groups.createObject("Light");sun.light=std::make_unique<DirectionalLight>();inspect(sun,"sun-ui.log");
  inspect(groups.createPointLight(),"point-ui.log");inspect(groups.createSpotLight(),"spot-ui.log");
  inspect(groups.createPlayer(),"player-ui.log");
  inspect(groups.createBatchGenerator(),"batch-ui.log");
  auto& mesh=groups.createObject("Mesh");mesh.meshRenderer=std::make_unique<MeshRenderer>();inspect(mesh,"mesh-ui.log");
  for(bool sheet:{true,false}){
   auto& surface=groups.createObject(sheet?"Cloth":"Bubble");surface.meshRenderer=std::make_unique<MeshRenderer>();
   surface.specialData["surfaceBody"]={{"sheet",sheet},{"static",false}};
   if(sheet)surface.specialData["surfaceBody"]["cloth"]="Silk";
   inspect(surface,sheet?"cloth-ui.log":"bubble-ui.log");
  }
  particles::Generators emitters;emitters.install(groups);
  for(bool solid:{false,true}){
   auto& emitter=groups.createParticleGenerator(solid?"particles.solid":"particles.fluid",glm::vec3(0));
   groups.selectObject(&emitter);
   require(emitter.specialData.empty(),"Unexpected generator overrides");
   require(particles::radius(emitter)==.045f,"Default particle radius");
   require(emitter.transform().scale==glm::vec3(2,1,2),"Default fill size");
   emitter.specialData["waterRadius"]=.03f;
   require(std::abs(particles::radius(emitter)-(solid?.05f:.03f))<1.e-6f,"Legacy radius");
   emitter.specialData.erase("waterRadius");
   const auto data=emitter.specialData;
   const char* titles[]={"生成器参数","物理参数","材质参数"};
   const char* fields[]={"粒子半径","密度","显示模式"};
   for(int i=-1;i<3;++i){
    auto text=checkPanel(solid?"solid-ui.log":"fluid-ui.log",{"生成尺寸","生成器参数","物理参数","材质参数"},false,&emitter,i<0?nullptr:titles[i]);
    require(text.find(solid?"{ 固体生成器 } 类型":"{ 流体生成器 } 类型")!=std::string::npos,"Particle type label");
    for(int k=0;k<3;++k)require((text.find(fields[k])!=std::string::npos)==(i!=k),fields[k]);
    for(auto removed:{"恢复模拟参数","恢复渲染参数","清空","隐藏线框","粒子显示","连续喷射","沙滩斜坡","可用","填充数量"})
     require(text.find(removed)==std::string::npos,removed);
    require((text.find("生成数量")!=std::string::npos)==(i!=0),"Preview outside generator section");
    if(i!=0)require(text.find("[ 生成 ]")<text.find("生成数量")&&text.find("生成数量")<text.find("粒子半径"),"Generator control order");
    if(i!=0)require(text.find("生成数量 5324\n")!=std::string::npos,"Grid preview mismatch");
    if(i!=2)require(text.find("材质参数")<text.find("显示模式")&&text.find("显示模式")<text.find(solid?"多边形渲染缩放":"深水颜色"),"Particle display mode order");
    require(!emitter.specialRuntime,"Preview allocated a particle runtime");
    require(data==emitter.specialData,"Folding changed generator settings");
   }
  }
  std::cout<<"PASS independent fluid and solid inspector sections\n";
  gas::install(groups);
  auto& gasEmitter=groups.createParticleGenerator(gas::typeId,glm::vec3(0));
  gasEmitter.name="Emitter";
  groups.selectObject(&gasEmitter);
  for(auto preset:{"fire","smoke"}){
   gasEmitter.specialData["preset"]=preset;
   gasEmitter.specialData["voxels"]=true;
   const auto beforeGas=gasEmitter.specialData;
   for(auto folded:{"生成器参数","物理参数","材质参数"}){
    auto text=checkPanel("gas-ui.log",{"生成器参数","物理参数","材质参数"},false,&gasEmitter,folded);
    require(text.find("{ 气体生成器 } 类型")!=std::string::npos,"Gas type label after rename");
    require((text.find("生成器预设")!=std::string::npos)==(std::string_view(folded)!="生成器参数"),"Gas preset section");
    for(auto removed:{"隐藏发射范围","重置模拟","恢复预设"})require(text.find(removed)==std::string::npos,removed);
    const auto speed=text.find("发射速度"),rate=text.find("速度耦合强度");
    if(std::string_view(folded)=="物理参数")require(rate==std::string::npos,"Coupling outside physics section");
    else require(speed<rate&&rate<text.find("材质参数"),"Gas velocity coupling order");
    const auto pos=text.find("显示模式");
    if(std::string_view(folded)=="材质参数")require(pos==std::string::npos,"Gas mode outside material");
    else require(text.find("材质参数")<pos&&pos<text.find("体积细节")&&pos==text.rfind("显示模式"),"Gas display mode order");
    require(beforeGas==gasEmitter.specialData,"Gas panel changed settings");
   }
  }
  std::cout<<"PASS gas display mode in material section\n";
  SpecialObjectType type;type.name="Extension";type.id="test.extension";type.scaleLabel="Custom size";
  type.create=[](Scene&,glm::vec3){return std::make_unique<Object>("Extension");};
  type.drawParameters=[](Scene&,Object&){ImGui::TextUnformatted("Custom parameter");};
  groups.registerSpecialObjectType(std::move(type));
  const auto extension=inspect(groups.createSpecialObject("test.extension"),"extension-ui.log");
  require(extension.find("对象参数")!=std::string::npos&&extension.find("Custom parameter")!=std::string::npos&&extension.find("Custom size")!=std::string::npos,"Extension controls missing");
  groups.selectHierarchyObjects({pieces[0]->id(),pieces[1]->id()});
  checkPanel("multi-ui.log",{"材质参数"},false);
  groups.selectObject(&parent);
  const auto before=*shared.front().material;
  ImGui::NewFrame();edits.beginFrame(&groups);
  SelectionMaterials::editShared(shared,[](MaterialSlot& d){
   d.material.ior=1.72f;d.material.dispersion=2;d.material.id="material.glass.dispersive";
   d.material.tiling={.3f,.4f};d.color={.8f,.9f,1.f};
  });
  edits.endFrame();ImGui::Render();
  const auto verify=[&](bool changed){
   auto* root=groups.findObject(parentId);
   require(root&&!root->meshRenderer,"Parent acquired a synthetic material");
   auto current=SelectionMaterials::sharedChildren(groups,*root);
   require(current.size()==6,"Edit split shared slots");
   for(const auto& t:current){
    if(changed)require(t.material->ior==1.72f&&t.material->dispersion==2&&t.material->tiling.x==.3f&&t.color->x==.8f,"Incomplete group update");
    else require(*t.material==before&&*t.color==glm::vec3(1),"Undo missed a child");
   }
  };
  verify(true);require(edits.undo(),"Group material undo missing");verify(false);
  require(edits.redo(),"Group material redo missing");verify(true);
  auto& branch=groups.createObject("Nested");
  auto reparent=[&](Object& object,Object::Id owner){
   const auto id=object.id();auto data=EditorState::object(object,0,false);data.parentId=owner;
   EditorState::restoreObject(groups,id,data);return groups.findObject(id);
  };
  auto* movingPiece=groups.descendants(parentId).front();
  auto* nested=reparent(branch,parentId);
  auto* leaf=reparent(*movingPiece,nested->id());
  auto* group=groups.findObject(parentId);
  require(SelectionMaterials::sharedChildren(groups,*group).size()==6,"Nested material omitted");
  leaf->meshRenderer->material.roughness=.123f;
  require(SelectionMaterials::sharedChildren(groups,*group).empty(),"Nested mismatch ignored");
  groups.detachObject(*leaf);
  require(SelectionMaterials::sharedChildren(groups,*group).size()==5,"Detached child kept in group");
  std::cout<<"PASS homogeneous and mixed child materials, nested groups, preset, undo/redo\n";
  std::cout<<"PASS hierarchy parent UI, selection, poses, static and material ownership\n";
 }
 // The icon and its hit target must disappear together, including after undo/restore.
 {
  DuplicateScene world;
  auto& eye=world.createObject("Camera");eye.camera=std::make_unique<SceneCamera>();
  eye.camera->position={0,0,10};eye.camera->lookAt({0,0,0});
  auto& root=world.createObject("Root");
  const auto hit=[&]{return SceneObjectGizmos::pick(world,{400,300},{800,600},1);};
  const auto vertices=[&]{
   ImGui::NewFrame();auto* draw=ImGui::GetBackgroundDrawList();const int before=draw->VtxBuffer.Size;
   SceneObjectGizmos::draw(world);const int n=draw->VtxBuffer.Size-before;ImGui::Render();return n;
  };
  const int empty=vertices();
  auto& lens=world.createCamera("Lens");
  require(hit()==&lens&&vertices()>empty,"Camera icon, frustum or nearest picking missing");
  const auto checkCameraLines=[&](bool selected,bool enabled){
   world.selectObject(selected?&lens:nullptr);lens.camera->debugGrid=enabled;
   ImGui::NewFrame();auto* draw=ImGui::GetBackgroundDrawList();const int start=draw->VtxBuffer.Size;
   SceneObjectGizmos::draw(world);
   bool blue=false,yellow=false;
   for(int i=start;i<draw->VtxBuffer.Size;++i){
    const auto color=draw->VtxBuffer[i].col;
    blue|=color==IM_COL32(160,210,250,170);yellow|=color==IM_COL32(255,235,145,220);
   }
   ImGui::Render();
   require(blue!=yellow&&yellow==(selected&&enabled)&&hit()==&lens,"Camera direction cue or full frustum mismatch");
  };
  for(bool selected:{false,true})for(bool enabled:{false,true})checkCameraLines(selected,enabled);
  std::cout<<"PASS camera direction and yellow frustum in all four states"<<std::endl;
  lens.camera->debugGrid=true;world.setShowIcons(false);
  require(!hit()&&vertices()==0,"Camera gizmo visibility toggle failed");
  world.setShowIcons(true);world.destroyObject(lens.id());
  require(!root.isGroup()&&empty>0&&hit()==&root,"Empty icon or picking missing");
  auto& leaf=world.createObject("Leaf");leaf.meshRenderer=std::make_unique<MeshRenderer>();
  const auto leafId=leaf.id();auto state=EditorState::object(leaf,2,false);state.parentId=root.id();
  EditorState::restoreObject(world,leafId,state);
  require(root.isGroup()&&world.selectionRoot(world.findObject(leafId))==&root,"Group selection mismatch");
  require(vertices()==0&&hit()==nullptr,"Invisible group icon still drawn or picked");
  world.detachObject(*world.findObject(leafId));
  require(!root.hasChildren()&&vertices()==empty&&hit()==&root,"Detach left stale group");
  EditorState::restoreObject(world,leafId,state);
  require(root.isGroup()&&world.destroyObject(leafId)&&!root.isGroup()&&hit()==&root,"Delete left stale group");
  auto& generator=world.createBatchGenerator("Generator",{1,0,0});
  require(SceneObjectGizmos::hasIcon(generator)&&SceneObjectGizmos::hasIcon(eye),"Component icons suppressed");
  std::cout<<"PASS group and empty object icon drawing, picking, detach, restore and delete\n";
 }
 // Flat OBJ imports use the same base material as primitive meshes when edited together.
 if(argc>=2){DuplicateScene materials;const auto path=std::filesystem::path(argv[1]).parent_path().parent_path()/"Suzanne.obj";auto model=std::make_shared<ModelData>(ModelImporter::LoadObj(path));require(!model->vertices.empty()&&model->parts.empty(),"Suzanne fixture is not a flat OBJ mesh");
 auto& monkey=materials.createObject("Suzanne");monkey.meshRenderer=std::make_unique<MeshRenderer>();monkey.meshRenderer->importedModel=model;monkey.meshRenderer->model=ModelType::Imported;monkey.meshRenderer->modelLabel="Models/Suzanne.obj";
 auto& cube=materials.createObject("Cube");cube.meshRenderer=std::make_unique<MeshRenderer>();auto& torus=materials.createObject("Torus");torus.meshRenderer=std::make_unique<MeshRenderer>();torus.meshRenderer->model=ModelType::Torus;const std::vector<Object::Id> ids={cube.id(),torus.id(),monkey.id()};materials.selectHierarchyObjects(ids);
 cube.meshRenderer->material.metallic=.2f;torus.meshRenderer->material.metallic=.7f;monkey.meshRenderer->material.metallic=.4f;cube.meshRenderer->material.normalTexture="cube-normal.png";monkey.meshRenderer->color={.3f,.5f,.8f};
 const auto targets=SelectionMaterials::targets(materials);require(targets.size()==3,"Adding Suzanne hid batch material controls");const auto& active=targets.back();const MaterialSlot before{*active.material,*active.color,*active.surface};auto after=before;after.material.roughness=.73f;EditorHistory edits;ImGui::NewFrame();edits.beginFrame(&materials);SelectionMaterials::apply(targets,before,after);edits.endFrame();ImGui::Render();
 for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness==.73f,"Batch roughness did not apply to every selected mesh");require(cube.meshRenderer->material.metallic==.2f&&torus.meshRenderer->material.metallic==.7f&&monkey.meshRenderer->material.metallic==.4f&&cube.meshRenderer->material.normalTexture=="cube-normal.png"&&monkey.meshRenderer->color==glm::vec3(.3f,.5f,.8f),"Batch roughness overwrote unrelated material data");require(edits.undo(),"Cannot undo mixed OBJ/primitive material edit");for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness!=.73f,"Undo missed a selected mesh material");require(edits.redo(),"Cannot redo mixed OBJ/primitive material edit");for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness==.73f,"Redo missed a selected mesh material");std::cout<<"PASS Suzanne/primitive batch material edit and undo/redo\n";}
 // The parent's mixed-state dot is treated as static for duplication only.
 auto& dynamicChild=scene.addObject(std::make_unique<Object>(dynamic.instantiate(scene.physics,{20,8,0},glm::vec3(1))));auto dynamicChildState=EditorState::object(dynamicChild,0,false);dynamicChildState.parentId=source.id();const auto mixedChildId=dynamicChild.id();EditorState::restoreObject(scene,mixedChildId,dynamicChildState);
 require(scene.physicsStaticState(source)==-1,"Mixed hierarchy fixture is not mixed");scene.selectObject(&source);require(scene.duplicateSelection(),"Mixed parent copy failed");auto* mixedCopy=scene.selectedObject();require(mixedCopy->transform().position==source.transform().position,"Mixed parent copy moved away from source");require(scene.physicsStaticState(*mixedCopy)==-1,"Mixed copy changed child static/dynamic settings");require(mixedCopy->name==source.name&&mixedCopy->id()!=source.id(),"Mixed copy name/identity is incorrect");
 if(argc>=2){const auto model=std::filesystem::path(argv[1]).parent_path().parent_path()/"Pineapple_House_20K.glb";if(std::filesystem::exists(model)){
  Prefab house;house.name="House";house.modelName="Models/Pineapple_House_20K.glb";house.model=ModelType::Imported;house.isStatic=true;house.imported=std::make_shared<ModelData>(GlbImporter::Load(model));house.initializeParameters();auto& originalHouse=scene.addObject(std::make_unique<Object>(house.instantiate(scene.physics,{80,0,0},glm::vec3(1))));auto houseCopy=ObjectDuplicator::copy(scene,originalHouse);
  require(originalHouse.assembly&&houseCopy->assembly&&houseCopy->assembly->parts().size()==originalHouse.assembly->parts().size(),"Assembly not copied");
  for(std::size_t i=0;i<houseCopy->assembly->parts().size();++i){const auto& a=originalHouse.assembly->parts()[i];const auto& b=houseCopy->assembly->parts()[i];require(a.body->GetActor()!=b.body->GetActor()&&a.body->collisionFamily()!=b.body->collisionFamily(),"Assembly actor/family shared");require(bool(a.joint)==bool(b.joint),"Hinge missing from copied assembly");}
 }}
 {
 DuplicateScene empty;auto& io=ImGui::GetIO();io.ClearEventsQueue();io.ClearInputKeys();io.ClearInputMouse();
 const auto frame=[&](ImVec2 pos,bool down){io.AddMousePosEvent(pos.x,pos.y);io.AddMouseButtonEvent(1,down);ImGui::NewFrame();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({400,300});ImGui::Begin("HierarchyBoundaryTest",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);ObjectPanels::drawHierarchy(&empty,"Test");const bool open=ImGui::IsPopupOpen("HierarchyContextMenu");ImGui::End();ImGui::Render();return open;};
 for(const ImVec2 pos:{ImVec2(2,90),ImVec2(398,90),ImVec2(2,298),ImVec2(398,298),ImVec2(200,200)}){if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame(pos,false);frame(pos,true);require(frame(pos,false),"Hierarchy blank space or padding did not open context menu");}
 const auto originalBorder=ImGui::GetStyle().PopupBorderSize;
 ImGui::GetStyle().PopupBorderSize=2.f;
 // The actual create submenu must fit its longest item and its horizontal padding.
 if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame({200,200},false);frame({200,200},true);require(frame({200,200},false),"Cannot open hierarchy menu for size verification");
 auto* parent=ImGui::GetCurrentContext()->OpenPopupStack[0].Window;require(parent,"Context popup has no window");const ImVec2 hover{parent->Pos.x+parent->WindowPadding.x+4,parent->Pos.y+parent->WindowPadding.y+ImGui::GetFontSize()*.5f};for(int i=0;i<40;++i)frame(hover,false);
 require(ImGui::GetCurrentContext()->OpenPopupStack.Size>=2,"Create submenu did not open on hover");auto* submenu=ImGui::GetCurrentContext()->OpenPopupStack[1].Window;require(submenu,"Create submenu has no window");const float needed=ImGui::CalcTextSize("玩家控制器").x+submenu->WindowPadding.x*2;std::cout<<"Hierarchy create submenu width="<<submenu->Size.x<<" text/padding="<<needed<<'\n';require(submenu->Size.x+.5f>=needed,"Player controller label exceeds the submenu selection bounds");
 for(auto* popup:{parent,submenu}){
    require(popup->WindowBorderSize==0.f,"Context menu border should be hidden");
    require(popup->WindowPadding.x<=ImGui::GetFontSize()*.5f&&popup->WindowPadding.y<=ImGui::GetFontSize()*.32f,"Context menu padding too large");
 }
 require(ImGui::GetStyle().PopupBorderSize==2.f,"Menu style leaked into other popups");
 ImGui::GetStyle().PopupBorderSize=originalBorder;
 // Click the first item in the real hierarchy creation submenu.
 const ImVec2 groundRow{submenu->Pos.x+submenu->Size.x*.5f,submenu->Pos.y+submenu->WindowPadding.y+ImGui::GetFontSize()*.5f};
 frame(groundRow,false);io.AddMouseButtonEvent(0,true);frame(groundRow,false);io.AddMouseButtonEvent(0,false);frame(groundRow,false);
 auto* floorObject=empty.selectedObject();
 require(empty.objectCount()==1&&floorObject&&floorObject->name=="Ground","Ground menu did not create and select one prefab");
 const auto groundBody=floorObject->body->GetProperties();
 require(groundBody.position==glm::vec3(0)&&groundBody.scale.x==20&&groundBody.scale.z==20&&groundBody.isStatic,"Wrong ground position, size or physics");
 std::cout<<"PASS: hierarchy Ground at origin, 20 x 20, static and selected.\n";

 const auto createCamera=[&]{
    frame({200,200},false);frame({200,200},true);require(frame({200,200},false),"Open camera context");
    auto* menu=ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    const ImVec2 item{menu->Pos.x+menu->WindowPadding.x+4,menu->Pos.y+menu->WindowPadding.y+ImGui::GetFontSize()*.5f};
    for(int i=0;i<40;++i)frame(item,false);
    require(ImGui::GetCurrentContext()->OpenPopupStack.Size>=2,"Camera submenu missing");
    auto* list=ImGui::GetCurrentContext()->OpenPopupStack[1].Window;
    const ImVec2 row{list->Pos.x+list->Size.x*.5f,list->Pos.y+list->WindowPadding.y+ImGui::GetFontSize()*1.5f+ImGui::GetStyle().ItemSpacing.y};
    frame(row,false);io.AddMouseButtonEvent(0,true);frame(row,false);io.AddMouseButtonEvent(0,false);frame(row,false);
    auto* next=empty.selectedObject();require(next&&next->camera,"Camera menu creation failed");return next;
 };
 auto* first=createCamera();require(empty.camera()==first->camera.get(),"First camera not active");
 auto* next=createCamera();require(first!=next&&empty.camera()==first->camera.get(),"New camera replaced first");
 require(empty.setActiveCamera(next->id()),"Switch camera");next->camera->fieldOfView=73;next->camera->debugGrid=true;
 DuplicateScene restored;SceneArchive::restore(restored,SceneArchive::capture(empty));
 require(restored.camera()&&restored.camera()->fieldOfView==73&&restored.camera()->debugGrid,"Scene camera archive restore");
 empty.destroyObject(next->id());require(empty.camera()==first->camera.get(),"Missing fallback camera");
 std::cout<<"PASS hierarchy camera creation, active camera archive and removal fallback"<<std::endl;
 if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame({20,38},false);frame({20,38},true);require(!frame({20,38},false),"Hierarchy menu intercepted the search field");
 if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame({450,200},false);frame({450,200},true);require(!frame({450,200},false),"Hierarchy context menu opened outside its panel");
 }
 std::cout<<"PASS: actual Ctrl+D immediate static-in-place/dynamic-separated copies, occupied-space handling, source/obstacle retention, undo/redo, typing guard, independent IDs/materials, copied road behavior, child lights and assembly collision families; CPU PhysX/ImGui only, no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
