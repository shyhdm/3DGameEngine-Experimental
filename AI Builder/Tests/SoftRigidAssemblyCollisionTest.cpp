#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Physics/DebugTools/MousePicker.h"
#include <iostream>
using namespace engine;
using namespace physx;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Result {float targetDistance,centerDistance,error;std::vector<PxVec4> vertices;};
Result exercise(StandardScene& scene,bool rigidDoor,bool disablePair){
 auto* world=scene.editorPhysicsWorld();auto* house=scene.spawnPrefab("Pineapple_House",{0,3,0},1);
 scene.setPhysicsType(*house,true);
 for(size_t i=0;i<house->assembly->parts().size();++i)if(house->assembly->parts()[i].name==(rigidDoor?"Door_Hinge_L":"House_Static")){
   scene.setPhysicsType(*house,false,i);
   scene.setPhysicsType(*house,true,i);
   scene.setPhysicsType(*house,false,i);
 }
 SoftBody* shell=nullptr;SoftBody* door=nullptr;RigidBody* doorRigid=nullptr;RigidBody* shellRigid=nullptr;
 for(auto& p:house->assembly->parts()){
   if(p.name=="House_Static"){shell=p.softCache.get();shellRigid=p.body.get();}
   if(p.name=="Door_Hinge_L"){door=p.softCache.get();doorRigid=p.body.get();}
   // Control: explicitly assign every sibling to one excluded family.
   if(disablePair){
     p.softCache->SetCollisionFamily(12345);
     const auto* actor=p.body->GetActor();
     for(PxU32 i=0;i<actor->getNbShapes();++i){PxShape* shape=nullptr;actor->getShapes(&shape,1,i);shape->setSimulationFilterData(PxFilterData(12345,0,1,0));}
   }
 }
 require(shell&&door&&doorRigid,"missing test parts");
 // Query the actual engine filter shader for every active sibling pair.
 // Reassigning filters is not a neutral control: it rebuilds soft attachments.
 std::vector<PxFilterData> filters;
 for(const auto& p:house->assembly->parts()){
   if(p.soft)filters.push_back(p.softCache->GetActor().getShape()->getSimulationFilterData());
   else for(PxU32 i=0;i<p.body->GetActor()->getNbShapes();++i){PxShape* shape=nullptr;p.body->GetActor()->getShapes(&shape,1,i);filters.push_back(shape->getSimulationFilterData());}
 }
 const auto shader=world->GetScene().getFilterShader();
 for(std::size_t i=0;i<filters.size();++i){
   PxPairFlags flags;
   require(!shader(0,filters[i],0,PxFilterData(),flags,nullptr,0).isSet(PxFilterFlag::eSUPPRESS),"external contacts suppressed");
   for(std::size_t j=i+1;j<filters.size();++j)require(shader(0,filters[i],0,filters[j],flags,nullptr,0).isSet(PxFilterFlag::eSUPPRESS),"mixed sibling contacts remain enabled");
 }

 const auto center=[](SoftBody& b){b.PrepareFrame();auto bounds=b.GetBounds();return (bounds.first+bounds.second)*.5f;};
 auto hit=center(*door);std::size_t patch=0;
 if(!rigidDoor){const auto state=door->capture();for(std::size_t i=1;i<state.simulation.size();++i)if(state.simulation[i].x>state.simulation[patch].x)patch=i;const auto p=state.simulation[patch];hit={p.x,p.y,p.z};}
 const auto inward=center(*shell)-hit;
 // Aim the free edge into an actual wall hull, not the doorway or the
 // floor's empty exterior. Use the hull centroid so the target is inside it.
 auto direction=glm::normalize(inward);float travel=3.f;
 if(!rigidDoor){float nearest=FLT_MAX;glm::vec3 target(0);const auto* rigid=shellRigid->GetActor();
   for(PxU32 i=0;i<rigid->getNbShapes();++i){PxShape* shape=nullptr;rigid->getShapes(&shape,1,i);const auto& g=shape->getGeometry();if(g.getType()!=PxGeometryType::eCONVEXMESH)continue;
     const auto& convex=static_cast<const PxConvexMeshGeometry&>(g);PxVec3 localCenter(0);for(PxU32 v=0;v<convex.convexMesh->getNbVertices();++v)localCenter+=convex.convexMesh->getVertices()[v];localCenter/=float(convex.convexMesh->getNbVertices());
     const auto p=(rigid->getGlobalPose()*shape->getLocalPose()).transform(convex.scale.transform(localCenter));const glm::vec3 point(p.x,p.y,p.z);if(point.x<=hit.x+.05f)continue;
     const auto distance=glm::length(point-hit);if(distance<nearest){nearest=distance;target=point;}
   }
   require(nearest<3.f,"no nearby rigid wall target");direction=glm::normalize(target-hit);travel=nearest+1.f;
   std::cout<<"wall probe hit="<<hit.x<<","<<hit.y<<","<<hit.z<<" target="<<target.x<<","<<target.y<<","<<target.z<<std::endl;
 }
 MousePicker picker;PxRigidDynamic* actor=nullptr;PxVec3 local(0);
 if(rigidDoor){actor=const_cast<PxRigidActor*>(doorRigid->GetActor())->is<PxRigidDynamic>();require(actor,"door is not dynamic");local=actor->getGlobalPose().transformInv(PxVec3(hit.x,hit.y,hit.z));picker.Configure(120,22,200);require(picker.BeginAt(*world,actor,hit,2),"rigid drag failed");}
 else {auto state=door->capture();door->BeginDrag(hit+glm::vec3(0,0,2),{0,0,-1},2,state.simulation);require(door->IsDragging(),"soft drag failed");}
 for(int frame=0;frame<240;++frame){
   const auto target=hit+direction*(std::min(frame/120.f,1.f)*travel)+glm::vec3(0,0,2);
   if(rigidDoor)picker.Move(target,{0,0,-1});else {door->MoveDrag(target,{0,0,-1});door->UpdateDrag(1.f/60);}
   world->Update(1.f/60);
 }
 auto position=center(*door);if(!rigidDoor){const auto p=door->capture().simulation[patch];position={p.x,p.y,p.z};}if(rigidDoor){const auto p=actor->getGlobalPose().transform(local);position={p.x,p.y,p.z};}
 Result result{glm::length(position-(hit+direction*travel)),glm::length(position-center(*shell)),door->AssemblyError(),door->capture().simulation};
 std::cout<<"rigidDoor="<<rigidDoor<<" disabledPair="<<disablePair<<" targetDistance="<<result.targetDistance<<" centerDistance="<<result.centerDistance<<" attachmentError="<<result.error<<std::endl;
 picker.Clear();door->StopDrag();scene.destroyObject(house->id());return result;
}
int main(int argc,char** argv)try{
 require(argc==3,"scratch and assets required");auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig config;config.visible=false;Window window(config);ImGuiSystem ui(window);std::ofstream("empty.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty.lua",true);scene.onEnter();
 for(bool reverse:{false,true}){
   const auto result=exercise(scene,reverse,false);
   require(result.error<.35f,"disabled internal collisions destabilized attachment");
 }
 std::cout<<"PASS mixed sibling contacts disabled across type round trips"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}

