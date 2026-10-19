#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <iostream>
#include <chrono>
void require(bool b,const char* t){if(!b)throw std::runtime_error(t);}
int main(int argc,char** argv)try{
 using namespace engine;using namespace physx;
 require(argc==3,"scratch and assets required");auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig c;c.visible=false;Window window(c);ImGuiSystem ui(window);std::ofstream("empty.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty.lua",true);scene.onEnter();auto* world=scene.editorPhysicsWorld();
 std::vector<PxVec4> results[2];float distances[2]{};
 for(int mode=0;mode<2;++mode){
 auto* house=scene.spawnPrefab("Pineapple_House",{0,3,0},1);
 auto start=std::chrono::steady_clock::now();scene.setPhysicsType(*house,true);
 std::cout<<"conversion seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<<std::endl;
 size_t collisionTets=0,simulationTets=0; for(auto& p:house->assembly->parts()){collisionTets+=p.softCache->GetActor().getCollisionMesh()->getNbTetrahedrons();simulationTets+=p.softCache->GetActor().getSimulationMesh()->getNbTetrahedrons();} std::cout<<"collision-tets="<<collisionTets<<" simulation-tets="<<simulationTets<<std::endl; SoftBody* shell=nullptr;SoftBody* door=nullptr;
 for(auto& p:house->assembly->parts()){
   if(p.name=="House_Static")shell=p.softCache.get();
   if(p.name=="Door_Hinge_L")door=p.softCache.get();
   if(mode)p.softCache->SetCollisionFamily(12345);
 }
 require(shell&&door,"missing parts");
 const auto center=[](SoftBody& b){auto bounds=b.GetBounds();return (bounds.first+bounds.second)*.5f;};
 const auto hit=center(*door);const auto direction=glm::normalize(center(*shell)-hit);
 auto state=door->capture();door->BeginDrag(hit+glm::vec3(0,0,2),{0,0,-1},2,state.simulation);require(door->IsDragging(),"drag missing");
 auto simStart=std::chrono::steady_clock::now();
 for(int i=0;i<240;++i){door->MoveDrag(hit+direction*(std::min(i/120.f,1.f)*3.f)+glm::vec3(0,0,2),{0,0,-1});door->UpdateDrag(1.f/60);world->Update(1.f/60);}
 results[mode]=door->capture().simulation;door->PrepareFrame();
 distances[mode]=glm::length(center(*door)-center(*shell));
 require(door->AssemblyError()<.35f,"contact broke the door attachment");
 std::cout<<"mode="<<mode<<" center-distance="<<glm::length(center(*door)-center(*shell))<<" bond-error="<<door->AssemblyError()<<" simulation-seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-simStart).count()<<std::endl;
 door->StopDrag();scene.destroyObject(house->id());
 }
 double sum=0;for(size_t i=0;i<results[0].size();++i)sum+=(results[0][i]-results[1][i]).getXYZ().magnitudeSquared();
 auto rms=std::sqrt(sum/results[0].size());std::cout<<"collision response RMS="<<rms<<std::endl;require(rms<.001,"internal soft contacts were not disabled");
 require(std::abs(distances[0]-distances[1])<.001,"sibling filtering changed motion");
 // Internal exclusions must not disable collisions with the environment.
 {
   RigidBodyDesc desc;desc.position={30,0,0};desc.size={4,.2f,4};desc.isStatic=true;RigidBody floor(*world,desc);
   SoftBody falling(*world,ModelType::Box,{30,3,0},{0,0,0},1,10,4);
   for(int i=0;i<90;++i)world->Update(1.f/60);
   falling.PrepareFrame();const auto bounds=falling.GetBounds();
   require(bounds.first.y>0.f&&bounds.second.y<2.f,"external rigid floor collision lost");
 }
 std::cout<<"PASS sibling soft contacts disabled while attachments remain"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}

