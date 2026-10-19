#include "Core/Window.h"
#include "Rendering/Preview/PrefabPreviewRenderer.h"
#include <iostream>
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 using namespace engine;require(argc==3,"arguments");auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig config;config.visible=false;Window window(config);
 Prefab prefab;prefab.name=prefab.modelName="Cube";prefab.initializeParameters();
 PrefabPreviewRenderer preview(assets);preview.setModel(prefab);
 auto render=[&]{preview.render(prefab,320,240,.5f,.25f,1,LightingModel::CookTorranceGGX,.76f,.6f,true,true,true);require(preview.collisionError().empty(),preview.collisionError().c_str());};
 render();require(preview.triangles()==12,"initial rigid topology");
 for(int i=0;i<3;++i){prefab.physics.soft=true;render();require(preview.triangles()>12,"soft surface not rebuilt");require(preview.collisionTriangles()==preview.triangles(),"soft overlay mismatch");auto count=preview.triangles();prefab.initialScale={1.2f,.8f,1.6f};render();require(preview.triangles()==count,"scale changed topology");prefab.physics.soft=false;render();require(preview.triangles()==12,"rigid source topology not restored");require(preview.collisionTriangles()==12,"rigid collision not restored");}
 require(glGetError()==GL_NO_ERROR,"OpenGL error");std::cout<<"PASS live rigid/soft meshes, collision overlay, scale and three round trips"<<std::endl;
 Prefab::load(assets/"Scripts/Config/Prefabs.lua",assets);
 prefab=*Prefab::find("Pineapple_House");prefab.physics.soft=false;for(auto& node:prefab.nodePhysics)node.soft=false;
 preview.setModel(prefab);render();const auto importedCount=preview.triangles();const auto rigidCollision=preview.collisionTriangles();
 require(!prefab.nodePhysics.empty(),"house nodes missing");prefab.nodePhysics.front().soft=true;render();
 require(preview.triangles()==importedCount,"imported surface topology changed");require(preview.collisionTriangles()!=rigidCollision,"mixed collision did not update");
 prefab.physics.soft=true;for(auto& node:prefab.nodePhysics)node.soft=true;render();
 preview.render(prefab,320,240,.5f,.25f,1);require(preview.collisionError().empty(),preview.collisionError().c_str());
 prefab.physics.soft=false;for(auto& node:prefab.nodePhysics)node.soft=false;render();require(preview.collisionTriangles()==rigidCollision,"assembly rigid collision not restored");
 require(glGetError()==GL_NO_ERROR,"assembly OpenGL error");std::cout<<"PASS Pineapple House mixed, all soft, solid rendering and restored rigid collision"<<std::endl;
 return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
