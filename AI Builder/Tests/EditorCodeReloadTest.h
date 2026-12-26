#define WinMain EngineHostTestUnusedEntry
#include "Core/EngineHost.h"
#undef WinMain
#include "Scene/Scene.h"
#include "Core/EditorPresentation.h"
#include "Imgui/RenderConfigBridge.h"
#include <imgui_internal.h>
#include <imgui.h>
#include <limits>
#include <iostream>
#include <thread>
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
struct TestScene:engine::Scene {void render(float,int,int)override{}};
int main(int argc,char** argv)try{
 require(argc==4,"Expected runtime directory and test directory");
 const fs::path source=argv[1],test=argv[2];fs::create_directories(test);
 fs::copy_file(source/"EditorCode.dll",test/"EditorCode.dll",fs::copy_options::overwrite_existing);
 Host host;host.root=ENGINE_SOURCE_DIR;
 const auto stamp=fs::file_time_type::clock::now();
 host.files={{host.root/"src/EditorCode/Parameters.h",stamp}};
 auto changed=host.files;changed.begin()->second+=std::chrono::seconds(1);host.changedFiles(changed);require(!host.engineDirty,"Editor change requested full reload");
 changed[host.root/"src/Core/EditorCodeApi.h"]=stamp;host.changedFiles(changed);require(host.engineDirty,"ABI edit did not request full reload");
 host.engineDirty=false;host.files={{host.root/"src/EditorCode/Removed.cpp",stamp}};host.changedFiles({});require(!host.engineDirty,"Editor deletion requested full reload");
 host.files={{host.root/"src/Rendering/Removed.h",stamp}};host.changedFiles({});require(host.engineDirty,"Engine deletion was missed");

 host.hostDirty=false;host.engineDirty=false;host.files={};
 host.changedFiles({{host.root/"src/Core/EngineHost.h",stamp}});
 require(host.hostDirty&&host.engineDirty,"Host source did not request a staged launcher build");
 host.hostDirty=false;host.engineDirty=false;
 host.changedFiles({{host.root/"src/EditorCode/Presentation/TerrainPanel.inl",stamp}});
 require(!host.hostDirty&&!host.engineDirty,"Presentation table triggered engine rebuild");
 host.changedFiles({{host.root/"src/Rendering/SceneRenderer.h",stamp}});
 require(!host.hostDirty&&host.engineDirty,"Rendering implementation incorrectly requires launcher restart");
 host.engineDirty=false;host.hostDirty=false;host.files={};
 host.changedFiles({{host.root/"src/Imgui/RenderConfig.h",stamp}});
 require(!host.engineDirty&&!host.hostDirty,"Render panel layout edit requested engine reload");
 host.files={};host.changedFiles({{host.root/"src/Core/EditorRenderPanelApi.h",stamp}});
 require(host.engineDirty,"Panel ABI edit was not treated as an engine change");
 engine::PhysicsWorld world(false);TestScene scene;
 auto& camera=scene.createObject("Camera");camera.camera=std::make_unique<engine::SceneCamera>();camera.camera->position={5,6,7};camera.camera->yaw=31;
 engine::RigidBodyDesc desc;desc.position={1,10,2};desc.primitiveCollision=true;
 auto& object=scene.addObject(std::make_unique<engine::Object>(world,desc,engine::ModelType::Box,glm::vec3{1},"Added object"));object.body->SetVelocity({3,0,1});world.Update(1.f/60);
 const auto id=object.id(),cameraId=camera.id();const auto* actor=object.body->GetActor();const auto pose=object.body->GetProperties();const auto count=scene.objectCount();
 const DWORD callerErrorMode=GetThreadErrorMode();
 EditorCodeModule module;module.load(test);
 require(GetThreadErrorMode()==callerErrorMode,"Successful load changed caller error mode");
 auto field=[&]{EditorField f{"视野（度）",{},0,0,0,.6f};module.configure(&f);return f;};
 require(field().maximum==120,"Editor parameters were not loaded");

 engine::EditorCode::owner=&module;
 engine::EditorCode::configure=[](void* owner,EditorField* value){static_cast<EditorCodeModule*>(owner)->configure(value);};
 require(engine::EditorPresentation::number<float>("presentation/TerrainPanel/DragFloat/笔刷半径（米）/maximum/1",-1)==10000,"Terrain rules missing");
 require(engine::EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/maximum/1",-1)==1,"Material rules missing");
 require(engine::EditorPresentation::number<float>("presentation/PhysicsConfig/DragFloat/速度/maximum/1",-1)==100,"Physics launch rules missing");
 require(engine::EditorPresentation::text("presentation/SettingsPanel/text/Setting###Settings","missing")=="Setting###Settings","Settings title missing");
 // Identity and malformed-value checks do not require a graphics driver.
 auto* ui=ImGui::CreateContext();
 engine::EditorCode::configure=[](void*,EditorField* value){std::snprintf(value->label,sizeof(value->label),"%s","Changed name");value->minimum=std::numeric_limits<float>::quiet_NaN();};

 ImGui::GetIO().IniFilename=nullptr;ImGui::GetIO().DisplaySize={320,240};ImGui::GetIO().DeltaTime=1.f/60;
 unsigned char* pixels;int atlasWidth,atlasHeight;ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels,&atlasWidth,&atlasHeight);
 ImGui::NewFrame();ImGui::Begin("Test");
 ImGui::PushID("IdentityRegression");
 require(ImGui::GetID("Original")==ImGui::GetID(engine::EditorPresentation::label("test","Original").c_str()),"Renaming changed widget ID");
 require(ImGui::GetID("Setting###Settings")==ImGui::GetID(engine::EditorPresentation::label("test","Setting###Settings").c_str()),"Renaming changed window ID");
 ImGui::PopID();ImGui::End();ImGui::EndFrame();ImGui::DestroyContext(ui);
 require(engine::EditorPresentation::number<float>("invalid",12.f)==12,"Nonfinite presentation setting escaped validation");
 engine::EditorCode::configure=[](void*,EditorField* value){value->minimum=.5f;};
 require(engine::EditorPresentation::number<int>("invalid",12)==12,"Fractional integer setting escaped validation");
 engine::EditorCode::configure=[](void* owner,EditorField* value){static_cast<EditorCodeModule*>(owner)->configure(value);};
 struct Calls {std::vector<std::string> keys;};Calls calls;
 require(module.draw("camera",&calls,[](void* value,const char* key){static_cast<Calls*>(value)->keys.emplace_back(key);return true;}),"Camera layout missing");
 require(calls.keys.size()==10&&calls.keys[4]=="sceneCamera"&&calls.keys[0]=="type"&&calls.keys.back()=="far","Camera panel dispatch differs");

 calls.keys.clear();
 require(module.draw("settings",&calls,[](void* value,const char* key){static_cast<Calls*>(value)->keys.emplace_back(key);return true;}),"Settings dispatch missing");
 require(calls.keys==std::vector<std::string>{"editor","render","physics","world"},"Settings sections changed default order");
 // Draw the actual hot-loaded panel against a runtime-owned ImGui context.
 // Both copies of ImGui must use the same allocator and current context.
 engine::EditorCode::draw=[](void* owner,const char* name,void* data,EditorPanelAction action){const bool result=static_cast<EditorCodeModule*>(owner)->draw(name,data,action);require(result,"Hot-loaded render panel entry was not handled");return result;};
 auto* panelUi=ImGui::CreateContext();
 ImGui::GetIO().IniFilename=nullptr;ImGui::GetIO().DisplaySize={960,900};ImGui::GetIO().DeltaTime=1.f/60;
 ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels,&atlasWidth,&atlasHeight);
 engine::RenderSettings renderSettings;renderSettings.antiAliasing.mode=engine::AntiAliasingMode::TAA;renderSettings.antiAliasing.historyWeight=.83f;renderSettings.directionalShadows.distance=1234.f;renderSettings.directionalShadows.cascaded=true;renderSettings.screenSpaceGI.radius=7.3f;renderSettings.screenSpaceGI.quality=2;renderSettings.rayTracing=true;renderSettings.rayParameters.radianceCascades=true;renderSettings.rayParameters.sceneRadius=537;
 ImGuiID tabsId=0;
 auto drawActualPanels=[&](const char* desired=nullptr){
     engine::EditorCode::owner=&module;
     ImGui::NewFrame();ImGui::SetNextWindowSize({800,850});ImGui::Begin("Panel reload test");
     ImGui::PushID("RenderConfig");tabsId=ImGui::GetID("ConfigurationTabs");ImGui::PopID();
     if(desired)if(auto* tabs=ImGui::GetCurrentContext()->TabBars.GetByKey(tabsId))for(auto& tab:tabs->Tabs)if(std::strcmp(ImGui::TabBarGetTabName(tabs,&tab),desired)==0)tabs->NextSelectedTabId=tab.ID;
     ImGui::SetNextItemOpen(true,ImGuiCond_Always);engine::RenderConfig::draw(renderSettings,1.f,true);
     ImGui::End();ImGui::Render();
     require(ImGui::GetDrawData()->TotalVtxCount>0,"Module panel produced no UI geometry");
 };
 drawActualPanels();
 auto* panelWindow=ImGui::FindWindowByName("Panel reload test");require(panelWindow,"Panel window missing");
 auto* tabs=ImGui::GetCurrentContext()->TabBars.GetByKey(tabsId);require(tabs&&tabs->Tabs.Size==3,"Unified render configuration does not have three tabs");
 for(const char* label:{"渲染","光照","图形"}){drawActualPanels(label);drawActualPanels(label);tabs=ImGui::GetCurrentContext()->TabBars.GetByKey(tabsId);auto* tab=ImGui::TabBarFindTabByID(tabs,tabs->SelectedTabId);require(tab&&std::strcmp(ImGui::TabBarGetTabName(tabs,tab),label)==0,"Configuration tab cannot be selected");}
 const auto selectedTab=tabs->SelectedTabId;
 const auto panelId=panelWindow->ID;
 const auto frameCount=ImGui::GetFrameCount();
 module.load(test); // unload the code that just drew widgets, at a frame boundary
 drawActualPanels();
 require(ImGui::GetCurrentContext()==panelUi&&ImGui::GetFrameCount()==frameCount+1,"Panel reload replaced runtime ImGui context");
 require(ImGui::GetCurrentContext()->TabBars.GetByKey(tabsId)->SelectedTabId==selectedTab,"Panel reload lost selected graphics tab");
 require(ImGui::FindWindowByName("Panel reload test")->ID==panelId,"Panel reload lost window identity");
 require(renderSettings.rayParameters.sceneRadius==537&&renderSettings.rayTracing,"Panel reload reset settings");
 require(renderSettings.directionalShadows.cascaded&&renderSettings.directionalShadows.distance==1234.f,"Panel reload reset cascaded shadows");
 require(renderSettings.antiAliasing.mode==engine::AntiAliasingMode::TAA&&renderSettings.antiAliasing.historyWeight==.83f,"Panel reload reset antialiasing settings");
 require(renderSettings.screenSpaceGI.radius==7.3f&&renderSettings.screenSpaceGI.quality==2,"Panel reload reset indirect lighting settings");
 ImGui::DestroyContext(panelUi);engine::EditorCode::draw=nullptr;
 std::ofstream(test/"EditorCode.dll",std::ios::binary)<<"invalid library";bool failed=false;try{module.load(test);}catch(...){failed=true;}
 require(failed&&field().maximum==120,"Bad reload discarded working code");
 require(GetThreadErrorMode()==callerErrorMode,"Failed load changed caller error mode");
 fs::copy_file(source/"EditorCode.dll",test/"EditorCode.dll",fs::copy_options::overwrite_existing);module.load(test);
 fs::copy_file(fs::path(argv[3])/"EditorCode.dll",test/"EditorCode.dll",fs::copy_options::overwrite_existing);module.load(test);
 require(field().maximum==77,"Replacement code did not execute");
 require(engine::EditorPresentation::number<float>("presentation/MaterialEditor/SliderFloat/金属度/maximum/1",1)==.75f,"Replacement presentation rule did not execute");
 require(engine::EditorPresentation::label("presentation/SettingsPanel/text/Setting###Settings","Setting###Settings")=="Renamed settings###Settings","Replacement title lost stable identity");
 require(scene.objectCount()==count&&scene.findObject(id)==&object&&scene.findObject(cameraId)==&camera,"Scene identity changed");
 require(camera.camera->position==glm::vec3(5,6,7)&&camera.camera->yaw==31,"Camera was reset");
 const auto after=object.body->GetProperties();require(actor==object.body->GetActor()&&pose.position==after.position&&pose.velocity==after.velocity,"Physics state was rebuilt");
 engine::EditorCode::owner=nullptr;engine::EditorCode::configure=nullptr;
 world.Update(1.f/60);require(object.body->GetProperties().position!=after.position,"Physics stopped after code swap");
 std::cout<<"PASS routing, actual render/lighting panel DLL drawing, shared ImGui context, settings/window continuity, failed-load rollback, camera/object identity and ongoing rigid-body simulation\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}

