#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <iostream>
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
using namespace engine;using namespace physx;
void impact(PhysicsWorld& world,SoftBody& body,const char* label,float projectileMass){
 body.SetStatic(true);for(int i=0;i<30;++i)world.Update(1.f/60);
 const auto initial=body.capture();auto bounds=body.GetBounds();auto center=(bounds.first+bounds.second)*.5f;
 const auto displacement=[&](){const auto state=body.capture();float result=0;for(size_t i=0;i<state.simulation.size();++i)result=std::max(result,(state.simulation[i]-initial.simulation[i]).getXYZ().magnitude());return result;};
 float peak=0;
 {
  RigidBodyDesc d;d.position={bounds.first.x-1.2f,center.y,center.z};d.size={.6f,.6f,.6f};RigidBody projectile(world,d);projectile.SetMass(projectileMass);
  auto* actor=const_cast<PxRigidActor*>(projectile.GetActor())->is<PxRigidDynamic>();actor->setActorFlag(PxActorFlag::eDISABLE_GRAVITY,true);actor->setLinearVelocity({6,0,0});
  for(int i=0;i<120;++i){world.Update(1.f/60);if(i%4==0)peak=std::max(peak,displacement());}
 }
 for(int i=0;i<300;++i)world.Update(1.f/60);const float settled=displacement();
 const auto state=body.capture();float anchorError=0;const auto* mesh=body.GetActor().getSimulationMesh();const auto* raw=mesh->getTetrahedrons();bool shortIds=mesh->getTetrahedronMeshFlags().isSet(PxTetrahedronMeshFlag::e16_BIT_INDICES);
 for(const auto& a:state.centerAnchors){PxVec3 p(0);for(unsigned k=0;k<4;++k){auto j=a.tetrahedron*4+k;auto id=shortIds?static_cast<const PxU16*>(raw)[j]:static_cast<const PxU32*>(raw)[j];p+=state.simulation[id].getXYZ()*.25f;}anchorError=std::max(anchorError,(p-a.target.getXYZ()).magnitude());}
 std::cout<<label<<" stiffness="<<body.GetBaseStiffness()<<" peak="<<peak<<" settled="<<settled<<" anchor-error="<<anchorError<<std::endl;
 require(peak>.002f,"rigid impact did not deform static soft surface");require(settled<peak*.5f,"static soft surface did not recover");require(anchorError<.02f&&body.IsStatic()&&!body.IsDragging(),"static support moved or drag was required");
}
int main(int argc,char** argv)try{
 auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);WindowConfig config;config.visible=false;Window window(config);ImGuiSystem ui(window);std::ofstream("empty.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty.lua",true);scene.onEnter();auto& world=*scene.editorPhysicsWorld();
 auto model=std::make_shared<ModelData>();
 {SoftBody cube(world,ModelType::Box,{30,5,0},{0,0,0},1,10,4);model->vertices=cube.GetVertices();model->indices=cube.GetIndices();for(auto& v:model->vertices)v.position-=glm::vec3(30,5,0);impact(world,cube,"primitive cube",10);}
 {SoftBody imported(world,ModelType::Imported,{30,5,0},{0,0,0},1,10,4,model);impact(world,imported,"imported cube",10);}
 auto* house=scene.spawnPrefab("Pineapple_House",{30,3,0},1);scene.setPhysicsType(*house,true);scene.setPhysicsStatic(*house,true);
 for(auto& p:house->assembly->parts())if(p.name=="House_Static")impact(world,*p.softCache,"imported assembly shell",1000);
 std::cout<<"PASS static soft bodies react to external rigid impact without dragging"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
