#include "Editor/ObjectDuplicator.h"
#include "Imgui/PrefabPanel.h"
#include "Imgui/ObjectPanels.h"
#include "Editor/EditorHistory.h"
#include <iostream>
using namespace engine;
static void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
class DuplicateScene final:public Scene{
public:
 PhysicsWorld physics{false};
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
int main(int argc,char** argv)try{
 DuplicateScene scene;auto camera=std::make_unique<Object>("Camera");camera->camera=std::make_unique<SceneCamera>();camera->camera->position={0,5,10};camera->camera->yaw=-90;camera->camera->pitch=-30;scene.addObject(std::move(camera));
 Prefab p;p.name=p.modelName="Cube";p.isStatic=true;p.physics.isStatic=true;p.initializeParameters();
 auto& source=scene.addObject(std::make_unique<Object>(p.instantiate(scene.physics,{20,2,0},{2,3,4})));source.meshRenderer->color={.2f,.3f,.4f};source.meshRenderer->material.roughness=.87f;auto original=source.transform();original.rotationDegrees={0,27,0};source.setTransform(original);scene.selectObject(&source);
 auto clone=ObjectDuplicator::copy(scene,source);
 require(clone->name==source.name,"Copy changed original name");require(clone->id()!=source.id()&&clone->persistentId!=source.persistentId,"Copy reused object identity");require(clone->body->GetActor()!=source.body->GetActor(),"Copy shared original actor");require(!clone->body->GetActor()->getScene(),"Preview participates in physics");require(clone->transform().scale==source.transform().scale,"Scale not copied");require(clone->meshRenderer->material.roughness==.87f,"Material not copied");
 clone->meshRenderer->color={1,0,0};require(source.meshRenderer->color==glm::vec3(.2f,.3f,.4f),"Instance edits affected source");clone.reset();
 Ui ui;ImGui::GetIO().AddMousePosEvent(400,300);ui.frame(scene);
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
 if(argc==2){Prefab road;road.modelName="Models/SpongeBobRoad/SpongeBobRoad.glb";road.model=ModelType::Imported;road.isStatic=true;road.imported=std::make_shared<ModelData>(GlbImporter::Load(argv[1]));road.initializeParameters();auto& originalRoad=scene.addObject(std::make_unique<Object>(road.instantiate(scene.physics,{30,0,0},{2,1,3})));auto copy=ObjectDuplicator::copy(scene,originalRoad);auto transform=copy->transform();transform.scale={3,1,5};copy->setTransform(transform);require(copy->meshRenderer->roadScale==transform.scale&&originalRoad.meshRenderer->roadScale==glm::vec3(2,1,3),"Road scaling behavior not isolated after duplication");}
 auto& child=scene.createPointLight("ChildLight",{0,1,0});const auto childId=child.id();auto childState=EditorState::object(child,0,false);childState.parentId=source.id();EditorState::restoreObject(scene,childId,childState);
 scene.selectObject(&source);const auto beforeChildren=scene.objectCount();require(scene.duplicateSelection(),"Hierarchy copy did not create immediately");auto* hierarchyCopy=scene.selectedObject();auto children=scene.descendants(hierarchyCopy->id());require(scene.objectCount()==beforeChildren+2&&children.size()==1,"Hierarchy children not copied");require(children[0]->id()!=childId&&children[0]->pointLight.get()!=scene.findObject(childId)->pointLight.get(),"Child identity/light is shared with source");
 // Flat OBJ imports use the same base material as primitive meshes when edited together.
 if(argc==2){DuplicateScene materials;const auto path=std::filesystem::path(argv[1]).parent_path().parent_path()/"Suzanne.obj";auto model=std::make_shared<ModelData>(ModelImporter::LoadObj(path));require(!model->vertices.empty()&&model->parts.empty(),"Suzanne fixture is not a flat OBJ mesh");
 auto& monkey=materials.createObject("Suzanne");monkey.meshRenderer=std::make_unique<MeshRenderer>();monkey.meshRenderer->importedModel=model;monkey.meshRenderer->model=ModelType::Imported;monkey.meshRenderer->modelLabel="Models/Suzanne.obj";
 auto& cube=materials.createObject("Cube");cube.meshRenderer=std::make_unique<MeshRenderer>();auto& torus=materials.createObject("Torus");torus.meshRenderer=std::make_unique<MeshRenderer>();torus.meshRenderer->model=ModelType::Torus;const std::vector<Object::Id> ids={cube.id(),torus.id(),monkey.id()};materials.selectHierarchyObjects(ids);
 cube.meshRenderer->material.metallic=.2f;torus.meshRenderer->material.metallic=.7f;monkey.meshRenderer->material.metallic=.4f;cube.meshRenderer->material.normalTexture="cube-normal.png";monkey.meshRenderer->color={.3f,.5f,.8f};
 const auto targets=SelectionMaterials::targets(materials);require(targets.size()==3,"Adding Suzanne hid batch material controls");const auto& active=targets.back();const MaterialSlot before{*active.material,*active.color,*active.surface};auto after=before;after.material.roughness=.73f;EditorHistory edits;ImGui::NewFrame();edits.beginFrame(&materials);SelectionMaterials::apply(targets,before,after);edits.endFrame();ImGui::Render();
 for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness==.73f,"Batch roughness did not apply to every selected mesh");require(cube.meshRenderer->material.metallic==.2f&&torus.meshRenderer->material.metallic==.7f&&monkey.meshRenderer->material.metallic==.4f&&cube.meshRenderer->material.normalTexture=="cube-normal.png"&&monkey.meshRenderer->color==glm::vec3(.3f,.5f,.8f),"Batch roughness overwrote unrelated material data");require(edits.undo(),"Cannot undo mixed OBJ/primitive material edit");for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness!=.73f,"Undo missed a selected mesh material");require(edits.redo(),"Cannot redo mixed OBJ/primitive material edit");for(auto id:ids)require(materials.findObject(id)->meshRenderer->material.roughness==.73f,"Redo missed a selected mesh material");std::cout<<"PASS Suzanne/primitive batch material edit and undo/redo\n";}
 // The parent's mixed-state dot is treated as static for duplication only.
 auto& dynamicChild=scene.addObject(std::make_unique<Object>(dynamic.instantiate(scene.physics,{20,8,0},glm::vec3(1))));auto dynamicChildState=EditorState::object(dynamicChild,0,false);dynamicChildState.parentId=source.id();const auto mixedChildId=dynamicChild.id();EditorState::restoreObject(scene,mixedChildId,dynamicChildState);
 require(scene.physicsStaticState(source)==-1,"Mixed hierarchy fixture is not mixed");scene.selectObject(&source);require(scene.duplicateSelection(),"Mixed parent copy failed");auto* mixedCopy=scene.selectedObject();require(mixedCopy->transform().position==source.transform().position,"Mixed parent copy moved away from source");require(scene.physicsStaticState(*mixedCopy)==-1,"Mixed copy changed child static/dynamic settings");require(mixedCopy->name==source.name&&mixedCopy->id()!=source.id(),"Mixed copy name/identity is incorrect");
 if(argc==2){const auto model=std::filesystem::path(argv[1]).parent_path().parent_path()/"Pineapple_House_20K.glb";if(std::filesystem::exists(model)){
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

 if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame({20,38},false);frame({20,38},true);require(!frame({20,38},false),"Hierarchy menu intercepted the search field");
 if(ImGui::GetCurrentContext()->OpenPopupStack.Size)ImGui::ClosePopupToLevel(0,true);frame({450,200},false);frame({450,200},true);require(!frame({450,200},false),"Hierarchy context menu opened outside its panel");
 }
 std::cout<<"PASS: actual Ctrl+D immediate static-in-place/dynamic-separated copies, occupied-space handling, source/obstacle retention, undo/redo, typing guard, independent IDs/materials, copied road behavior, child lights and assembly collision families; CPU PhysX/ImGui only, no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
