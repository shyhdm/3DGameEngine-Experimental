#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Imgui/ObjectPanels.h"
#include <iostream>
void require(bool b,const char* message){if(!b)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 using namespace engine;using namespace physx;require(argc==3,"arguments");auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);
 WindowConfig config;config.visible=false;Window window(config);ImGuiSystem ui(window);std::ofstream("empty.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty.lua",true);scene.onEnter();
 const auto nearMatrix=[](const glm::mat4& a,const glm::mat4& b){float error=0;for(int i=0;i<4;++i)for(int j=0;j<4;++j)error=std::max(error,std::abs(a[i][j]-b[i][j]));return error<.002f;};
 auto data=std::make_shared<ModelData>(ModelBuilder::Create(ModelType::Box));for(auto& v:data->vertices){v.position+=glm::vec3(2,.4f,-.7f);v.normal=glm::normalize(glm::vec3(.2f,.9f,.3f));v.tangent=glm::vec4(glm::normalize(glm::vec3(.9f,-.2f,0)),1);}
 RigidBodyDesc offsetDesc;offsetDesc.shape=BodyShape::ConvexMesh;offsetDesc.position={4,8,-3};offsetDesc.rotation=glm::quat(glm::radians(glm::vec3(23,-41,67)));offsetDesc.size={1.4f,.8f,1.1f};offsetDesc.generation.mode=CollisionMode::SingleConvex;
 for(const auto& v:data->vertices)offsetDesc.collisionVertices.push_back(v.position);offsetDesc.collisionIndices=data->indices;
 auto offsetObject=std::make_unique<Object>(*scene.editorPhysicsWorld(),offsetDesc,ModelType::Imported,glm::vec3(1),"Offset origin");offsetObject->meshRenderer->importedModel=data;
 auto& offset=scene.addObject(std::move(offsetObject));const auto original=offset.matrix();
 for(int i=0;i<3;++i){scene.setPhysicsType(offset,true);require(nearMatrix(offset.transform().matrix(),original),"imported soft TRS changed");
 offset.softBody->Sync();const auto& mesh=offset.softBody->GetMesh();const auto& vertices=offset.softBody->GetVertices();
 std::vector<glm::vec4> frame(vertices.size()*2);GLint oldBuffer=0;glGetIntegerv(gl::ArrayBufferBinding,&oldBuffer);gl::BindBuffer(gl::ArrayBuffer,mesh.gpuFrame());
 GpuCompute::load<void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*)>("glGetBufferSubData")(gl::ArrayBuffer,0,frame.size()*sizeof(glm::vec4),frame.data());gl::BindBuffer(gl::ArrayBuffer,oldBuffer);
 for(std::size_t v=0;v<vertices.size();++v){auto n=glm::normalize(glm::transpose(glm::inverse(glm::mat3(original)))*data->vertices[v].normal);auto t=glm::normalize(glm::mat3(original)*glm::vec3(data->vertices[v].tangent));
 require(glm::length(n-vertices[v].normal)<.001f&&glm::length(t-glm::vec3(vertices[v].tangent))<.001f&&vertices[v].tangent.w==1,"authored CPU normal/tangent lost");
 require(glm::length(n-glm::vec3(frame[v*2]))<.001f&&glm::length(t-glm::vec3(frame[v*2+1]))<.001f&&frame[v*2+1].w==1,"authored GPU normal/tangent lost");}
for(std::size_t v=0;v<vertices.size();++v)require(glm::length(vertices[v].position-glm::vec3(original*glm::vec4(data->vertices[v].position,1)))<.002f,"offset imported surface moved");
 scene.setPhysicsType(offset,false);require(nearMatrix(offset.matrix(),original),"imported rigid TRS changed");}
 scene.setPhysicsType(offset,true);auto turned=offset.softBody->capture();const auto turn=glm::quat(glm::radians(glm::vec3(0,55,0)));
 const auto turnPoints=[&](auto& points){for(auto& p:points){const auto v=offsetDesc.position+turn*(glm::vec3(p.x,p.y,p.z)-offsetDesc.position);p.x=v.x;p.y=v.y;p.z=v.z;}};
 turnPoints(turned.simulation);turnPoints(turned.collision);turned.fitPose=true;offset.softBody->restore(turned);
 offset.softBody->GetActor().setActorFlag(PxActorFlag::eDISABLE_GRAVITY,true);scene.editorPhysicsWorld()->Update(1.f/60);
 const auto expected=glm::translate(glm::mat4(1),offsetDesc.position)*glm::mat4_cast(turn*offsetDesc.rotation)*glm::scale(glm::mat4(1),offsetDesc.size);
 scene.setPhysicsType(offset,false);
 require(nearMatrix(offset.matrix(),expected),"simulated soft rotation or origin lost");
 std::cout<<"PASS simulated soft rotation is preserved when returning to rigid"<<std::endl;
 scene.destroyObject(offset.id());std::cout<<"PASS offset model preserves position, rotation, nonuniform scale and world vertices across three round trips"<<std::endl;
 auto* cube=scene.spawnPrefab("Cube",{15,4,0},1);const auto cubeId=cube->id();cube->body->SetMass(3.5f);cube->body->SetMaterial(.4f,.3f,.2f);
 scene.setPhysicsType(*cube,true);require(cube->id()==cubeId&&cube->softBody&&std::abs(cube->softBody->GetMass()-3.5f)<.001f,"primitive soft switch");
 cube->softBody->SetMaterial(.8f,.3f);scene.setPhysicsType(*cube,false);require(cube->body&&!cube->softBody,"primitive rigid switch");
 require(cube->meshRenderer->model==ModelType::Box&&!cube->meshRenderer->importedModel,"restore original primitive topology");
 scene.camera()->position={18,7,7};scene.camera()->lookAt(cube->transform().position);ui.beginFrame();scene.render(0,640,480);ui.render();
 require(scene.triangleCount()==12,"rigid cube must return to 12 rendered triangles");
 for(int repeat=0;repeat<3;++repeat){scene.setPhysicsType(*cube,true);require(cube->softBody->GetIndices().size()>36,"soft cube is subdivided");scene.setPhysicsType(*cube,false);ui.beginFrame();scene.render(0,640,480);ui.render();require(scene.triangleCount()==12,"round trip triangle count grew");}
 std::cout<<"PASS 12 triangles restored after repeated soft/rigid switches"<<std::endl;
 auto t=cube->transform();t.position={17,5,0};t.rotationDegrees={15,20,30};t.scale={1.2f,.7f,1.6f};cube->setTransform(t);scene.setPhysicsType(*cube,true);
 require(glm::length(cube->softBody->GetPosition()-t.position)<.001f&&std::abs(cube->softBody->GetBaseStiffness()-.8f)<.001f,"round trip preserves pose and soft parameters");
 require(nearMatrix(cube->transform().matrix(),t.matrix()),"primitive nonuniform TRS changed");
 scene.setPhysicsType(*cube,false);require(nearMatrix(cube->matrix(),t.matrix()),"primitive rigid TRS changed");scene.setPhysicsType(*cube,true);
 std::cout<<"PASS primitive round trip, mass, pose, material"<<std::endl;

 auto* house=scene.spawnPrefab("Pineapple_House",{0,0,0},1);const auto rootId=house->id();const auto objectCount=scene.objectCount();
 auto* assembly=house->assembly.get();auto* rootBody=house->body.get();auto* renderer=house->meshRenderer.get();const auto partCount=assembly->parts().size();
 std::vector<std::pair<std::size_t,std::string>> nodes;for(const auto& p:assembly->parts())nodes.push_back({p.node,p.name});
 std::size_t doorIndex=0;for(std::size_t i=0;i<partCount;++i)if(assembly->parts()[i].hinge){doorIndex=i;break;}
 auto materialBefore=renderer->materialSlots;auto before=EditorState::scene(scene);scene.setPhysicsType(*house,true,doorIndex);
 require(scene.objectCount()==objectCount&&scene.descendants(rootId).empty(),"type conversion created scene objects");
 require(house->assembly.get()==assembly&&house->body.get()==rootBody&&house->meshRenderer.get()==renderer,"parent components replaced");
 require(assembly->parts().size()==partCount&&scene.physicalType(*house)==-1,"assembly hierarchy/type mismatch");
 for(std::size_t i=0;i<partCount;++i){require(assembly->parts()[i].node==nodes[i].first&&assembly->parts()[i].name==nodes[i].second,"node identity changed");require(assembly->parts()[i].soft==(i==doorIndex),"unselected node type changed");}
 require(renderer->materialSlots==materialBefore,"render materials changed on soft conversion");
 auto& door=*assembly->parts()[doorIndex].softCache;
 const auto& softView=door.GetPartMesh(0);require(softView.topologyVertices().size()==std::size_t(softView.vertexCount())&&!softView.vertices().empty(),"ray soft view missing attributes");
 for(auto index:softView.indices())require(index<softView.topologyVertices().size(),"ray view index out of bounds");
 auto raySettings=scene.renderSettings();raySettings.rayTracing=true;raySettings.rayParameters.hardware=false;scene.setRenderSettings(raySettings);
 ui.beginFrame();scene.render(0,160,120);ui.render();std::cout<<"software ray: "<<scene.rayTracingStatus()<<std::endl;
 require(scene.rayTracingStatus().empty(),"software ray failed");
 raySettings.rayTracing=false;scene.setRenderSettings(raySettings);
require(!door.AssemblyHinges().empty(),"soft hinge missing");
 auto* joint=door.AssemblyHinges()[0];joint->setDrive(PxD6Drive::eTWIST,PxD6JointDrive(1e6f,1e4f,1e10f,false));joint->setDrivePosition(PxTransform(PxQuat(glm::radians(-45.f),PxVec3(1,0,0))),true);
 for(int i=0;i<180;++i)scene.editorPhysicsWorld()->Update(1.f/60);
 std::cout<<"hinge angle="<<glm::degrees(joint->getTwistAngle())<<" error="<<door.AssemblyError()<<std::endl;
 require(std::abs(glm::degrees(joint->getTwistAngle())+45)<15&&door.AssemblyError()<.2f,"in-place soft hinge failed");
 scene.selectObject(house);std::filesystem::remove("inplace-parent.log");ui.beginFrame();ImGui::LogToFile(4,"inplace-parent.log");ImGui::Begin("Properties");ObjectPanels::drawProperties(&scene);ImGui::End();ImGui::LogFinish();ui.render();
 std::ifstream in("inplace-parent.log");std::string panel((std::istreambuf_iterator<char>(in)),{});
 require(panel.find("预置件组")!=std::string::npos&&panel.find("模型")!=std::string::npos&&panel.find("静态")!=std::string::npos&&panel.find("整体颜色")!=std::string::npos,"parent controls missing");
 require(panel.find("对象组")==std::string::npos&&panel.find("{ 对象 }")==std::string::npos,"empty group controls present");
 auto pose=house->transform();pose.position+=glm::vec3(2,3,1);pose.rotationDegrees.y+=15;house->setTransform(pose);pose.scale*=1.2f;house->setTransform(pose);
 scene.camera()->position={12,8,12};scene.camera()->lookAt(house->transform().position);ui.beginFrame();scene.render(0,640,480);ui.render();require(glGetError()==GL_NO_ERROR,"mixed rendering error");
 auto mixed=EditorState::scene(scene);scene.setPhysicsType(*house,false,doorIndex);require(scene.physicalType(*house)==0,"back to rigid");
 scene.setPhysicsType(*house,true);require(scene.physicalType(*house)==1&&scene.objectCount()==objectCount,"all soft hierarchy");ui.beginFrame();scene.render(0,640,480);ui.render();
 EditorState::restoreScene(scene,mixed);house=scene.findObject(rootId);require(house->assembly&&house->meshRenderer&&house->body&&scene.physicalType(*house)==-1&&scene.objectCount()==objectCount,"mixed undo structure");ui.beginFrame();scene.render(0,640,480);ui.render();
 EditorState::restoreScene(scene,before);house=scene.findObject(rootId);require(house->assembly&&scene.physicalType(*house)==0&&scene.objectCount()==objectCount,"rigid undo structure");
 std::cout<<"PASS in-place node type, stable hierarchy/components, parent panel, hinge, rendering, whole-group edits and undo"<<std::endl;
 auto prefab=*Prefab::find("Pineapple_House");prefab.nodePhysics[doorIndex].soft=true;Prefab::save(prefab);auto* spawned=scene.spawnPrefab("Pineapple_House",{20,0,0},1);
 require(spawned->assembly&&spawned->body&&spawned->meshRenderer&&scene.descendants(spawned->id()).empty()&&scene.physicalType(*spawned)==-1,"prefab defaults create empty group");
 std::cout<<"PASS modified prefab spawns original assembly structure"<<std::endl;

 auto auditPrefab=*Prefab::find("Pineapple_House");auditPrefab.physics.soft=false;for(auto& node:auditPrefab.nodePhysics)node.soft=false;
 auditPrefab.setStatic(true);for(const auto& node:auditPrefab.nodePhysics)require(node.isStatic,"prefab static skipped connected nodes");
 auto& audit=scene.addObject(std::make_unique<Object>(auditPrefab.instantiate(*scene.editorPhysicsWorld(),{40,3,0},{1,1,1})));
 const auto auditId=audit.id();auto* auditRoot=&audit;const auto auditCount=scene.objectCount();
 const auto allStatic=[&](bool expected){require(scene.physicsStaticState(*auditRoot)==(expected?1:0),"parent static summary mismatch");for(const auto& part:auditRoot->assembly->parts())require(part.isStatic()==expected,"parent static skipped a child");};
 allStatic(true);scene.setPhysicsType(*auditRoot,true);allStatic(true);
 std::size_t hingeNode=0;for(std::size_t i=0;i<auditRoot->assembly->parts().size();++i)if(auditRoot->assembly->parts()[i].hinge){hingeNode=i;require(auditRoot->assembly->parts()[i].softCache->AssemblyHingeLimits().has_value(),"static conversion lost hinge metadata");}
 for(int repeat=0;repeat<2;++repeat){
   scene.setPhysicsStatic(*auditRoot,false);allStatic(false);scene.setPhysicsStatic(*auditRoot,true);allStatic(true);
   scene.setPhysicsStatic(*auditRoot,false,hingeNode);require(scene.physicsStaticState(*auditRoot)==-1,"mixed child static state not shown");
   for(std::size_t i=0;i<auditRoot->assembly->parts().size();++i)require(auditRoot->assembly->parts()[i].isStatic()==(i!=hingeNode),"child static changed siblings");
   auto& part=auditRoot->assembly->parts()[hingeNode];part.softCache->SetDynamicFriction(.73f);part.softCache->SetLinearDamping(.42f);
   scene.setPhysicsType(*auditRoot,false,hingeNode);auto rigid=part.body->GetProperties();require(std::abs(rigid.dynamicFriction-.73f)<.001f&&std::abs(rigid.linearDamping-.42f)<.001f,"soft to rigid lost common parameters");
   scene.setPhysicsStatic(*auditRoot,true);allStatic(true);auto state=EditorState::scene(scene);
   scene.setPhysicsStatic(*auditRoot,false);allStatic(false);EditorState::restoreScene(scene,state);auditRoot=scene.findObject(auditId);allStatic(true);
   scene.setPhysicsType(*auditRoot,true);allStatic(true);require(scene.objectCount()==auditCount,"static/type edits created objects");
 }
 scene.setPhysicsType(*auditRoot,false);scene.setPhysicsStatic(*auditRoot,false);allStatic(false);scene.setPhysicsStatic(*auditRoot,true);allStatic(true);
 scene.selectHierarchyObjects({auditId,cubeId});SelectionGroup::setStatic(scene,false);allStatic(false);require(!scene.findObject(cubeId)->softBody->IsStatic(),"batch missed standalone soft body");
 SelectionGroup::setStatic(scene,true);allStatic(true);require(scene.findObject(cubeId)->softBody->IsStatic(),"batch missed standalone soft static");
 std::cout<<"PASS rigid/soft/mixed parent and child static, prefab defaults, static hinge conversion, common parameters, batch and undo"<<std::endl;
 return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
