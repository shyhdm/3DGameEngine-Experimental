#include "Editor/SceneArchive.h"
#include "Editor/SceneDocumentTitle.h"
#include "Scripting/LuaScript.h"
#include "Editor/SceneDocumentFile.h"
#include "Editor/SceneDocumentSaveJob.h"
#include <thread>
#include "Imgui/ModeToolbar.h"
#include "Imgui/MaterialEditor.h"
#include "Editor/SelectionMaterials.h"
#include <imgui_internal.h>
#include <iostream>
using namespace engine;
static int count=0;
void require(bool v,const char* name){++count;if(!v)throw std::runtime_error(name);}
class Fixture final:public Scene{public:void render(float,int,int)override{} Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool)override{auto& o=createObject(std::string(name));o.meshRenderer=std::make_unique<MeshRenderer>();Transform t;t.position=position;t.scale=glm::vec3(size);o.setTransform(t);return &o;}};
class PhysicsFixture final:public Scene{public:PhysicsWorld world{false};~PhysicsFixture(){objects_.clear();}PhysicsWorld* editorPhysicsWorld()noexcept override{return &world;}void render(float,int,int)override{}};
int main()try{
    RenderSettingsLayers layer;
    layer.global.lighting().environmentStrength=.42f;layer.global.bloom.strength=.3f;
    const nlohmann::json special={{"terrainPomShadows",true},{"bloom",{{"strength",.8f}}}};
    layer.activate(special);require(layer.effective.terrainPomShadows&&!layer.global.terrainPomShadows,"scene POM override does not change global setting");
    require(layer.effective.bloom.strength==.8f&&layer.effective.lighting().environmentStrength==.42f,"sparse nested override inherits other global values");
    layer.effective.bloom.strength=.9f;layer.effective.lighting().environmentStrength=.72f;layer.commitEdits();
    require(layer.global.bloom.strength==.3f&&layer.overrides["bloom"]["strength"]==.9f,"editing overridden value stays scene-local");
    require(layer.global.lighting().environmentStrength==.72f,"editing inherited value updates global preference");
    const auto savedPatch=layer.overrides;layer.activate(nlohmann::json::object());
    require(!layer.effective.terrainPomShadows&&layer.effective.bloom.strength==.3f&&layer.effective.lighting().environmentStrength==.72f,"leaving special scene restores latest global settings");
    layer.effective.terrainPomShadows=true;layer.commitEdits();layer.activate({{"terrainPomShadows",false}});require(!layer.effective.terrainPomShadows&&layer.global.terrainPomShadows,"explicit false scene override supported");
    layer.activate(nlohmann::json::object());require(layer.effective.terrainPomShadows,"normal scene inherits global true instead of forced default false");
    layer.activate(savedPatch);require(layer.effective.bloom.strength==.9f,"returning to scene restores local edits");
    bool unknown=false;try{layer.activate({{"unknown",true}});}catch(...){unknown=true;}require(unknown,"unknown override rejected");
    bool wrongType=false;try{layer.activate({{"terrainPomShadows",1}});}catch(...){wrongType=true;}require(wrongType,"wrong override type rejected");
    RenderSettings roundtrip;RenderSettingsCodec::apply(roundtrip,RenderSettingsCodec::encode(layer.global));require(RenderSettingsCodec::encode(roundtrip)==RenderSettingsCodec::encode(layer.global),"all render settings including vectors roundtrip");
    SceneDocumentTitle title;
    require(title.update(L"Custom Engine",false)==L"Custom Engine","clean custom title preserved");
    require(title.update(L"Custom Engine",true)==L"Custom Engine*","dirty suffix has no space and uses ASCII star");
    require(title.update(L"Custom Engine*",true)==L"Custom Engine*","repeated title refresh does not duplicate suffix");
    require(title.update(L"Other title",true)==L"Other title*","external title change during dirty edit becomes new base");
    require(title.update(L"Other title*",false)==L"Other title","save removes only owned suffix");
    require(title.update(L"Original*",true)==L"Original**"&&title.update(L"Original**",false)==L"Original*","original title star preserved");
    title.update(L"Editing",true);require(title.update(L"External clean title",false)==L"External clean title","external title preserved when saving or unloading");
    const std::wstring longTitle(300,L'X');require(title.update(longTitle,true)==longTitle+L"*","long titles preserved");
    MaterialSettings material;material.id="instance.custom";material.name="自定义";material.roughness=.87f;material.metallic=.31f;material.opacity=.63f;material.clearcoat=.42f;material.iridescence=.19f;material.attenuationColor={.1f,.2f,.3f};material.texture=std::filesystem::u8path("Textures/测试.png");material.roughnessChannel=2;material.mappings[3].scale={2,3};material.mappings[3].rotation=.4f;
    material.tiling={3,7};
    auto image=std::make_shared<std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{0,1,254,255});material.images[0]=image;material.images[4]=image;auto animation=std::make_shared<TextureRotationAnimation>();animation->times={0,1};animation->values={0,2};material.mappings[0].animation=animation;
    SceneArchiveCodec encoder,decoder;const auto encoded=encoder.encode(material);auto restored=decoder.decode<MaterialSettings>(encoded);require(restored.id==material.id&&restored.name==material.name,"material names");require(restored.roughness==material.roughness&&restored.clearcoat==material.clearcoat,"material properties");require(restored.texture==material.texture,"UTF-8 texture path");require(restored.attenuationColor==material.attenuationColor,"color properties");require(restored.mappings[3]==material.mappings[3],"texture mapping");require(*restored.images[0]==*image&&restored.images[0]==restored.images[4],"resource bytes and sharing");require(restored.mappings[0].animation->times==animation->times,"mapping animation");
    require(restored.tiling==glm::vec2(3,7),"custom texture scale survives material archive");
    auto unscaled=material;unscaled.tiling={1,1};
    require(EditorState::material(unscaled)!=EditorState::material(material),"explicit scale marks document and undo state changed");
    Fixture scaleScene;auto& scaleA=scaleScene.createObject("A");scaleA.meshRenderer=std::make_unique<MeshRenderer>();auto& scaleB=scaleScene.createObject("B");scaleB.meshRenderer=std::make_unique<MeshRenderer>();
    scaleA.meshRenderer->material.tiling={2,3};scaleB.meshRenderer->material.tiling={5,7};
    std::vector<SelectionMaterials::Target> scaleTargets;
    for(auto* o:{&scaleA,&scaleB})scaleTargets.push_back({o,&o->meshRenderer->material,&o->meshRenderer->color,&o->meshRenderer->surface});
    MaterialSlot scaleBefore{scaleA.meshRenderer->material,glm::vec3(1),glm::vec2(.25f,32)},scaleAfter=scaleBefore;scaleAfter.material.id="material.checkerboard";scaleAfter.material.tiling={1,1};scaleAfter.material.roughness=.3f;scaleAfter.material.normalScale=1;scaleAfter.material.metallic=0;
    SelectionMaterials::apply(scaleTargets,scaleBefore,scaleAfter,true);
    require(scaleA.meshRenderer->material==scaleAfter.material&&scaleB.meshRenderer->material==scaleAfter.material,"preset selection resets texture scale and other properties together");
    scaleBefore=scaleAfter;scaleAfter.material.tiling={4,9};
    SelectionMaterials::apply(scaleTargets,scaleBefore,scaleAfter);
    require(scaleB.meshRenderer->material.tiling==glm::vec2(4,9),"multiselect texture-scale edit is applied");
    auto terrain=std::make_shared<TerrainData>(17);terrain->heights[16]=2.75f;terrain->colors[18]={.2f,.4f,.8f};TerrainData::SurfaceWeights weights{};weights[4]=1;terrain->surfaces[20]=weights;terrain->surfaceMask=16;const auto revision=terrain->heights.revision();SceneArchiveCodec terrainEncoder,terrainDecoder;const auto stored=terrainEncoder.encode(terrain);require(terrain->heights.revision()==revision,"save must not mutate terrain revisions");auto loaded=terrainDecoder.decode<std::shared_ptr<TerrainData>>(stored);require(loaded->resolution==17&&loaded->heights==terrain->heights,"terrain heights");require(loaded->colors==terrain->colors&&loaded->surfaces==terrain->surfaces,"terrain color and paint");
    auto model=std::make_shared<ModelData>();model->vertices.push_back({{1,2,3},{0,1,0},{.25f,.75f}});model->indices={0};auto anim=std::make_shared<AnimationData>();anim->nodes.emplace_back();anim->nodes[0].translation={3,4,5};model->animation=anim;SceneArchiveCodec modelEncoder,modelDecoder;auto modelCopy=modelDecoder.decode<std::shared_ptr<ModelData>>(modelEncoder.encode(model));require(modelCopy->vertices[0].position==model->vertices[0].position,"generated model geometry");require(modelCopy->animation->nodes[0].translation==glm::vec3(3,4,5),"skeletal animation");
    EditorState::ObjectData object;object.id=123;object.parentId=7;object.persistentId="instance:stable";object.name="Example";object.transform.position={4,5,6};object.camera.emplace();object.camera->farPlane=345;object.mesh.emplace();object.mesh->material=material;object.mesh->terrain=terrain;object.rigidBody.emplace();object.rigidBody->values.mass=4.5f;object.rigidBody->desc.generation.mode=CollisionMode::Decomposition;SceneArchiveCodec objectEncoder,objectDecoder;auto copy=objectDecoder.decode<EditorState::ObjectData>(objectEncoder.encode(object));require(copy.persistentId==object.persistentId&&copy.parentId==7,"instance ID and parent");require(copy.camera->farPlane==345&&copy.transform.position==glm::vec3(4,5,6),"camera and transform");require(copy.rigidBody->values.mass==4.5f&&copy.rigidBody->desc.generation.mode==CollisionMode::Decomposition,"physics settings");require(copy.mesh->terrain->heights[16]==2.75f,"object terrain resource");
    Fixture first;auto& camera=first.createObject("Camera");camera.camera=std::make_unique<SceneCamera>();first.setActiveCamera(camera.id());auto& original=first.createObject("Generated");original.meshRenderer=std::make_unique<MeshRenderer>();auto& removed=first.createObject("Deleted");const auto removedId=removed.id();SceneArchive::identify(first);
    const auto stable=original.persistentId;original.name="Edited";auto pose=original.transform();pose.position={8,9,10};original.setTransform(pose);original.meshRenderer->material.roughness=.82f;first.destroyObject(removedId);auto& added=first.createObject("Added");added.pointLight=std::make_unique<PointLight>();added.pointLight->intensity=24;
    const auto archive=SceneArchive::capture(first);Fixture second;auto& secondCamera=second.createObject("Camera");secondCamera.camera=std::make_unique<SceneCamera>();const auto cameraId=secondCamera.id();second.setActiveCamera(cameraId);second.createObject("Generated").meshRenderer=std::make_unique<MeshRenderer>();second.createObject("Deleted");SceneArchive::restore(second,archive);
    require(second.objectCount()==3,"saved object creation/deletion");Object* edited=nullptr;Object* loadedLight=nullptr;for(const auto& o:second.objects()){if(o->persistentId==stable)edited=o.get();if(o->name=="Added")loadedLight=o.get();}
    require(edited&&edited->name=="Edited"&&edited->transform().position==glm::vec3(8,9,10),"instance values after full scene restore");require(edited->meshRenderer->material.roughness==.82f,"material after full restore");require(loadedLight&&loadedLight->pointLight&&loadedLight->pointLight->intensity==24,"new instance component after full restore");require(second.camera()==second.findObject(cameraId)->camera.get(),"original Lua camera ID retained");
    const auto clean=SceneArchive::fingerprint(second);edited->name="Dirty";require(SceneArchive::fingerprint(second)!=clean,"edit changes document fingerprint");edited->name="Edited";require(SceneArchive::fingerprint(second)==clean,"undo to saved values clears fingerprint");
    {
        const auto entry=std::filesystem::current_path()/"data-only/Assets/Scripts/Scene/Plain/data/scene.json";
        const nlohmann::json definition={{"format","scene-definition"},{"version",1},{"sceneGroup","Standard"},{"construction",nlohmann::json::array({{{"call","spawn"},{"args",{"Cube",1,2,3,1,false}},{"result","box"}},{{"call","set_name"},{"args",nlohmann::json::array({{{"$object","box"}},"Data box"})}}})}};
        SceneDataFiles::write(entry,definition.dump());Fixture plain;LuaScript script(plain);require(script.load(entry),"data-only scene loads without Lua file");require(plain.objectCount()==1&&plain.objects()[0]->name=="Data box","data-only construction resolves stable references");
        const auto saved=SceneDocumentFile::save(entry,SceneDataFiles::read(entry),SceneArchive::capture(plain));const auto document=nlohmann::json::parse(saved);require(document.at("sceneGroup")=="Standard"&&!document.contains("construction"),"normal save materializes data-only scene into compact archive");
        require(!std::filesystem::exists(entry.parent_path().parent_path()/"main.lua"),"data-only save does not create a Lua stub");Fixture reread;LuaScript loaded(reread);require(loaded.load(entry)&&reread.objectCount()==1&&reread.objects()[0]->name=="Data box","data-only archived scene reloads without duplicate generation");
    }
    const auto path=std::filesystem::current_path()/"lua-fixture/Assets/Scripts/Scene/Example.lua";std::filesystem::create_directories(path.parent_path());
    const std::string source="local instance\nfunction on_start() local c=scene.create_camera('Camera'); scene.set_active_camera(c); instance=scene.spawn('Cube',0,1,0,1) end\nfunction on_update(dt) local f=assert(io.open(scene.data_file('source.r16'),'rb')); f:close(); assert(not pcall(scene.data_file,'../../escape')); scene.set_name(instance,'ScriptStillWorks') end\n";SceneDataFiles::write(path,source);
    SceneDataFiles::write(SceneDataFiles::folder(path)/"source.r16",std::string("source-height-data"));
    Fixture luaFirst;LuaScript lua(luaFirst);require(lua.load(path),"original Lua loads");Object* luaObject=nullptr;for(const auto& o:luaFirst.objects())if(o->meshRenderer)luaObject=o.get();require(luaObject!=nullptr,"Lua generates instance");luaFirst.setRenderOverrides({{"terrainPomShadows",true}});luaObject->name="SavedInstance";luaObject->meshRenderer->material.roughness=.93f;const auto luaData=SceneArchive::capture(luaFirst);SceneDocumentFile::save(path,source,luaData.dump());
    require(std::filesystem::exists(SceneDataFiles::folder(path)/"settings-overrides.json"),"scene override attachment saved separately");
    const auto settingsDocument=nlohmann::json::parse(SceneDataFiles::read(SceneDataFiles::folder(path)/"settings-overrides.json"));require(settingsDocument["render"].size()==1&&settingsDocument["render"]["terrainPomShadows"]==true,"attachment contains sparse override only");
    Fixture luaSecond;LuaScript reloaded(luaSecond);require(reloaded.load(path),"saved Lua and external instance data load");require(luaSecond.renderOverrides()==luaFirst.renderOverrides(),"Lua restores scene override attachment");Object* luaCopy=nullptr;for(const auto& o:luaSecond.objects())if(o->meshRenderer)luaCopy=o.get();require(luaCopy&&luaCopy->name=="SavedInstance"&&luaCopy->meshRenderer->material.roughness==.93f,"Lua instance overrides restored");reloaded.update(.1f);require(luaCopy->name=="ScriptStillWorks","original script local object reference survives restore");
    const auto renamed=path.parent_path()/"Renamed.lua";std::filesystem::rename(path,renamed);{SceneDataFiles::Move move(path,renamed);move.commit();}reloaded.relocate(renamed);reloaded.update(.1f);require(reloaded.error().empty(),"scene-local data_file follows scene rename and rejects escape");
    const auto terrainFolder=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"Assets/Scripts/Scene/Test/TerrainDemo/data";
    const auto manifest=nlohmann::json::parse(SceneDataFiles::read(terrainFolder/"terrain-world-main.json"));TerrainGenerator actualGenerator(manifest.at("generator"),terrainFolder);
    require(actualGenerator.resolution(manifest.at("tile_size"))==1025,"migrated TerrainDemo heightmap loads at original resolution");require(std::isfinite(actualGenerator.height(0,0)),"migrated R16 height samples are valid");
    const auto multiPath=path.parent_path()/"Multiple.lua";SceneDataFiles::write(multiPath,"function on_start() end\n");
    Fixture multi;auto& landA=multi.createObject("Same name");auto& landB=multi.createObject("Same name");
    landA.persistentId="terrain:a/b";landB.persistentId="terrain:a:b";
    for(auto* land:{&landA,&landB}){land->meshRenderer=std::make_unique<MeshRenderer>();land->meshRenderer->terrainEnabled=true;land->meshRenderer->terrain=std::make_shared<TerrainData>(17);}
    auto heightA=std::make_shared<TerrainData>(17),heightB=std::make_shared<TerrainData>(17);heightA->heights[0]=3.f;heightB->heights[0]=9.f;landA.meshRenderer->terrain=heightA;landB.meshRenderer->terrain=heightB;
    const auto multiFolder=SceneDataFiles::folder(multiPath);const auto multiSource=SceneDocumentFile::read(multiPath);
    const auto multiSaved=SceneDocumentFile::save(multiPath,multiSource,SceneArchive::capture(multi).dump());
    auto multiDoc=nlohmann::json::parse(SceneDataFiles::read(multiFolder/"scene.json"));
    const auto fileA=multiDoc["objects"][0]["terrainFile"].get<std::string>(),fileB=multiDoc["objects"][1]["terrainFile"].get<std::string>();
    require(fileA!=fileB,"distinct instance IDs produce distinct terrain files despite equal names and unsafe ID characters");
    require(std::filesystem::exists(multiFolder/fileA)&&std::filesystem::exists(multiFolder/fileB),"both terrain instance files saved");
    Fixture multiLoaded;SceneArchive::restore(multiLoaded,multiDoc,multiFolder);
    require(multiLoaded.objects()[0]->meshRenderer->terrain->heights[0]==3.f&&multiLoaded.objects()[1]->meshRenderer->terrain->heights[0]==9.f,"two independent terrain heights roundtrip");
    auto wrong=multiDoc;wrong["objects"][0]["terrainFile"]=fileB;bool mismatch=false;try{Fixture invalid;SceneArchive::restore(invalid,wrong,multiFolder);}catch(...){mismatch=true;}require(mismatch,"terrain file association mismatch rejected");
    wrong=multiDoc;wrong["objects"][0]["terrainFile"]="../../escape.json";bool escaped=false;try{Fixture invalid;SceneArchive::restore(invalid,wrong,multiFolder);}catch(...){escaped=true;}require(escaped,"terrain file path escape rejected");
    landA.name="Renamed ground";const auto resaved=SceneDocumentFile::save(multiPath,multiSaved,SceneArchive::capture(multi).dump());
    require(nlohmann::json::parse(SceneDataFiles::read(multiFolder/"scene.json"))["objects"][0]["terrainFile"]==fileA,"terrain object rename retains stable filename");
    multi.destroyObject(landB.id());SceneDocumentFile::save(multiPath,resaved,SceneArchive::capture(multi).dump());
    require(std::filesystem::exists(multiFolder/fileA)&&!std::filesystem::exists(multiFolder/fileB),"resave removes only deleted terrain generated files");
    for(const auto& entry:std::filesystem::directory_iterator(multiFolder))require(!entry.is_directory(),"multiple terrain files remain flat");
    const auto movedPath=multiPath.parent_path()/"MultipleRenamed.lua";std::filesystem::rename(multiPath,movedPath);{SceneDataFiles::Move move(multiPath,movedPath);move.commit();}
    Fixture movedTerrain;const auto movedFolder=SceneDataFiles::folder(movedPath);SceneArchive::restore(movedTerrain,nlohmann::json::parse(SceneDataFiles::read(movedFolder/"scene.json")),movedFolder);
    require(movedTerrain.objects()[0]->meshRenderer->terrain->heights[0]==3.f,"scene rename retains terrain file associations");
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1440,900};io.DeltaTime=1.f/60.f;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    ModeToolbarState toolbarState;bool toolbarDirty=false;
    const auto frame=[&](EditorMode mode,ImVec2 mouse,bool down){io.AddMousePosEvent(mouse.x,mouse.y);io.AddMouseButtonEvent(0,down);ImGui::NewFrame();auto action=drawModeToolbar(mode,toolbarDirty,toolbarState);ImGui::Render();return action;};
    frame(EditorMode::Test,{-100,-100},false);auto* toolbar=ImGui::FindWindowByName("##ModeToolbar");require(toolbar&&toolbar->Size.x==160&&toolbar->Size.y==40,"toolbar size and default test layout");const auto origin=toolbar->Pos;
    const auto click=[&](EditorMode mode,ImVec2 point){frame(mode,point,false);frame(mode,point,true);return frame(mode,point,false);};
    require(click(EditorMode::Test,{origin.x+21,origin.y+20}).mode==0,"edit button action");require(click(EditorMode::Test,{origin.x+60,origin.y+20}).mode==1,"test button action");require(click(EditorMode::Test,{origin.x+99,origin.y+20}).mode==-1,"play button remains inactive");require(click(EditorMode::Test,{origin.x+138,origin.y+20}).mode==-1,"director button remains inactive");
    const auto settle=[&](EditorMode mode){for(int i=0;i<20;++i)frame(mode,{-100,-100},false);};
    settle(EditorMode::Edit);require(toolbar->Size.x==160&&toolbar->Pos.x==origin.x,"clean edit hides save button");
    toolbarDirty=true;frame(EditorMode::Edit,{-100,-100},false);
    require(toolbar->Size.x>160&&toolbar->Size.x<199,"dirty scene animates save outward over multiple frames");
    require(std::abs(toolbar->Pos.x+toolbar->Size.x-160-origin.x)<.01f,"mode anchor fixed during save animation");
    settle(EditorMode::Edit);require(toolbar->Size.x==199,"square save fully extended layout");
    require(toolbar->Pos.x+39==origin.x&&toolbar->Pos.y==origin.y,"save extends left without moving mode buttons");
    require(click(EditorMode::Edit,{origin.x+21,origin.y+20}).mode==0,"edit icon retains original hit region");
    require(click(EditorMode::Edit,{origin.x+60,origin.y+20}).mode==1,"test icon retains original hit region");
    require(click(EditorMode::Edit,{toolbar->Pos.x+20,toolbar->Pos.y+20}).save,"square save button action");
    require(click(EditorMode::Edit,{toolbar->Pos.x+37,toolbar->Pos.y+34}).save,"save button covers same 35 by 32 size as mode buttons");
    toolbarDirty=false;frame(EditorMode::Edit,{-100,-100},false);
    require(toolbar->Size.x>160&&toolbar->Size.x<199,"successful save animates inward over multiple frames");
    require(!click(EditorMode::Edit,{origin.x-16,origin.y+20}).save,"retracting clean save cannot be activated");
    settle(EditorMode::Edit);require(toolbar->Size.x==160&&toolbarState.saveProgress==0,"successful save fully retracts");
    toolbarDirty=true;settle(EditorMode::Edit);require(toolbarState.saveProgress==1,"new edit extends save again");
    frame(EditorMode::Edit,{-100,-100},false);require(click(EditorMode::Edit,{toolbar->Pos.x+20,toolbar->Pos.y+20}).save,"dirty save remains available until successful save");
    toolbarDirty=false;settle(EditorMode::Test);require(toolbar->Pos.x==origin.x&&toolbar->Pos.y==origin.y,"leaving edit retains toolbar anchor");
    for(int i=0;i<20;++i){ImGui::NewFrame();drawModeToolbar(EditorMode::Edit,false,toolbarState,true);ImGui::Render();}
    require(toolbarState.saveProgress==1,"save button remains visible during background save even without new edits");
    ImGui::NewFrame();const auto busyAction=drawModeToolbar(EditorMode::Edit,true,toolbarState,true);ImGui::Render();require(!busyAction.save,"pending save cannot enqueue a duplicate toolbar write");
    ImGui::DestroyContext();
    PhysicsFixture physicsFirst;auto& rigid=physicsFirst.createObject("Rigid");RigidBodyDesc desc;desc.position={2,3,4};desc.size={1,2,3};desc.staticFriction=.71f;desc.dynamicFriction=.52f;desc.restitution=.34f;rigid.body=std::make_unique<RigidBody>(physicsFirst.world,desc);rigid.body->SetMass(6.25f);rigid.body->SetDamping(.12f,.23f);rigid.body->SetVelocity({1,2,3});rigid.body->SetAngularVelocity({.1f,.2f,.3f});
    auto& ground=physicsFirst.createObject("Ground");RigidBodyDesc groundDesc;groundDesc.isStatic=true;groundDesc.size={8,1,8};ground.body=std::make_unique<RigidBody>(physicsFirst.world,groundDesc);ground.meshRenderer=std::make_unique<MeshRenderer>();ground.meshRenderer->groundSlab=true;ground.setTerrain(terrain,true);SceneArchive::identify(physicsFirst);const auto physicsData=SceneArchive::capture(physicsFirst);PhysicsFixture physicsSecond;SceneArchive::restore(physicsSecond,physicsData);Object* savedRigid=nullptr;Object* savedGround=nullptr;for(const auto& o:physicsSecond.objects()){if(o->name=="Rigid")savedRigid=o.get();if(o->name=="Ground")savedGround=o.get();}
    require(savedRigid&&savedRigid->body,"real rigid body restored");const auto properties=savedRigid->body->GetProperties();require(properties.position==glm::vec3(2,3,4)&&properties.scale==glm::vec3(1,2,3),"real physics pose and scale restored");require(std::abs(properties.mass-6.25f)<.001f&&properties.staticFriction==.71f&&properties.dynamicFriction==.52f&&properties.restitution==.34f,"real physics mass and material restored");require(properties.velocity==glm::vec3(1,2,3)&&properties.angularVelocity==glm::vec3(.1f,.2f,.3f),"real physics velocities restored");require(properties.linearDamping==.12f&&properties.angularDamping==.23f,"real physics damping restored");require(savedGround&&savedGround->meshRenderer->terrainEnabled&&savedGround->meshRenderer->terrain->heights[16]==2.75f&&savedGround->body->GetProperties().isStatic,"real terrain collision and heights restored");
    PhysicsFixture moving;moving.setEditing(true);moving.setDebugOptions(false,false);
    auto& falling=moving.createObject("Falling");RigidBodyDesc fallingDesc;fallingDesc.position={0,8,0};fallingDesc.size={1,1,1};falling.body=std::make_unique<RigidBody>(moving.world,fallingDesc);
    moving.world.Update(.05f);const auto atSave=falling.body->GetProperties();require(atSave.position.y<8&&atSave.velocity.y<0,"unpaused edit scene simulates falling rigid body");
    const auto runningPath=path.parent_path()/"Running.lua";const std::string runningSource="function on_start() end\n";SceneDataFiles::write(runningPath,runningSource);
    const auto runningFingerprint=SceneArchive::fingerprint(moving);SceneDocumentFile::save(runningPath,runningSource,SceneArchive::capture(moving).dump());
    require(!moving.paused()&&moving.editing(),"saving running edit scene does not force pause or change mode");
    moving.world.Update(.05f);require(falling.body->GetProperties().position.y<atSave.position.y,"simulation continues after save");require(SceneArchive::fingerprint(moving)!=runningFingerprint,"post-save simulation creates new unsaved state");
    PhysicsFixture runningCopy;const auto runningFolder=SceneDataFiles::folder(runningPath);SceneArchive::restore(runningCopy,nlohmann::json::parse(SceneDataFiles::read(runningFolder/"scene.json")),runningFolder);
    auto* restoredFalling=runningCopy.objects()[0].get();const auto restoredAtSave=restoredFalling->body->GetProperties();
    require(glm::length(restoredAtSave.position-atSave.position)<.00001f,"running scene restores exact saved live rigid pose instead of original spawn pose");
    require(glm::length(restoredAtSave.velocity-atSave.velocity)<.00001f,"running scene restores saved live velocity");

    // Large terrains retain authored data while unchanged instances bypass encoding.
    Fixture huge;auto& worldRoot=huge.createObject("Ground");worldRoot.meshRenderer=std::make_unique<MeshRenderer>();
    auto definition=std::make_shared<TerrainDefinition>();definition->seed=std::make_shared<TerrainData>(17);
    Transform rootTransform;rootTransform.position={640,0,640};worldRoot.setTransform(rootTransform);
    worldRoot.meshRenderer->terrainDefinition=definition;worldRoot.meshRenderer->terrain=definition->seed;
    worldRoot.meshRenderer->terrainEnabled=true;worldRoot.meshRenderer->terrainOwner=worldRoot.id();worldRoot.meshRenderer->terrainDimensions={33280,33280};
    std::vector<Object*> tiles;
    for(int z=-13;z<=13;++z)for(int x=-13;x<=13;++x){
        auto& tile=huge.createObject("Terrain "+std::to_string(x)+", "+std::to_string(z));tile.meshRenderer=std::make_unique<MeshRenderer>();
        auto& mesh=*tile.meshRenderer;mesh.terrainEnabled=true;mesh.terrainOwner=worldRoot.id();mesh.terrain=definition->generate(x,z,17);
        Transform transform;transform.position={(x+.5f)*1280,0,(z+.5f)*1280};transform.scale={1280,1,1280};tile.setTransform(transform);tiles.push_back(&tile);
    }
    SceneArchive::CaptureCache cache;
    auto full=SceneArchive::capture(huge,&cache);require(cache.rebuilt==730,"first save captures all logical instances");
    auto unchanged=SceneArchive::capture(huge,&cache);require(cache.rebuilt==0&&full==unchanged,"unchanged save reuses every encoded instance");
    auto editedData=std::make_shared<TerrainData>(*tiles[400]->meshRenderer->terrain);editedData->heights[0]=7.5f;editedData->surfaces[3][2]=.75f;editedData->surfaceMask=4;tiles[400]->meshRenderer->terrain=editedData;tiles[400]->meshRenderer->material.roughness=.87f;
    auto incremental=SceneArchive::capture(huge,&cache);require(cache.rebuilt==1,"editing one terrain tile only reencodes that tile");
    int recipes=0;for(const auto& r:incremental["resources"])recipes+=r.contains("generatedTerrain");require(recipes==728,"only unmodified generated terrain uses recipes");
    const auto largePath=path.parent_path()/"LargeTerrain.lua";SceneDataFiles::write(largePath,"function on_start() end\n");
    const auto beginSave=std::chrono::steady_clock::now();auto largeSource=SceneDocumentFile::save(largePath,SceneDataFiles::read(largePath),incremental);
    const auto duration=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-beginSave).count();
    const auto largeFolder=SceneDataFiles::folder(largePath);std::size_t fileCount=0,totalBytes=0;for(const auto& entry:std::filesystem::directory_iterator(largeFolder)){++fileCount;totalBytes+=entry.file_size();}
    require(fileCount<=4,"large generated world uses bounded scene and terrain files");
    auto compact=nlohmann::json::parse(SceneDataFiles::read(largeFolder/"scene.json"));require(compact["version"]==2&&compact["objects"].size()==1,"managed tiles live in their owning terrain attachment");
    Fixture hugeLoaded;SceneArchive::restore(hugeLoaded,compact,largeFolder);require(hugeLoaded.objectCount()==730,"all managed tiles restored");
    const auto& loadedEdit=*hugeLoaded.objects()[401]->meshRenderer;
    require(loadedEdit.terrain->heights[0]==7.5f&&loadedEdit.terrain->surfaces[3][2]==.75f&&loadedEdit.material.roughness==.87f,"edited height, layer weights and independent material survive incremental save");
    require(hugeLoaded.objects()[1]->meshRenderer->terrain->isGenerated(),"untouched tile regenerates from definition");
    auto repeat=SceneArchive::capture(huge,&cache);require(cache.rebuilt==0,"repeat after edited save reuses all objects");
    const auto sceneTime=std::filesystem::last_write_time(largeFolder/"scene.json");const auto terrainName=compact["objects"][0]["terrainFile"].get<std::string>();const auto terrainTime=std::filesystem::last_write_time(largeFolder/terrainName);
    SceneDocumentFile::save(largePath,largeSource,std::move(repeat));require(std::filesystem::last_write_time(largeFolder/"scene.json")==sceneTime&&std::filesystem::last_write_time(largeFolder/terrainName)==terrainTime,"unchanged save does not publish scene or terrain data");
    editedData->heights[0]=11.f;auto inPlace=SceneArchive::capture(huge,&cache);require(cache.rebuilt==1,"in-place terrain revision invalidates object cache");Fixture inPlaceCopy;SceneArchive::restore(inPlaceCopy,inPlace);require(inPlaceCopy.objects()[401]->meshRenderer->terrain->heights[0]==11.f,"in-place edits invalidate resource cache too");
    tiles[400]->meshRenderer->terrain=definition->generate(9,1,17);tiles[400]->meshRenderer->material.roughness=.30f;
    auto reverted=SceneArchive::capture(huge,&cache);require(cache.rebuilt==1,"restoring original tile parameters reencodes one instance");Fixture revertedCopy;SceneArchive::restore(revertedCopy,reverted);require(revertedCopy.objectCount()==730,"reselecting a pruned material or terrain resource remains loadable");
    std::cout<<"Large terrain: 729 tiles, "<<fileCount<<" files, "<<totalBytes<<" bytes, first publish "<<duration<<" ms; unchanged/one-tile encodes 0/1\n";

    const auto prepareBegin=std::chrono::steady_clock::now();auto prepared=SceneArchive::prepare(huge,cache);const auto prepareMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-prepareBegin).count();
    SceneDocumentSaveJob job;job.start([snapshot=std::move(prepared),&cache,largePath,largeSource,largeFolder]()mutable{
        auto data=SceneArchive::encodePrepared(std::move(snapshot),cache);SceneDocumentSaveJob::Result result;result.source=SceneDocumentFile::save(largePath,largeSource,std::move(data));result.data=SceneDataFiles::read(largeFolder/"scene.json");return result;
    });
    tiles[399]->name="Edited while save is running";
    std::optional<SceneDocumentSaveJob::Result> backgroundResult;
    for(int spin=0;spin<10000&&!backgroundResult;++spin){backgroundResult=job.finish();if(!backgroundResult)std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    require(backgroundResult.has_value()&&!job.active(),"background save completes and releases pending state");
    Fixture backgroundLoaded;SceneArchive::restore(backgroundLoaded,nlohmann::json::parse(backgroundResult->data),largeFolder);
    require(backgroundLoaded.objects()[400]->name!="Edited while save is running","background save uses captured state while later edits remain unsaved");
    job.start([]()->SceneDocumentSaveJob::Result{throw std::runtime_error("fixture save failure");});bool failed=false;try{job.finish(true);}catch(...){failed=true;}require(failed&&!job.active(),"background write failure is surfaced and permits retry");
    std::cout<<"Large terrain main-thread snapshot: "<<prepareMs<<" ms; encoding and disk publish run on worker\n";
    Fixture curved;auto& curvedRoot=curved.createObject("Curved root");curvedRoot.meshRenderer=std::make_unique<MeshRenderer>();auto curvedDefinition=std::make_shared<TerrainDefinition>();
    curvedDefinition->generator=std::make_shared<TerrainGenerator>(nlohmann::json{{"type","rolling_hills"},{"seed",7921},{"sample_spacing",1.25},{"layers",nlohmann::json::array({{{"wavelength",60},{"amplitude",5}}})}},std::filesystem::path{});
    curvedRoot.meshRenderer->terrainDefinition=curvedDefinition;curvedRoot.meshRenderer->terrainOwner=curvedRoot.id();curvedRoot.meshRenderer->terrainEnabled=true;
    Transform curvePose;curvePose.position={91,2,-43};curvePose.rotationDegrees={0,37,0};curvedRoot.setTransform(curvePose);
    for(auto coordinate:{glm::ivec2(-3,7),glm::ivec2(0,0),glm::ivec2(5,-2)}){
        auto& tile=curved.createObject("Curve tile");tile.meshRenderer=std::make_unique<MeshRenderer>();tile.meshRenderer->terrainOwner=curvedRoot.id();tile.meshRenderer->terrainEnabled=true;tile.meshRenderer->terrain=curvedDefinition->generate(coordinate.x,coordinate.y,65);
        const auto matrix=curvedRoot.matrix()*glm::translate(glm::mat4(1),glm::vec3((coordinate.x+.5f-curvedDefinition->center.x)*1280,0,(coordinate.y+.5f-curvedDefinition->center.y)*1280))*glm::scale(glm::mat4(1),glm::vec3(1280,1,1280));tile.setTransform(Object::fromMatrix(matrix));
    }
    SceneArchive::CaptureCache curveCache;auto curveData=SceneArchive::capture(curved,&curveCache);Fixture curveCopy;SceneArchive::restore(curveCopy,curveData);
    for(std::size_t i=1;i<curved.objectCount();++i)for(int sample:{0,32,4224})require(std::abs(curveCopy.objects()[i]->meshRenderer->terrain->heights[sample]-curved.objects()[i]->meshRenderer->terrain->heights[sample])<.0001f,"generated recipe preserves nonflat coordinates under translated rotated root");


    Fixture demo;auto& demoRoot=demo.createObject("TerrainDemo");demoRoot.meshRenderer=std::make_unique<MeshRenderer>();auto demoDefinition=std::make_shared<TerrainDefinition>();demoDefinition->generator=std::make_shared<TerrainGenerator>(manifest.at("generator"),terrainFolder);demoDefinition->center={0,0};demoRoot.meshRenderer->terrainDefinition=demoDefinition;demoRoot.meshRenderer->terrainOwner=demoRoot.id();demoRoot.meshRenderer->terrainEnabled=true;
    for(auto coordinate:{glm::ivec2(-13,-13),glm::ivec2(0,0),glm::ivec2(12,12)}){auto& tile=demo.createObject("Heightmap tile");tile.meshRenderer=std::make_unique<MeshRenderer>();tile.meshRenderer->terrainEnabled=true;tile.meshRenderer->terrainOwner=demoRoot.id();tile.meshRenderer->terrain=demoDefinition->generate(coordinate.x,coordinate.y,65);Transform pose;pose.position={(coordinate.x+.5f)*1280,0,(coordinate.y+.5f)*1280};pose.scale={1280,1,1280};tile.setTransform(pose);}
    SceneArchive::CaptureCache demoCache;const auto demoData=SceneArchive::capture(demo,&demoCache);int heightmapSources=0;for(const auto& resource:demoData.at("resources"))heightmapSources+=resource.contains("assetGenerator");require(heightmapSources==1,"TerrainDemo references one R16 source instead of embedding all float heights");require(demoData.dump().size()<100000,"heightmap recipe archive size is independent of R16 sample count");
    Fixture demoCopy;SceneArchive::restore(demoCopy,demoData,terrainFolder);for(std::size_t i=1;i<demo.objectCount();++i)for(int sample:{0,32,4224})require(std::abs(demoCopy.objects()[i]->meshRenderer->terrain->heights[sample]-demo.objects()[i]->meshRenderer->terrain->heights[sample])<.0001f,"TerrainDemo source heightmap and detailed noise regenerate correctly");
    auto escapedSource=demoData;for(auto& resource:escapedSource["resources"])if(resource.contains("assetGenerator"))resource["assetGenerator"]["file"]="../../outside.r16";bool sourceEscape=false;try{Fixture invalid;SceneArchive::restore(invalid,escapedSource,terrainFolder);}catch(...){sourceEscape=true;}require(sourceEscape,"terrain source path escape rejected");

    // Read the user's legacy archive only; publish and load a separate fixture.
    if(const auto* input=_wgetenv(L"ENGINE_SCENE_SAVE_FIXTURE")){
        const auto legacyFile=std::filesystem::path(input);const auto realAssets=SceneDataFiles::assets(legacyFile);Prefab::ensureLoaded(realAssets/"Scripts/Config/Prefabs.lua",realAssets);PhysicsFixture legacy;const auto old=nlohmann::json::parse(SceneDataFiles::read(legacyFile));SceneArchive::restore(legacy,old,legacyFile.parent_path());
        SceneArchive::CaptureCache actualCache;const auto begin=std::chrono::steady_clock::now();auto converted=SceneArchive::capture(legacy,&actualCache);
        const auto actualPath=path.parent_path()/"LegacyMigration.lua";SceneDataFiles::write(actualPath,"function on_start() end\n");auto actualSource=SceneDocumentFile::save(actualPath,SceneDataFiles::read(actualPath),converted);
        const auto actualFolder=SceneDataFiles::folder(actualPath);PhysicsFixture actual;SceneArchive::restore(actual,nlohmann::json::parse(SceneDataFiles::read(actualFolder/"scene.json")),actualFolder);
        require(actual.objectCount()==legacy.objectCount(),"real legacy scene retains every instance");
        for(std::size_t i=0;i<actual.objectCount();++i){const auto& a=*actual.objects()[i];const auto& b=*legacy.objects()[i];require(a.name==b.name&&a.persistentId==b.persistentId,"real scene instance identities preserved");require(glm::length(a.transform().position-b.transform().position)<.0001f&&glm::length(a.transform().scale-b.transform().scale)<.0001f&&glm::length(a.transform().rotationDegrees-b.transform().rotationDegrees)<.001f,"real scene transforms preserved");if(a.meshRenderer){require(a.meshRenderer->material==b.meshRenderer->material,"real scene materials preserved");if(a.meshRenderer->terrain&&!b.meshRenderer->terrain->isGenerated())require(a.meshRenderer->terrain->heights==b.meshRenderer->terrain->heights&&a.meshRenderer->terrain->surfaces==b.meshRenderer->terrain->surfaces,"real authored terrain samples preserved");}}
        std::size_t actualFiles=0,actualBytes=0;for(const auto& entry:std::filesystem::directory_iterator(actualFolder)){++actualFiles;actualBytes+=entry.file_size();}
        const auto nextBegin=std::chrono::steady_clock::now();auto actualPrepared=SceneArchive::prepare(legacy,actualCache);const auto actualSnapshotMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-nextBegin).count();auto next=SceneArchive::encodePrepared(std::move(actualPrepared),actualCache);SceneDocumentFile::save(actualPath,actualSource,std::move(next));
        std::cout<<"Real legacy copy: "<<legacy.objectCount()<<" objects, "<<actualFiles<<" files, "<<actualBytes<<" bytes; main-thread snapshot "<<actualSnapshotMs<<" ms; unchanged capture+save "<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-nextBegin).count()<<" ms\n";
    }

    std::cout<<"Scene codec: "<<count<<" checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
