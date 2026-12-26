#include "../../Assets/Scripts/Scene/Test/Museum/DiamondGenerator.h"
#include "Editor/SceneArchive.h"
#include "Editor/ObjectDuplicator.h"
#include "Imgui/ObjectPanels.h"
#include "Editor/SceneObjectGizmos.h"
#include <iostream>
#include <set>
#include "Physics/Flow/GasGenerator.h"
using namespace engine;
namespace {
int checks=0;
void require(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
class Fixture final:public Scene {
public:PhysicsWorld world{false};~Fixture(){objects_.clear();}PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}void render(float,int,int)override{}
};
struct CounterRuntime final:SpecialObjectRuntime {};
SpecialObjectType counterType(){
    SpecialObjectType type;type.id="test.counter";type.name="独有移动物体";
    type.create=[](Scene&,glm::vec3 position){auto object=std::make_unique<Object>("Counter");Transform t;t.position=position;object->setTransform(t);object->specialData={{"phase",0}};return object;};
    type.restore=[](Scene&,Object& object){object.specialRuntime=std::make_shared<CounterRuntime>();};
    type.update=[](Scene&,Object& object,float dt){object.specialData["phase"]=object.specialData.at("phase").get<float>()+dt;auto t=object.transform();t.position.x+=dt;object.setTransform(t);};
    type.actions["reset"]=[](Scene&,Object& object,const nlohmann::json&)->nlohmann::json {object.specialData["phase"]=0;return true;};return type;
}
}
int main()try{
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1200,900};io.DeltaTime=1.f/60;io.ConfigInputTrickleEventQueue=false;
    unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    {
        Fixture ranges;gas::install(ranges);
        auto& eye=ranges.createObject("Camera");eye.camera=std::make_unique<SceneCamera>();
        eye.camera->position={0,0,8};eye.camera->yaw=-90;eye.camera->pitch=0;
        ranges.setActiveCamera(eye.id());ranges.setShowIcons(false);
        for(auto preset:{"fire","smoke"}){
            auto& emitter=ranges.createParticleGenerator(gas::typeId,glm::vec3(0));
            require(emitter.boxDebugGizmo(),"New gas range hidden");
            emitter.specialData["preset"]=preset;
            auto pose=emitter.transform();
            require(glm::length(gas::emissionDirection(pose)-glm::vec3(0,1,0))<1e-5f,"Default emission direction");
            pose.rotationDegrees={90,0,0};
            require(glm::length(gas::emissionDirection(pose)-glm::vec3(0,0,1))<1e-5f,"Forward emission");
            pose.rotationDegrees={0,0,180};
            require(glm::length(gas::emissionDirection(pose)-glm::vec3(0,-1,0))<1e-5f,"Downward emission");
            pose.rotationDegrees={0,0,gas::smoke(emitter)?90.f:-90.f};
            pose.scale={.75f,1.f,.5f};
            emitter.setTransform(pose);
            emitter.specialData["hideBox"]=true;emitter.specialBox=false;
        }
        auto oldArchive=SceneArchive::capture(ranges);
        Fixture loaded;gas::install(loaded);SceneArchive::restore(loaded,oldArchive);
        loaded.setShowIcons(false);loaded.selectObject(nullptr);
        int found=0;
        for(auto& obj:loaded.objects())if(obj->particleGenerator==gas::typeId){
            require(obj->boxDebugGizmo()&&!obj->specialData.contains("hideBox"),"Legacy gas range hidden");
            const auto axis=loaded.typeDefinition(*obj)->debugEmissionDirection(*obj);
            require(glm::length(axis-glm::vec3(gas::smoke(*obj)?-1.f:1.f,0,0))<1e-5f,"Saved emission axis");
            ++found;
        }
        require(found==2,"Missing gas emitters");
        ImGui::NewFrame();SceneObjectGizmos::draw(loaded);
        require(ImGui::GetBackgroundDrawList()->VtxBuffer.Size>=2*3*48*4,"Unselected gas wire spheres missing");
        ImGui::Render();
        std::cout<<"PASS unselected fire and smoke ranges after legacy restore\n";
    }
    Prefab largePrefab;largePrefab.name="大钻石";largePrefab.modelName="Cube";largePrefab.initialScale={2,1.2f,2};largePrefab.material.transmission=1;largePrefab.material.dispersion=2;largePrefab.initializeParameters();
    auto smallPrefab=largePrefab;smallPrefab.name="小钻石";smallPrefab.initialScale={.9f,.65f,.9f};
    EditorState::restorePrefabCache({{largePrefab,smallPrefab},{}});
    Fixture scene,other;SpecialObjectProviders::install(scene,"Assets/Scripts/Scene/Test/Museum");SpecialObjectProviders::install(other,"Assets/Scripts/Scene/Test/Default");
    require(scene.specialObjectTypes().size()==1&&other.specialObjectTypes().empty(),"Types leaked to another scene");
    bool failed=false;try{other.createSpecialObject(museum::DiamondGeneratorType);}catch(...){failed=true;}require(failed,"Foreign scene created a private type");
    auto& generator=scene.createSpecialObject(museum::DiamondGeneratorType,{},glm::vec3(0,7,0));const auto id=generator.id();scene.selectObject(&generator);
    require(!generator.batchGenerator&&!generator.meshRenderer&&!generator.body&&generator.specialBox,"Unique object became a generic generator");
    require(generator.specialData.at("count")==32&&generator.transform().scale==glm::vec3(8.7f,2.9f,8.2f),"Default state or dimensions changed");
    generator.specialData["count"]=8;
    EditorHistory history;
    const auto generate=[&]{ImGui::NewFrame();history.beginFrame(&scene);require(scene.specialObjectAction(*scene.findObject(id),"generate")==8,"Wrong spawn count");history.endFrame();ImGui::Render();};
    require(!generator.specialData.at("smallDiamond").get<bool>()&&!generator.specialData.at("randomizeMaterial").get<bool>(),"Unexpected defaults");
    generator.specialData={{"count",8},{"mixSizes",true}};
    generate();
    for(std::size_t i=1;i<scene.objectCount();++i){
        const auto& object=*scene.objectAt(i);const auto& m=object.meshRenderer->material;
        require(object.name=="大钻石"&&m.attenuationColor==largePrefab.material.attenuationColor&&
                m.attenuationDistance==largePrefab.material.attenuationDistance&&m.roughness==largePrefab.material.roughness&&
                m.ior==largePrefab.material.ior&&m.dispersion==largePrefab.material.dispersion&&m.thickness==largePrefab.material.thickness,
                "Legacy/default must generate unchanged large diamonds");
    }
    require(history.undo()&&scene.objectCount()==1,"Default large-only generation did not undo");
    auto& data=scene.findObject(id)->specialData;
    data={{"count",8},{"smallDiamond",true},{"randomizeMaterial",true}};
    generate();require(scene.objectCount()==9&&scene.selectedObject()->id()==id,"Generation lost selection or objects");
    std::vector<MaterialSettings> materials;std::set<float> distances,indices,roughness,dispersion,thickness;
    for(std::size_t i=1;i<scene.objectCount();++i){
        const auto& object=*scene.objectAt(i);const auto& m=object.meshRenderer->material;materials.push_back(m);
        require(object.name=="小钻石"&&object.specialType.empty()&&m.transmission==1,"Wrong diamond or transmission");
        distances.insert(m.attenuationDistance);indices.insert(m.ior);roughness.insert(m.roughness);
        dispersion.insert(m.dispersion);thickness.insert(m.thickness);
        require(m.attenuationDistance>=3&&m.attenuationDistance<=9&&m.ior>=1.46f&&m.ior<=1.62f&&
            m.roughness>=.022f&&m.roughness<=.065f&&m.dispersion>=1.55f&&m.dispersion<=2.25f&&
            m.thickness>=.58f&&m.thickness<=.82f,"Randomized diamond outside range");
        const auto c=m.attenuationColor;
        require(std::max({c.r,c.g,c.b})==1.f&&std::min({c.r,c.g,c.b})>=.019f,"Invalid absorption");
    }
    require(distances.size()>1&&indices.size()>1&&roughness.size()>1&&dispersion.size()>1&&thickness.size()>1,"Missing instance variation");
    generate();require(scene.objectCount()==17,"Repeated action replaced a batch");require(history.undo()&&scene.objectCount()==9,"Undo latest batch failed");require(history.undo()&&scene.objectCount()==1,"Undo first batch failed");
    require(history.redo()&&scene.objectCount()==9,"Redo first batch failed");for(std::size_t i=1;i<scene.objectCount();++i)require(scene.objectAt(i)->meshRenderer->material==materials[i-1],"Redo rerolled random materials");
    auto copy=ObjectDuplicator::copy(scene,*scene.findObject(id));require(copy->id()!=id&&copy->specialType==museum::DiamondGeneratorType&&copy->specialData==scene.findObject(id)->specialData&&!copy->batchGenerator&&copy->specialRuntime,"Copy lost unique state/runtime");
    copy->specialData["count"]=2;require(scene.findObject(id)->specialData.at("count")==8,"Copy shares mutable state");
    const auto fingerprint=SceneArchive::fingerprint(scene);scene.findObject(id)->specialData["count"]=3;require(SceneArchive::fingerprint(scene)!=fingerprint,"Unique state absent from dirty tracking");
    SceneArchive::CaptureCache cache;auto archive=SceneArchive::capture(scene,&cache);scene.findObject(id)->specialData["count"]=4;archive=SceneArchive::capture(scene,&cache);require(cache.rebuilt==1,"Unique edit invalidates all scene records");
    Fixture restored;SpecialObjectProviders::install(restored,"Assets/Scripts/Scene/Test/Museum");SceneArchive::restore(restored,archive);Object* saved=nullptr;for(const auto& o:restored.objects())if(!o->specialType.empty())saved=o.get();require(saved&&saved->specialData.at("count")==4&&saved->specialData.at("smallDiamond")==true&&saved->specialData.at("randomizeMaterial")==true&&saved->specialRuntime&&!saved->batchGenerator,"Roundtrip lost unique state/runtime");
    SceneArchiveCodec codec;auto legacy=codec.encode(EditorState::object(*scene.findObject(id),0,false));legacy.erase("specialType");legacy.erase("specialData");legacy.erase("specialBox");require(codec.decode<EditorState::ObjectData>(legacy).specialType.empty(),"Legacy object compatibility failed");
    scene.registerSpecialObjectType(counterType());auto& counter=scene.createSpecialObject("test.counter",{},glm::vec3(3));require(!counter.batchGenerator&&!counter.specialBox,"Non-generator extension was forced to generator");scene.updateSpecialObjects(.5f);require(counter.specialData.at("phase")==.5f&&counter.transform().position.x==3.5f,"Custom update did not run");require(scene.specialObjectAction(counter,"reset")==true&&counter.specialData.at("phase")==0,"Custom action failed");
    // Draw and click the actual special inspector; only its own code supplies parameters.
    scene.selectObject(scene.findObject(id));scene.findObject(id)->specialData["count"]=4;EditorHistory uiHistory;ImVec2 button;
    const auto panel=[&](bool down){io.AddMousePosEvent(button.x,button.y);io.AddMouseButtonEvent(0,down);ImGui::NewFrame();uiHistory.beginFrame(&scene);ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({650,750});ImGui::Begin("Properties",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);const auto origin=ImGui::GetCursorScreenPos();button={origin.x+10,origin.y+7*ImGui::GetFrameHeightWithSpacing()+ImGui::GetFrameHeight()*.5f};ObjectPanels::drawProperties(&scene);ImGui::End();uiHistory.endFrame();ImGui::Render();};
    panel(false);panel(false);const auto initial=scene.objectCount();panel(true);panel(false);require(scene.objectCount()==initial+4,"Unique inspector button did not generate");require(uiHistory.undo()&&scene.objectCount()==initial,"Unique inspector generation did not undo");
    {
        Fixture menuScene;SpecialObjectProviders::install(menuScene,"Assets/Scripts/Scene/Test/Museum");EditorHistory menuHistory;io.ClearEventsQueue();io.ClearInputKeys();io.ClearInputMouse();
        const auto menuFrame=[&](ImVec2 pos,bool right,bool left){io.AddMousePosEvent(pos.x,pos.y);io.AddMouseButtonEvent(1,right);io.AddMouseButtonEvent(0,left);ImGui::NewFrame();menuHistory.beginFrame(&menuScene);ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({650,750});ImGui::Begin("Hierarchy",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);ObjectPanels::drawHierarchy(&menuScene,"Museum");ImGui::End();menuHistory.endFrame();ImGui::Render();};
        for(auto id:{"particles.fluid","particles.solid"}){
            ParticleGeneratorType t;t.id=id;t.name=id;
            t.create=[](Scene&,glm::vec3){return std::make_unique<Object>("Emitter");};
            menuScene.registerParticleGenerator(std::move(t));
        }
        gas::install(menuScene);
        for(int choice=0;choice<4;++choice){
            menuFrame({200,200},false,false);menuFrame({200,200},true,false);menuFrame({200,200},false,false);
            require(ImGui::GetCurrentContext()->OpenPopupStack.Size==1,"Hierarchy context menu did not open");
            auto* parent=ImGui::GetCurrentContext()->OpenPopupStack[0].Window;const ImVec2 hover{parent->Pos.x+parent->WindowPadding.x+4,parent->Pos.y+parent->WindowPadding.y+ImGui::GetFontSize()*.5f};
            for(int i=0;i<40;++i)menuFrame(hover,false,false);
            require(ImGui::GetCurrentContext()->OpenPopupStack.Size>=2,"Create submenu did not open");auto* submenu=ImGui::GetCurrentContext()->OpenPopupStack[1].Window;
            // Ground, point light, spot light, player controller, generator submenu.
            constexpr int commonItems=5;
            require(submenu->DC.CursorMaxPos.y-submenu->DC.CursorStartPos.y<(commonItems+.5f)*(ImGui::GetFontSize()+ImGui::GetStyle().ItemSpacing.y),"Scene-private types leaked into hierarchy create menu");
            const ImVec2 item{submenu->Pos.x+submenu->WindowPadding.x+12,submenu->Pos.y+submenu->WindowPadding.y+(commonItems-1)*(ImGui::GetFontSize()+ImGui::GetStyle().ItemSpacing.y)+ImGui::GetFontSize()*.5f};
            for(int i=0;i<40;++i)menuFrame(item,false,false);
            require(ImGui::GetCurrentContext()->OpenPopupStack.Size==3,"Generator submenu did not open");
            auto* list=ImGui::GetCurrentContext()->OpenPopupStack[2].Window;
            ImVec2 entry{list->Pos.x+list->WindowPadding.x+12,list->Pos.y+list->WindowPadding.y+
                choice*(ImGui::GetFontSize()+ImGui::GetStyle().ItemSpacing.y)+ImGui::GetFontSize()*.5f};
            menuFrame(entry,false,false);menuFrame(entry,false,true);menuFrame(entry,false,false);
            auto* o=menuScene.selectedObject();
            require(menuScene.objectCount()==1&&o&&o->specialType.empty(),"Generator creation or selection failed");
            require(choice?o->particleGenerator==menuScene.particleGeneratorTypes()[choice-1].id:o->batchGenerator.has_value(),"Wrong generator");
            if(choice==3){
                require(!gas::smoke(*o)&&gas::settings(*o).fuel>0&&gas::settings(*o).smokeDissipation==5.f,"Missing fire default");
                require(gas::settings(*o).coupleRateVelocity==30.f,"Default fire coupling");
                o->specialData["fire"]["coupleRateVelocity"]=0.f;
                o->specialData["fire"]["fuel"]=2.f;
                o->specialData["preset"]="smoke";
                require(gas::settings(*o).fuel==0&&gas::settings(*o).radius==1.6f&&gas::settings(*o).smokeDissipation==.55f,"Smoke preset");
                require(gas::settings(*o).coupleRateVelocity==30.f,"Default smoke coupling");
                o->specialData["smoke"]["coupleRateVelocity"]=124.f;
                require(gas::settings(*o).coupleRateVelocity==120.f,"Smoke coupling bound");
                o->specialData["smoke"]["coupleRateVelocity"]=15.f;
                o->specialData["smoke"]["smoke"]=3.f;
                const auto encoded=codec.encode(EditorState::object(*o,0,false));
                auto decoded=codec.decode<EditorState::ObjectData>(encoded);
                require(decoded.particleGenerator==gas::typeId&&decoded.specialData==o->specialData,"Gas archive");
                o->specialData["preset"]="fire";
                require(gas::settings(*o).fuel==2.f&&gas::settings(*o).coupleRateVelocity==0.f,"Lost fire overrides");
            }
            require(menuHistory.undo()&&menuScene.objectCount()==0&&menuHistory.redo()&&menuScene.objectCount()==1,"Generator undo/redo failed");
            require(menuHistory.undo()&&menuScene.objectCount()==0,"Expected empty Museum");
        }
        // The type must still be available when there are no instances.
        const auto popup=[&](){
            menuFrame({200,300},false,false);menuFrame({200,300},true,false);
            menuFrame({200,300},false,false);menuFrame({200,300},false,false);
            require(ImGui::GetCurrentContext()->OpenPopupStack.Size==1,"Expected hierarchy popup");
            return ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        };
        auto* parent=popup();
        const float withSpecial=parent->DC.CursorMaxPos.y-parent->DC.CursorStartPos.y;
        const ImVec2 second{parent->Pos.x+parent->WindowPadding.x+4,
            parent->Pos.y+parent->WindowPadding.y+withSpecial*.5f};
        for(int i=0;i<40;++i)menuFrame(second,false,false);
        require(ImGui::GetCurrentContext()->OpenPopupStack.Size==2,"Missing scene-specific submenu");
        auto* submenu=ImGui::GetCurrentContext()->OpenPopupStack[1].Window;
        const ImVec2 diamond{submenu->Pos.x+submenu->WindowPadding.x+8,submenu->Pos.y+submenu->WindowPadding.y+ImGui::GetFontSize()*.5f};
        menuFrame(diamond,false,false);menuFrame(diamond,false,true);menuFrame(diamond,false,false);
        require(menuScene.objectCount()==1&&menuScene.selectedObject()&&
            menuScene.selectedObject()->specialType==museum::DiamondGeneratorType,"Special creation did not select a diamond generator");
        require(menuHistory.undo()&&menuScene.objectCount()==0&&menuHistory.redo()&&
            menuScene.objectCount()==1&&menuScene.objectAt(0)->specialRuntime,"Special creation undo/redo failed");
        require(menuHistory.undo(),"Failed to clear special object");
        menuScene.clearSpecialObjectTypes();
        parent=popup();
        require(parent->DC.CursorMaxPos.y-parent->DC.CursorStartPos.y<withSpecial-ImGui::GetFontSize()*.5f,
                "Empty registry still displays the special submenu");
        ImGui::ClosePopupToLevel(0,true);
    }
    {
        Fixture registry;
        for(const char* key:{"particles.fluid","particles.solid"}){
            ParticleGeneratorType type;type.id=key;type.name=key;
            type.create=[](Scene&,glm::vec3){return std::make_unique<Object>("Emitter");};
            registry.registerParticleGenerator(std::move(type));
            require(!registry.specialObjectType(key)&&registry.specialObjectTypes().empty(),"Particle leaked into scene types");
            bool rejected=false;
            try{registry.createSpecialObject(key);}catch(const std::invalid_argument&){rejected=true;}
            require(rejected,"Special factory accepted particle");
            auto& emitter=registry.createParticleGenerator(key,{0,0,0});
            emitter.specialData["sample"]=42;
            const auto current=codec.encode(EditorState::object(emitter,0,false));
            require(current.at("particleGenerator")==key&&!current.contains("specialType"),"Generator saved as scene object");
            auto previous=current;previous.erase("particleGenerator");previous["specialType"]=key;
            for(const auto& stored:{current,previous}){
                auto decoded=codec.decode<EditorState::ObjectData>(stored);
                require(decoded.particleGenerator==key&&decoded.specialType.empty()&&decoded.specialData.at("sample")==42,"Generator migration lost data");
            }
        }
        registry.registerSpecialObjectType(counterType());
        require(registry.specialObjectTypes().size()==1&&registry.particleGeneratorTypes().size()==2,"Scene type registration mixed with generator catalog");
    }
    ImGui::DestroyContext();std::cout<<"PASS "<<checks<<" special-object checks: scene isolation, arbitrary type/update/action, single-size spawning, randomized material parameters, inspector, copy, undo/redo, incremental save and legacy loading; no engine window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
