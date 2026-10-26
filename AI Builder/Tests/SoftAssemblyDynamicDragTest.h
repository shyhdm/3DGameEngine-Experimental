#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Physics/DebugTools/MousePicker.h"
#include <iostream>
void require(bool b,const char* text){if(!b)throw std::runtime_error(text);}
int main(int argc,char** argv)try{
 using namespace engine;using namespace physx;auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig config;config.visible=false;Window window(config);ImGuiSystem ui(window);std::ofstream("empty.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty.lua",true);scene.onEnter();auto* world=scene.editorPhysicsWorld();
 auto* house=scene.spawnPrefab("Pineapple_House",{0,3,0},1);scene.setPhysicsType(*house,true);
 std::vector<size_t> bonds;for(auto& p:house->assembly->parts()){bonds.push_back(p.softCache->AssemblyBondCount());std::cout<<p.name<<" static="<<p.softCache->IsStatic()<<" bonds="<<bonds.back()<<" mass="<<p.softCache->GetMass()<<std::endl;}
 for(const auto& p:house->assembly->parts()){if(p.name=="Crown_Static")require(p.softCache->AssemblyBondCount()==1,"whole-object support still routes through foliage");if(p.name=="House_Static")require(p.softCache->AssemblyBondCount()==5,"main shell must support carrier, crown, door and windows");} scene.setPhysicsStatic(*house,false);
 for(size_t i=0;i<bonds.size();++i){auto& p=house->assembly->parts()[i];std::cout<<"dynamic "<<p.name<<" bonds="<<p.softCache->AssemblyBondCount()<<" error="<<p.softCache->AssemblyError()<<std::endl;require(p.softCache->AssemblyBondCount()==bonds[i],"connections lost on dynamic switch");}
 auto* root=const_cast<PxRigidActor*>(house->body->GetActor())->is<PxRigidDynamic>();std::cout<<"root mass="<<root->getMass()<<" inertia="<<root->getMassSpaceInertiaTensor().x<<std::endl;
 glm::vec3 hitPoint;for(auto& p:house->assembly->parts())if(p.name=="Door_Hinge_L"){auto bounds=p.softCache->GetBounds();hitPoint=(bounds.first+bounds.second)*.5f;} auto drag=house->assembly->wholeDragSoftBody();require(bool(drag),"missing whole soft drag target");for(auto& p:house->assembly->parts())if(p.name=="House_Static")require(drag==p.softCache,"whole drag must pull main shell");drag->BeginDrag(hitPoint-glm::vec3(0,0,1),{0,0,1},1);require(drag->IsDragging(),"cannot drag main support");const auto rootStart=house->body->GetPosition();
 const auto origin=hitPoint;float maxError=0,maxExtent=0;
 for(int frame=0;frame<360;++frame){const auto target=origin+glm::vec3(2*std::sin(std::min(frame/240.f,1.f)*glm::two_pi<float>()),1,0);drag->MoveDrag(target-glm::vec3(0,0,1),{0,0,1});drag->UpdateDrag(1.f/60);house->assembly->sync();world->Update(1.f/60);
  if(frame%30==0){maxError=0;maxExtent=0;house->forEachSoftBody([&](SoftBody& body){body.PrepareFrame();maxError=std::max(maxError,body.AssemblyError());auto [a,b]=body.GetBounds();maxExtent=std::max(maxExtent,glm::length(b-a));require(std::isfinite(maxExtent)&&maxExtent<16.f,"soft assembly exploded");require(body.AssemblyError()<.5f,"connection separated during drag");});std::cout<<"frame="<<frame<<" error="<<maxError<<" extent="<<maxExtent<<" rootY="<<house->body->GetPosition().y<<std::endl;}
 }
 drag->StopDrag();require(glm::distance(rootStart,house->body->GetPosition())>.1f,"root did not follow soft support");require(maxError<.5f,"drag separates connected parts");std::cout<<"PASS dynamic assembly drag"<<std::endl;
 scene.setPhysicsStatic(*house,true);require(!house->assembly->wholeDragSoftBody(),"static selection must retain patch dragging");const auto rootPose=house->body->GetMatrix();
 SoftBody* surface=nullptr;for(auto& p:house->assembly->parts())if(p.name=="House_Static")surface=p.softCache.get();require(surface,"missing house shell");
 for(int i=0;i<120;++i)world->Update(1.f/60);
 const auto baseline=surface->capture();const auto point=[](const PxVec4& p){return glm::vec3(p.x,p.y,p.z);};
 size_t patch=0;for(size_t i=1;i<baseline.simulation.size();++i)if(baseline.simulation[i].x>baseline.simulation[patch].x)patch=i;
 const auto hit=point(baseline.simulation[patch]);surface->BeginDrag(hit+glm::vec3(0,0,2),{0,0,-1},2,baseline.simulation);require(surface->IsDragging(),"static soft drag did not start");
 const auto error=[&](){const auto state=surface->capture();double sum=0;for(size_t i=0;i<state.simulation.size();++i){const auto d=point(state.simulation[i])-point(baseline.simulation[i]);sum+=glm::dot(d,d);}return std::sqrt(sum/state.simulation.size());};
 for(int i=0;i<120;++i){surface->MoveDrag(hit+glm::vec3(.75f,0,2),{0,0,-1});surface->UpdateDrag(1.f/60);world->Update(1.f/60);}
 const auto stretched=error();surface->StopDrag();for(int i=0;i<240;++i)world->Update(1.f/60);const auto released=error();
 std::cout<<"static shell stretch="<<stretched<<" released="<<released<<std::endl;
 require(stretched>.005,"static soft shell did not deform");require(released<stretched,"static soft shell did not recover");require(house->body->GetMatrix()==rootPose&&surface->IsStatic(),"static drag moved root or changed physics type");
 std::cout<<"PASS static imported soft shell deforms and recovers while root stays fixed"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}


