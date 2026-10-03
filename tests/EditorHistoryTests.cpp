#include "Imgui/DebugPanel.h"
#include <iostream>
struct TestScene:engine::Scene {
 engine::PhysicsWorld* world=nullptr;
 engine::PhysicsWorld* editorPhysicsWorld()noexcept override{return world;}
 void render(float,int,int)override{}
};
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
engine::EditorHistory history;
void frame(TestScene& scene,const std::function<void()>& edit={}) {
 ImGui::NewFrame();history.beginFrame(&scene);history.shortcuts();
 const auto before=engine::EditorState::scene(scene);
 ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({500,500});
 ImGui::Begin("Hierarchy",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize);
 engine::ObjectPanels::drawHierarchy(&scene,"Test");
 if(edit)edit();
 ImGui::End();
 engine::EditorHistory::recordScene(scene,before,engine::EditorState::scene(scene));history.endFrame();ImGui::Render();
}
ImGuiWindow* childWindow(){for(auto* w:ImGui::GetCurrentContext()->Windows)if(w->ParentWindow&&std::string(w->Name).find("HierarchyObjects")!=std::string::npos)return w;throw std::runtime_error("No hierarchy child window");}
void click(TestScene& scene,ImVec2 point,int button) {
 auto& io=ImGui::GetIO();io.AddMousePosEvent(point.x,point.y);frame(scene);
 io.AddMouseButtonEvent(button,true);frame(scene);io.AddMouseButtonEvent(button,false);frame(scene);frame(scene);
}
void deleteRow(TestScene& scene,int row) {
 frame(scene);auto* w=childWindow();
 click(scene,{w->WorkRect.Min.x+100,w->WorkRect.Min.y+row*ImGui::GetTextLineHeightWithSpacing()+8},ImGuiMouseButton_Right);
 auto& popups=ImGui::GetCurrentContext()->OpenPopupStack;
 require(!popups.empty()&&popups.back().Window,"Context menu did not open");auto* popup=popups.back().Window;
 click(scene,{popup->WorkRect.Min.x+10,popup->WorkRect.Min.y+8},ImGuiMouseButton_Left);
}
void key(TestScene& scene,bool redo) {
 auto& io=ImGui::GetIO();frame(scene);frame(scene);
 io.AddKeyEvent(ImGuiMod_Ctrl,true);if(redo)io.AddKeyEvent(ImGuiMod_Shift,true);frame(scene);
 io.AddKeyEvent(ImGuiKey_Z,true);frame(scene);io.AddKeyEvent(ImGuiKey_Z,false);frame(scene);
 io.AddKeyEvent(ImGuiMod_Ctrl,false);if(redo)io.AddKeyEvent(ImGuiMod_Shift,false);frame(scene);
 require(history.error().empty(),history.error().c_str());
}
int main() {
 try {
  ImGui::CreateContext();auto& io=ImGui::GetIO();io.DisplaySize={800,600};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
  unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
  engine::PhysicsWorld world(false);TestScene scene;scene.world=&world;
  auto& first=scene.createObject("First");const auto firstId=first.id();
  auto& second=scene.createObject("Second");const auto secondId=second.id();scene.selectObject(&first);
  frame(scene);frame(scene);deleteRow(scene,1);
  require(!scene.findObject(secondId)&&scene.findObject(firstId),"Wrong row deleted");
  key(scene,false);require(scene.findObject(secondId)&&scene.objectCount()==2,"Ctrl+Z did not restore deleted object identity");
  key(scene,true);require(!scene.findObject(secondId)&&scene.objectCount()==1,"Ctrl+Shift+Z did not redo deletion");
  key(scene,false);
  frame(scene,[&]{scene.findObject(firstId)->name="Edited";});key(scene,false);
  require(scene.findObject(firstId)->name=="First","Name edit undo failed");
  frame(scene,[&]{scene.findObject(firstId)->name="New branch";});require(!history.canRedo(),"New edit did not clear redo");
  history.clear();
  auto textFrame=[&]{frame(scene,[&]{ImGui::InputText("EditName",&scene.findObject(firstId)->name);});};
  textFrame();
  // Activate a real InputText and verify the global history wins over its native text undo.
  ImGui::NewFrame();history.beginFrame(&scene);history.shortcuts();const auto textBefore=engine::EditorState::scene(scene);
  ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({500,500});ImGui::Begin("TextEdit");
  ImGui::SetKeyboardFocusHere();ImGui::InputText("Name",&scene.findObject(firstId)->name);ImGui::End();
  engine::EditorHistory::recordScene(scene,textBefore,engine::EditorState::scene(scene));history.endFrame();ImGui::Render();
  const auto nameBefore=scene.findObject(firstId)->name;
  auto focusedTextFrame=[&]{ImGui::NewFrame();history.beginFrame(&scene);history.shortcuts();const auto before=engine::EditorState::scene(scene);ImGui::Begin("TextEdit");ImGui::InputText("Name",&scene.findObject(firstId)->name);ImGui::End();engine::EditorHistory::recordScene(scene,before,engine::EditorState::scene(scene));history.endFrame();ImGui::Render();};
  focusedTextFrame();io.AddInputCharactersUTF8("abc");focusedTextFrame();require(scene.findObject(firstId)->name!=nameBefore,"Text input did not edit");
  io.AddKeyEvent(ImGuiMod_Ctrl,true);focusedTextFrame();io.AddKeyEvent(ImGuiKey_Z,true);focusedTextFrame();
  require(scene.findObject(firstId)->name==nameBefore,"Global undo conflicted with active InputText");
  io.AddKeyEvent(ImGuiKey_Z,false);focusedTextFrame();io.AddKeyEvent(ImGuiMod_Ctrl,false);focusedTextFrame();
  scene.destroyObject(firstId);scene.destroyObject(secondId);history.clear();
  engine::Prefab prefab;prefab.name="House";prefab.modelName="Models/Squidward_House.glb";prefab.model=engine::ModelType::Imported;prefab.isStatic=true;
  prefab.imported=std::make_shared<engine::ModelData>(engine::GlbImporter::Load(std::filesystem::path(ENGINE_ASSET_DIR)/"Models/Squidward_House.glb"));prefab.initializeParameters();
  auto& house=scene.addObject(std::make_unique<engine::Object>(prefab.instantiate(world,{0,0,0},{1,1,1})));const auto houseId=house.id();
  auto parts= [&]() -> auto& {return scene.findObject(houseId)->assembly->parts();};
  const auto it=std::find_if(parts().begin(),parts().end(),[](const auto& p){return p.name=="Window_Right_Hinge";});
  const auto index=static_cast<std::size_t>(it-parts().begin());
  frame(scene);auto* w=childWindow();click(scene,{w->WorkRect.Min.x+5,w->WorkRect.Min.y+8},ImGuiMouseButton_Left);
  deleteRow(scene,static_cast<int>(index)+1);require(parts().size()==3,"Child delete failed");
  key(scene,false);require(parts().size()==4&&parts()[index].joint,"Undo did not restore child hinge");
  require(scene.findObject(houseId)->meshRenderer->materialSlots.size()==4,"Undo did not restore material slot");
  require(world.GetScene().getNbActors(physx::PxActorTypeFlag::eRIGID_STATIC|physx::PxActorTypeFlag::eRIGID_DYNAMIC)==5,"Restored body count incorrect");
  key(scene,true);require(parts().size()==3,"Redo child delete failed");key(scene,false);
  history.clear();const auto original=engine::EditorState::object(*scene.findObject(houseId)).key;
  frame(scene,[&]{auto* o=scene.findObject(houseId);o->setTransform({{3,2,1},{0,20,0},{1.2f,1.3f,1.1f}});o->meshRenderer->materialSlots[0].material.roughness=.123f;parts()[index].name="Window Edited";parts()[index].body->SetMass(10);parts()[index].body->SetVelocity({1,2,3});parts()[index].body->SetAngularVelocity({.1f,.2f,.3f});parts()[index].body->SetDamping(.4f,.5f);parts()[index].body->SetMaterial(.7f,.8f,.9f);parts()[index].hinge->lowerDegrees=-70;parts()[index].joint->setLimits(-70,0);});
  const auto edited=engine::EditorState::object(*scene.findObject(houseId)).key;
  require(original!=edited,"Test edit did not change state");key(scene,false);
  require(engine::EditorState::object(*scene.findObject(houseId)).key==original,"Parameter undo was incomplete");
  key(scene,true);require(engine::EditorState::object(*scene.findObject(houseId)).key==edited,"Parameter redo was incomplete");
  history.clear();const auto beforeMass=parts()[index].body->GetProperties().mass;
  for(float mass:{11.f,12.f,13.f})frame(scene,[&]{ImGui::SetActiveID(12345,ImGui::GetCurrentWindow());ImGui::KeepAliveID(12345);parts()[index].body->SetMass(mass);});
  frame(scene,[]{ImGui::ClearActiveID();});key(scene,false);
  require(std::abs(parts()[index].body->GetProperties().mass-beforeMass)<.001f,"Continuous drag did not coalesce");
  require(!history.canUndo(),"Drag created multiple undo steps");key(scene,true);require(std::abs(parts()[index].body->GetProperties().mass-13)<.001f,"Drag redo lost final value");
  history.clear();const auto authored=parts()[index].body->collisionSettings();
  frame(scene,[&]{auto settings=authored;settings.mode=engine::CollisionMode::None;parts()[index].body->requestCollision(settings);});
  require(parts()[index].body->GetActor()->getNbShapes()==0,"Collision removal failed");key(scene,false);
  require(parts()[index].body->GetActor()->getNbShapes()>0&&parts()[index].body->collisionSettings()==authored,"Collision undo failed");key(scene,true);
  require(parts()[index].body->GetActor()->getNbShapes()==0,"Collision redo failed");key(scene,false);
  history.clear();
  frame(scene,[&]{auto settings=authored;settings.mode=engine::CollisionMode::Decomposition;settings.quality=0;settings.maxHulls=2;parts()[index].body->requestCollision(settings);});
  require(parts()[index].body->collisionPending(),"Decomposition request was lost");key(scene,false);
  require(!parts()[index].body->collisionPending()&&parts()[index].body->collisionSettings()==authored,"Undo did not cancel pending collision change");
  key(scene,true);require(parts()[index].body->collisionPending(),"Redo did not restore decomposition job");key(scene,false);
  auto single=authored;single.mode=engine::CollisionMode::SingleConvex;parts()[index].body->requestCollision(single);history.clear();
  auto collisionFrame=[&]{ImGui::NewFrame();history.beginFrame(&scene);history.shortcuts();const auto before=engine::EditorState::scene(scene);ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({500,200});ImGui::Begin("CollisionTest",nullptr,ImGuiWindowFlags_NoTitleBar);engine::CollisionEditor::body(*parts()[index].body,&scene,houseId,parts()[index].node);ImGui::End();engine::EditorHistory::recordScene(scene,before,engine::EditorState::scene(scene));history.endFrame();ImGui::Render();};
  collisionFrame();collisionFrame();auto* cw=ImGui::FindWindowByName("CollisionTest");
  const auto sliderY=cw->WorkRect.Min.y+ImGui::GetFrameHeightWithSpacing()+8;
  io.AddMousePosEvent(cw->WorkRect.Min.x+50,sliderY);collisionFrame();io.AddMouseButtonEvent(ImGuiMouseButton_Left,true);collisionFrame();
  io.AddMousePosEvent(cw->WorkRect.Min.x+80,sliderY);collisionFrame();
  require(history.canUndo(),"Collision slider draft was not recorded during drag");
  require(parts()[index].body->collisionSettings().maxVertices==single.maxVertices,"Expensive collision generation was submitted during drag");
  key(scene,false);require(parts()[index].body->collisionSettings().maxVertices==single.maxVertices,"Mid-drag collision undo failed");
  io.AddMouseButtonEvent(ImGuiMouseButton_Left,false);frame(scene);key(scene,true);
  require(parts()[index].body->collisionSettings().maxVertices!=single.maxVertices,"Mid-drag collision redo lost the slider value");
  parts()[index].body->requestCollision(authored);
  history.clear();world.Update(1.f/60);frame(scene);require(!history.canUndo(),"Simulation produced an undo record");
  deleteRow(scene,0);require(!scene.findObject(houseId),"Root deletion failed");key(scene,false);
  require(scene.findObject(houseId)&&parts().size()==4,"Undo whole assembly failed");key(scene,true);
  require(world.GetScene().getNbActors(physx::PxActorTypeFlag::eRIGID_STATIC|physx::PxActorTypeFlag::eRIGID_DYNAMIC)==0,"Redo leaked actors");
  history.clear();
  frame(scene,[&]{scene.createObject("Created");});require(scene.objectCount()==1,"Create failed");key(scene,false);require(scene.objectCount()==0,"Undo creation failed");key(scene,true);require(scene.objectCount()==1,"Redo creation failed");
  while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());history.clear();
  engine::Object::Id instanceId=0;
  frame(scene,[&]{ImGui::SetActiveID(7001,ImGui::GetCurrentWindow());ImGui::KeepAliveID(7001);instanceId=scene.addObject(std::make_unique<engine::Object>(prefab.instantiate(world,{0,0,0},{1,1,1}))).id();});
  // Pressing a parameter control activates it before its value changes on a later frame.
  frame(scene,[&]{ImGui::SetActiveID(9001,ImGui::GetCurrentWindow());ImGui::KeepAliveID(9001);});
  const auto originalRoughness=scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness;
  for(float value:{.2f,.3f,.4f})frame(scene,[&]{ImGui::SetActiveID(9001,ImGui::GetCurrentWindow());ImGui::KeepAliveID(9001);scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness=value;});
  frame(scene,[]{ImGui::ClearActiveID();});key(scene,false);
  require(scene.findObject(instanceId),"Parameter undo deleted the newly created instance");
  require(scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness==originalRoughness,"Parameter undo did not restore the original value");
  require(scene.findObject(instanceId)->assembly->parts().size()==4,"Parameter undo lost instance children");
  key(scene,true);require(std::abs(scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness-.4f)<.001f,"Parameter redo failed");
  frame(scene,[&]{ImGui::SetActiveID(9001,ImGui::GetCurrentWindow());ImGui::KeepAliveID(9001);});
  frame(scene,[&]{ImGui::SetActiveID(9001,ImGui::GetCurrentWindow());ImGui::KeepAliveID(9001);scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness=.6f;});
  frame(scene,[]{ImGui::ClearActiveID();});key(scene,false);
  require(scene.findObject(instanceId)&&std::abs(scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness-.4f)<.001f,"Separate gestures on the same control were merged");
  key(scene,false);key(scene,false);require(!scene.findObject(instanceId),"Creation was not its own undo step");
  key(scene,true);require(scene.findObject(instanceId),"Creation redo did not restore the instance");
  key(scene,true);require(std::abs(scene.findObject(instanceId)->meshRenderer->materialSlots[0].material.roughness-.4f)<.001f,"Separate parameter redo failed");
  while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());
  history.clear();engine::RenderSettings render;engine::PhysicsSettings physics;ImGuiStyle style=ImGui::GetStyle();
  using Global=std::tuple<engine::RenderSettings,engine::PhysicsSettings,ImGuiStyle>;
  frame(scene,[&]{const Global a{render,physics,style};render.lightingModel=engine::LightingModel::BlinnPhong;render.blinnPhong.exposureEV=2;render.background={.2f,.3f,.4f};render.depthTest=false;physics.launchMass=3;physics.launchSpeed=4;style.FontSizeBase=22;style.Colors[ImGuiCol_Button]={1,0,0,1};const Global b{render,physics,style};engine::EditorHistory::record("test-global",a,b,[&](const Global& s){std::tie(render,physics,style)=s;},0);});
  key(scene,false);require(render.depthTest&&physics.launchMass==10&&style.FontSizeBase!=22,"Global settings undo failed");
  key(scene,true);require(!render.depthTest&&physics.launchMass==3&&style.FontSizeBase==22,"Global settings redo failed");
  history.clear();const auto assets=std::filesystem::path(ENGINE_ASSET_DIR);engine::Prefab::load(assets/"Scripts/Prefabs.lua",assets);
  const auto cacheOriginal=engine::EditorState::prefabCache();
  frame(scene,[&]{const auto a=engine::EditorState::prefabCache();auto edited=*engine::Prefab::find("Squidward_House");edited.initialScale={2,2,2};edited.nodePhysics[0].mass=17;edited.materialSlots[0].material.roughness=.12f;engine::Prefab::save(edited);const auto b=engine::EditorState::prefabCache();engine::EditorHistory::record("prefab-cache",a,b,[](const auto& s){engine::EditorState::restorePrefabCache(s);},5);});
  key(scene,false);require(engine::EditorState::cacheKey(engine::EditorState::prefabCache())==engine::EditorState::cacheKey(cacheOriginal),"Prefab cache undo failed");
  key(scene,true);require(engine::Prefab::find("Squidward_House")->initialScale.x==2,"Prefab cache redo failed");
  history.clear();while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());
  auto otherWorld=std::make_unique<engine::PhysicsWorld>(false);
  auto& restoredHouse=scene.addObject(std::make_unique<engine::Object>(prefab.instantiate(world,{0,0,0},{1,1,1})));const auto restoredHouseId=restoredHouse.id();
  bool computeMode=false;
  frame(scene,[&]{const auto a=engine::EditorState::scene(scene);const auto clearScene=[&](bool value){while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());computeMode=value;scene.world=value?otherWorld.get():&world;scene.createObject("Reset scene");};clearScene(true);const auto b=engine::EditorState::scene(scene);engine::EditorHistory::record("test-compute",false,true,[clearScene,a,b,&scene](bool value){clearScene(value);engine::EditorState::restoreScene(scene,value?b:a);},0);});
  key(scene,false);require(!computeMode&&scene.findObject(restoredHouseId)&&scene.objectCount()==1,"World change undo duplicated reset objects");
  require(scene.findObject(restoredHouseId)->body->GetActor()->getScene()==&world.GetScene(),"Restored actor used the wrong physics world");
  key(scene,true);require(computeMode&&!scene.findObject(restoredHouseId)&&scene.objectCount()==1,"World change redo duplicated reset objects");key(scene,false);
  frame(scene,[&]{scene.detachNode(*scene.findObject(restoredHouseId),3);});require(scene.objectCount()==2,"Detach failed");
  key(scene,false);require(scene.objectCount()==1&&scene.findObject(restoredHouseId)->assembly->parts().size()==4,"Undo detach did not restore parent structure");
  key(scene,true);require(scene.objectCount()==2&&scene.findObject(restoredHouseId)->assembly->parts().size()==3,"Redo detach failed");
  while(scene.objectCount())scene.destroyObject(scene.objectAt(0)->id());history.clear();
  std::cout<<"PASS: keyboard undo/redo, deletion of object/child/assembly, creation, identity, transforms, materials, mass, velocities, friction, damping, hinges, coalesced edits, redo invalidation, text input, collision drafts/jobs, global settings, prefab cache, world rebuilding, detachment and simulation exclusion.\n";
  ImGui::DestroyContext();return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
