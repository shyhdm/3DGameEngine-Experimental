#include "Editor/BatchGenerator.h"
#include "Editor/EditorHistory.h"
#include "Editor/SceneArchive.h"
#include "Editor/ObjectDuplicator.h"
#include "Imgui/ObjectPanels.h"
#include "Editor/SceneObjectGizmos.h"
#include <iostream>
#include <set>
using namespace engine;
static int checks=0;
static void require(bool v,const char* message){++checks;if(!v)throw std::runtime_error(message);}
class Fixture final:public Scene {
public:
    PhysicsWorld world{false};
    ~Fixture(){objects_.clear();}
    PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}
    void render(float,int,int)override{}
};
int main()try {
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1200,900};io.DeltaTime=1.f/60;io.ConfigInputTrickleEventQueue=false;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    Prefab prefab;prefab.name="TestCube";prefab.modelName="Cube";prefab.isStatic=true;prefab.physics.isStatic=true;prefab.initialScale={2,1,3};prefab.initializeParameters();
    auto l=BatchGenerator::layout(prefab,{10,3,9},1000);require(l.capacity==45&&l.count==45,"Capacity does not respect scaled prefab bounds");require(l.grid==std::array<int,3>{5,3,3},"Full-capacity grid is incorrect");
    require(BatchGenerator::layout(prefab,{1,3,9},5).capacity==0,"Oversized prefab should not fit");require(BatchGenerator::layout(prefab,{10,0,9},5).capacity==0,"Zero size accepted");
    require(BatchGenerator::layout(prefab,{10,std::numeric_limits<float>::quiet_NaN(),9},5).capacity==0,"Nonfinite size accepted");
    for(int requested:{1,2,7,17,44,45}){
        l=BatchGenerator::layout(prefab,{10,3,9},requested);require(l.count==requested,"Requested count lost");std::vector<glm::vec3> centers;
        for(int i=0;i<l.count;++i){const auto center=l.offset(i)+l.center;centers.push_back(center);const auto edge=glm::abs(center)+l.extent*.5f;require(glm::all(glm::lessThanEqual(edge,l.size*.5f+glm::vec3(1e-5f))),"Generated geometry extends outside box");}
        for(std::size_t i=0;i<centers.size();++i)for(std::size_t j=0;j<i;++j)require(glm::any(glm::greaterThanEqual(glm::abs(centers[i]-centers[j])+glm::vec3(1e-5f),l.extent)),"Generated prefabs overlap");
    }
    auto skinny=BatchGenerator::layout(prefab,{1000000,1,3},500000);require(skinny.capacity==500000&&skinny.grid[0]==500000,"Long thin box packing failed");
    auto huge=BatchGenerator::layout(prefab,glm::vec3(1000000),std::numeric_limits<int>::max());require(huge.capacity==std::numeric_limits<int>::max(),"Large capacity overflowed");const auto last=huge.offset(huge.count-1);require(std::isfinite(last.x)&&std::isfinite(last.y)&&std::isfinite(last.z),"Large layout indexing overflowed");
    Prefab imported=prefab;auto model=std::make_shared<ModelData>();auto cube=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Box));ImportedPart part;part.mesh=cube;part.transform=glm::translate(glm::mat4(1),{4.f,0.f,0.f});model->parts.push_back(part);part.transform=glm::translate(glm::mat4(1),{-2.f,2.f,0.f});model->parts.push_back(part);imported.imported=model;
    auto off=BatchGenerator::layout(imported,{28,6,6},8);require(off.extent==glm::vec3(14,3,3)&&off.center==glm::vec3(2,1,0)&&off.capacity==8,"Multipart/off-center bounds omitted transforms or initial scale");
    EditorState::restorePrefabCache({{prefab},{}});
    Fixture scene;auto& generator=scene.createBatchGenerator("批量生成器",{12,5,-8});const auto id=generator.id();generator.batchGenerator->prefab=prefab.name;generator.batchGenerator->count=7;auto t=generator.transform();t.scale={10,3,9};t.rotationDegrees={15,38,20};generator.setTransform(t);scene.selectObject(&generator);require(SceneObjectGizmos::hasIcon(generator)&&!generator.body&&!generator.meshRenderer,"Generator should be an icon without physical geometry");
    EditorHistory history;
    const auto batch=[&]{ImGui::NewFrame();history.beginFrame(&scene);require(BatchGenerator::generate(scene,*scene.findObject(id))==7,"Wrong generated count");history.endFrame();ImGui::Render();};
    batch();require(scene.objectCount()==8&&scene.selectedObject()->id()==id,"Generation did not preserve selected generator");std::set<Object::Id> ids;const auto q=glm::quat(glm::radians(t.rotationDegrees));l=BatchGenerator::layout(prefab,t.scale,7);
    for(int i=0;i<7;++i){auto* o=scene.objectAt(i+1);require(glm::length(o->transform().position-(t.position+q*l.offset(i)))<1e-4f,"Position does not follow rotated generator");require(glm::length(o->transform().rotationDegrees-t.rotationDegrees)<1e-3f,"Prefab orientation does not follow generator");require(o->transform().scale==prefab.initialScale&&o->name==prefab.name,"Prefab settings changed");ids.insert(o->id());}
    batch();require(scene.objectCount()==15,"Second batch replaced first batch");for(std::size_t i=8;i<15;++i)require(!ids.contains(scene.objectAt(i)->id()),"Repeated generation reused IDs");
    require(history.undo()&&scene.objectCount()==8,"Undo should remove only latest batch");require(history.undo()&&scene.objectCount()==1,"Undo should remove first batch");require(history.redo()&&scene.objectCount()==8&&history.redo()&&scene.objectCount()==15,"Batch redo failed");
    auto copy=ObjectDuplicator::copy(scene,*scene.findObject(id));require(copy->batchGenerator&&copy->batchGenerator->prefab==prefab.name&&copy->batchGenerator->count==7,"Generator copy lost settings");copy->batchGenerator->count=3;require(scene.findObject(id)->batchGenerator->count==7,"Generator copy shares settings");
    const auto before=SceneArchive::fingerprint(scene);scene.findObject(id)->batchGenerator->count=5;require(SceneArchive::fingerprint(scene)!=before,"Generator edits absent from save fingerprint");
    SceneArchive::CaptureCache cache;auto archive=SceneArchive::capture(scene,&cache);require(cache.rebuilt==15,"Initial cache missed objects");scene.findObject(id)->batchGenerator->count=6;archive=SceneArchive::capture(scene,&cache);require(cache.rebuilt==1,"Generator edit should only rebuild generator record");
    Fixture restored;SceneArchive::restore(restored,archive);Object* restoredGenerator=nullptr;for(const auto& object:restored.objects())if(object->batchGenerator)restoredGenerator=object.get();require(restored.objectCount()==15&&restoredGenerator&&restoredGenerator->batchGenerator->count==6&&restoredGenerator->batchGenerator->prefab==prefab.name,"Scene roundtrip lost generator");
    SceneArchiveCodec codec;auto data=codec.encode(EditorState::object(*scene.findObject(id),0,false));data.erase("batchGenerator");require(!codec.decode<EditorState::ObjectData>(data).batchGenerator,"Legacy scene compatibility failed");
    scene.findObject(id)->batchGenerator->prefab="DoesNotExist";const auto count=scene.objectCount();bool failed=false;try{BatchGenerator::generate(scene,*scene.findObject(id));}catch(...){failed=true;}require(failed&&scene.objectCount()==count,"Missing prefab created objects");
    // Click the real panel button: every release adds one isolated undoable batch.
    scene.findObject(id)->batchGenerator->prefab=prefab.name;scene.selectObject(scene.findObject(id));
    auto camera=std::make_unique<Object>("Camera");camera->camera=std::make_unique<SceneCamera>();camera->camera->position={12,5,25};scene.addObject(std::move(camera));
    EditorHistory uiHistory;ImVec2 button;
    const auto panel=[&](bool down){io.AddMousePosEvent(button.x,button.y);io.AddMouseButtonEvent(0,down);ImGui::NewFrame();uiHistory.beginFrame(&scene);ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({650,750});ImGui::Begin("Properties",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);const auto origin=ImGui::GetCursorScreenPos();button={origin.x+10,origin.y+7*ImGui::GetFrameHeightWithSpacing()+ImGui::GetFrameHeight()*.5f};ObjectPanels::drawProperties(&scene);ImGui::End();SceneObjectGizmos::draw(scene);uiHistory.endFrame();ImGui::Render();};
    panel(false);panel(false);const auto initial=scene.objectCount();panel(true);panel(false);require(scene.objectCount()==initial+6,"Actual panel generate button did not append a batch");panel(true);panel(false);require(scene.objectCount()==initial+12,"Actual panel repeated click did not append");require(uiHistory.undo()&&scene.objectCount()==initial+6,"Actual panel clicks merged undo entries");require(uiHistory.undo()&&scene.objectCount()==initial,"Actual panel first batch did not undo");require(uiHistory.redo()&&scene.objectCount()==initial+6,"Actual panel batch did not redo");
    {
        Fixture menuScene;EditorHistory menuHistory;io.ClearEventsQueue();io.ClearInputKeys();io.ClearInputMouse();
        const auto menuFrame=[&](ImVec2 pos,bool right,bool left){io.AddMousePosEvent(pos.x,pos.y);io.AddMouseButtonEvent(1,right);io.AddMouseButtonEvent(0,left);ImGui::NewFrame();menuHistory.beginFrame(&menuScene);ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({650,750});ImGui::Begin("Hierarchy",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);ObjectPanels::drawHierarchy(&menuScene,"Test");ImGui::End();menuHistory.endFrame();ImGui::Render();};
        menuFrame({200,200},false,false);menuFrame({200,200},true,false);menuFrame({200,200},false,false);
        require(ImGui::GetCurrentContext()->OpenPopupStack.Size==1,"Hierarchy context menu did not open");
        auto* parent=ImGui::GetCurrentContext()->OpenPopupStack[0].Window;require(parent,"Hierarchy popup missing");const ImVec2 hover{parent->Pos.x+parent->WindowPadding.x+4,parent->Pos.y+parent->WindowPadding.y+ImGui::GetFontSize()*.5f};
        for(int i=0;i<40;++i)menuFrame(hover,false,false);
        require(ImGui::GetCurrentContext()->OpenPopupStack.Size>=2,"Hierarchy create submenu did not open");auto* submenu=ImGui::GetCurrentContext()->OpenPopupStack[1].Window;require(submenu,"Create submenu missing");
        const ImVec2 item{submenu->Pos.x+submenu->WindowPadding.x+12,submenu->DC.CursorMaxPos.y-ImGui::GetFontSize()*.5f};
        for(int i=0;i<40;++i)menuFrame(item,false,false);
        require(ImGui::GetCurrentContext()->OpenPopupStack.Size==3,"Generator submenu missing");
        auto* list=ImGui::GetCurrentContext()->OpenPopupStack[2].Window;
        const ImVec2 batch{list->Pos.x+list->WindowPadding.x+12,list->Pos.y+list->WindowPadding.y+ImGui::GetFontSize()*.5f};
        menuFrame(batch,false,false);menuFrame(batch,false,true);menuFrame(batch,false,false);require(menuScene.objectCount()==1&&menuScene.selectedObject()&&menuScene.selectedObject()->batchGenerator,"Create menu did not create selected batch generator");require(menuHistory.undo()&&menuScene.objectCount()==0,"Cannot undo generator created from menu");require(menuHistory.redo()&&menuScene.objectCount()==1&&menuScene.objectAt(0)->batchGenerator,"Cannot redo generator created from menu");
    }
    ImGui::DestroyContext();std::cout<<"PASS "<<checks<<" batch-generator checks: packing, rotated placement, repeated generation, undo/redo, copy, incremental serialization and legacy loading; CPU PhysX/ImGui, no engine window.\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
