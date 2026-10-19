#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Editor/EditorState.h"
#include <iostream>
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char** argv)try{
 using namespace engine;using namespace physx;
 require(argc==3,"scratch and assets required");auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig c;c.visible=false;Window window(c);ImGuiSystem ui(window);std::ofstream("empty-hinge.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty-hinge.lua",true);scene.onEnter();
 auto* house=scene.spawnPrefab("Pineapple_House",{0,0,0},1);require(house&&house->assembly,"house missing");
 std::map<std::string,std::pair<float,float>> limits;
 for(const auto& p:house->assembly->parts())if(p.joint)limits[p.name]={p.joint->lowerDegrees(),p.joint->upperDegrees()};
 require(limits.size()==3,"expected door and two windows");auto ids=scene.convertToSoft(*house,4);
 std::vector<SoftBody*> moving;std::map<SoftBody*,glm::vec3> initialCenters;for(auto id:ids){auto* o=scene.findObject(id);auto joints=o->softBody->AssemblyHinges();std::cout<<o->name<<" hinges="<<joints.size()<<std::endl;
  if(joints.empty())o->softBody->SetStatic(true);else{require(joints.size()==1,"duplicate hinge");auto limit=joints[0]->getTwistLimit();require(std::abs(glm::degrees(limit.lower)-limits.at(o->name).first)<.01f&&std::abs(glm::degrees(limit.upper)-limits.at(o->name).second)<.01f,"limits changed");moving.push_back(o->softBody.get());initialCenters[o->softBody.get()]=o->softBody->GetPosition();}}
 require(moving.size()==3,"hinges lost");
 for(float target:{-65.f,-5.f,-120.f,20.f,-45.f}){
  for(auto* body:moving){auto* joint=body->AssemblyHinges()[0];joint->setDrive(PxD6Drive::eTWIST,PxD6JointDrive(1e6f,1e4f,1e10f,false));joint->setDrivePosition(PxTransform(PxQuat(glm::radians(target),PxVec3(1,0,0))),true);}
  for(int i=0;i<240;++i)scene.editorPhysicsWorld()->Update(1.f/60);
  for(auto* body:moving){body->PrepareFrame();auto* joint=body->AssemblyHinges()[0];auto angle=glm::degrees(joint->getTwistAngle());std::cout<<"target="<<target<<" angle="<<angle<<" attachment_error="<<body->AssemblyError()<<std::endl; require(body->AssemblyError()<.08f,"hinge patch detached");if(target==-65)require(glm::length(body->GetPosition()-initialCenters.at(body))>.03f,"soft mesh did not follow hinge");
   require(std::isfinite(angle)&&angle>-103&&angle<3,"hinge exceeded limits");if(target==-65||target==-5)require(std::abs(angle-target)<15,"hinge did not open/close");}
 }
 std::vector<EditorState::ObjectData> saved;std::vector<float> angles;
 for(auto id:ids){auto* o=scene.findObject(id);saved.push_back(EditorState::object(*o));auto j=o->softBody->AssemblyHinges();angles.push_back(j.empty()?0:glm::degrees(j[0]->getTwistAngle()));}
 for(auto id:ids)scene.destroyObject(id);
 require(scene.editorPhysicsWorld()->GetScene().getNbDeformableVolumes()==0,"deleted volumes remain");
 for(std::size_t i=ids.size();i-->0;)EditorState::restoreObject(scene,ids[i],saved[i]);
 require(scene.editorPhysicsWorld()->GetScene().getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC)==6,"restored hinge frames missing or leaked");
 std::size_t restored=0;for(std::size_t i=0;i<ids.size();++i){auto* body=scene.findObject(ids[i])->softBody.get();auto j=body->AssemblyHinges();restored+=j.size();if(!j.empty())require(std::abs(glm::degrees(j[0]->getTwistAngle())-angles[i])<.01f,"undo changed hinge angle");}
 require(restored==3,"undo lost hinges");
 const auto movingId=*std::find_if(ids.begin(),ids.end(),[&](auto id){return !scene.findObject(id)->softBody->AssemblyHinges().empty();});
 const auto single=EditorState::object(*scene.findObject(movingId));const float angleBefore=scene.findObject(movingId)->softBody->AssemblyHinges()[0]->getTwistAngle();
 EditorState::restoreObject(scene,movingId,single);require(std::abs(scene.findObject(movingId)->softBody->AssemblyHinges()[0]->getTwistAngle()-angleBefore)<.001f,"in-place undo changed hinge angle");
 std::cout<<"PASS delete and reverse undo preserve hinges and angles"<<std::endl;
 scene.spawnPrefab("Ground",{0,-.05f,0},30);
 for(auto id:ids)scene.findObject(id)->softBody->SetStatic(false);
 for(int frame=0;frame<180;++frame){ui.beginFrame();scene.update(1.f/60);scene.render(0,640,480);ui.render();window.swapBuffers();}
 for(auto id:ids){auto* body=scene.findObject(id)->softBody.get();const auto bounds=body->GetBounds();require(glm::all(glm::lessThan(bounds.second-bounds.first,glm::vec3(30))),"dynamic house exploded");require(body->AssemblyError()<.15f,"dynamic house disconnected");}
 require(glGetError()==GL_NO_ERROR,"soft hinge rendering error");
 std::cout<<"PASS whole house dynamic simulation and rendering"<<std::endl;
 std::cout<<"PASS imported soft door and windows open/close and obey limits"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}


