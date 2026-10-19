#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/ObjectPanels.h"
#include "Editor/EditorHistory.h"
#include <iostream>
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char** argv)try{
 using namespace engine;require(argc==3,"scratch and assets required");
 const auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig config;config.visible=false;Window window(config);ImGuiSystem ui(window);
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),{},false);
 auto* root=scene.spawnPrefab("Ground",{0,0,0},200);require(root,"ground missing");const auto id=root->id();
 root->body->SetMaterial(.71f,.43f,.18f);scene.configureTerrain(*root,std::make_shared<TerrainData>(17),true);
 const auto verify=[&](glm::vec3 expected){std::size_t shapes=0;
  const auto p=scene.findObject(id)->body->GetProperties();require(glm::length(glm::vec3(p.staticFriction,p.dynamicFriction,p.restitution)-expected)<.0001f,"root values lost");
  for(const auto& object:scene.objects())if(object->id()!=id&&object->meshRenderer&&object->meshRenderer->terrainOwner==id){
   auto* actor=object->body->GetActor();std::vector<physx::PxShape*> entries(actor->getNbShapes());actor->getShapes(entries.data(),static_cast<physx::PxU32>(entries.size()));
   for(auto* shape:entries){physx::PxMaterial* m=nullptr;require(shape->getMaterials(&m,1)==1,"material missing");require(glm::length(glm::vec3(m->getStaticFriction(),m->getDynamicFriction(),m->getRestitution())-expected)<.0001f,"tile material not synchronized");++shapes;}}
  require(shapes>0,"terrain collision missing");
 };
 verify({.71f,.43f,.18f});
 EditorHistory history;history.beginFrame(&scene);EditorHistory::touch(root);root->body->SetMaterial(.22f,.11f,.6f);history.endFrame();scene.update(0);verify({.22f,.11f,.6f});
 require(history.undo(),"undo failed");scene.update(0);verify({.71f,.43f,.18f});
 require(history.redo(),"redo failed");scene.update(0);verify({.22f,.11f,.6f});root=scene.findObject(id);
 scene.resizeTerrainWorld(id,{1500,1500});verify({.22f,.11f,.6f});
 scene.configureTerrain(*root,root->meshRenderer->terrain,false);root->body->SetMaterial(.32f,.23f,.4f);scene.configureTerrain(*root,root->meshRenderer->terrain,true);verify({.32f,.23f,.4f});
 scene.selectObject(root);ui.beginFrame();ImGui::LogToFile(2,"terrain-material-panel.log");ImGui::SetNextWindowSize({700,1600});ImGui::Begin("Properties");ObjectPanels::drawProperties(&scene);ImGui::End();ImGui::LogFinish();ui.render();window.swapBuffers();
 std::ifstream log("terrain-material-panel.log");std::string text((std::istreambuf_iterator<char>(log)),{});
 require(text.find("物理参数")!=std::string::npos&&text.find("静摩擦")!=std::string::npos&&text.find("动摩擦")!=std::string::npos&&text.find("恢复系数")!=std::string::npos,"terrain physics controls hidden");
 std::cout<<"PASS terrain physics controls; native collision materials; edit, undo/redo, resize and disable/re-enable\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
