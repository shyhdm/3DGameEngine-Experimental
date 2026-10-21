#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include "Editor/EditorState.h"
#include <iostream>
#include <chrono>
#include <numeric>
using Clock=std::chrono::steady_clock;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 using namespace engine;
 require(argc==3,"scratch and assets required");
 const auto scratch=std::filesystem::absolute(argv[1]);const auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(scratch);std::filesystem::current_path(scratch);
 WindowConfig config;config.width=640;config.height=480;config.visible=false;Window window(config);ImGuiSystem ui(window);
 std::cout<<"GPU="<<glGetString(GL_RENDERER)<<std::endl;
 // Isolate seam stability and same-assembly non-seam collision from car assets.
 {
  PhysicsWorld world(true);
  SoftBody a(world,ModelType::Box,{0,3,0},{0,0,0},1,10,4),b(world,ModelType::Box,{1,3,0},{0,0,0},1,10,4),c(world,ModelType::Box,{2,3,0},{0,0,0},1,10,4);
  SoftBody* bodies[]={&a,&b,&c};for(auto* body:bodies){body->SetMaterial(10,.35f);body->SetSimulationSettings(16,false);}
  SoftBody::ConnectAssembly(bodies);a.SetStatic(true);
  for(int frame=0;frame<120;++frame)world.Update(1.f/60);
  require(a.AssemblyError()<.03f&&b.AssemblyError()<.03f,"supported soft chain separated");
  // Suspend the middle actor to isolate contact between the two non-seam ends.
  // They retain the same assembly token: this catches blanket family filtering.
  b.SetSceneEnabled(false);require(a.SharesAssembly(c)&&a.IgnoresContactsWith(c),"assembly contact filter");
  c.SetTransform({0,6,0},{0,0,0},{1,1,1});c.SetVelocity({0,0,0});
  for(int frame=0;frame<70;++frame)world.Update(1.f/60);
  a.PrepareFrame();c.PrepareFrame();
  require(c.GetBounds().second.y<3.f,"same-assembly soft contacts remain enabled");
  b.SetSceneEnabled(true);require(a.AssemblyBondCount()==1&&b.AssemblyBondCount()==2&&c.AssemblyBondCount()==1,"suspended bonds did not rebuild");
  std::cout<<"PASS supported soft chain, sibling contact exclusion and suspension/rebuild"<<std::endl;
 }
 std::ofstream("empty-car.lua")<<"function on_start() end";
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),"empty-car.lua",true);scene.onEnter();
 auto* floor=scene.spawnPrefab("Ground",{0,0,0},25);require(floor,"ground");
 const auto* prefab=Prefab::find("CarConcept");require(prefab&&prefab->imported,"car prefab");
 glm::vec3 low(FLT_MAX),high(-FLT_MAX);for(const auto& v:prefab->imported->vertices){low=glm::min(low,v.position);high=glm::max(high,v.position);}const auto extent=high-low;const float scale=4.f/std::max({extent.x,extent.y,extent.z});
 auto* car=scene.spawnPrefab("CarConcept",{0,2,0},scale);const auto carId=car->id();const auto before=EditorState::object(*car);const auto originalCount=scene.objectCount();
 bool rejected=false;try{scene.convertToSoft(*car,3);}catch(const std::exception&){rejected=true;}require(rejected&&car->assembly&&scene.objectCount()==originalCount,"invalid conversion must preserve original");
 std::cout<<"PASS invalid precision rollback"<<std::endl;
 // Fail at the last node after earlier temporary actors were created.
 const auto originalModel=car->meshRenderer->importedModel;auto invalidModel=std::make_shared<ModelData>(*originalModel);
 const auto lastNode=invalidModel->parts.back().node;for(auto& part:invalidModel->parts)if(part.node==lastNode){auto invalidMesh=std::make_shared<ModelData>(*part.mesh);for(auto& v:invalidMesh->vertices)v.position=glm::vec3(0);part.mesh=invalidMesh;}car->meshRenderer->importedModel=invalidModel;
 rejected=false;try{scene.convertToSoft(*car,4);}catch(const std::exception&){rejected=true;}
 car->meshRenderer->importedModel=originalModel;
 require(rejected&&car->assembly&&scene.objectCount()==originalCount,"late conversion failure must preserve original");
 require(scene.editorPhysicsWorld()->GetScene().getNbDeformableVolumes()==0,"failed conversion leaked soft actors");
 std::cout<<"PASS late failure rollback and actor cleanup"<<std::endl;
 const auto start=Clock::now();const auto ids=scene.convertToSoft(*car,4);const auto seconds=std::chrono::duration<double>(Clock::now()-start).count();
 std::size_t vertices=0,parts=0,tets=0;for(auto id:ids){auto* o=scene.findObject(id);require(o&&o->softBody&&o->softBody->IsImported(),"converted body missing");vertices+=o->softBody->GetRenderVertices().size();parts+=o->meshRenderer->materialSlots.size();tets+=o->softBody->GetSimulationTetrahedronCount();}
 std::cout<<"Converted bodies="<<ids.size()<<" parts="<<parts<<" vertices="<<vertices<<" sim_tets="<<tets<<" seconds="<<seconds<<std::endl;
 require(ids.size()==prefab->imported->nodes.size(),"node count mismatch");require(parts==prefab->imported->parts.size(),"material count mismatch");
 // Multi-material imported soft bodies must never reuse undeformed static geometry.
 StaticModelBatches staticBatches;staticBatches.beginFrame();std::size_t multiPartBodies=0;
 for(auto id:ids){auto* object=scene.findObject(id);if(object->meshRenderer->importedModel->parts.size()>1)++multiPartBodies;
  require(staticBatches.get(*object)==nullptr,"imported soft body incorrectly uses static render geometry");
  for(std::size_t part=0;part<object->meshRenderer->importedModel->parts.size();++part){const auto& mesh=object->softBody->GetPartMesh(part);require(mesh.gpuDeformed()&&mesh.gpuPositions()==object->softBody->GetMesh().gpuPositions(),"material part must share live soft positions");}
 }
 require(multiPartBodies>0,"regression requires multi-material soft bodies");staticBatches.endFrame();
 std::cout<<"PASS multi-material surfaces bypass static geometry and share live soft positions"<<std::endl;
 std::size_t bonds=0;for(auto id:ids){auto* body=scene.findObject(id)->softBody.get();bonds+=body->AssemblyBondCount();require(body->AssemblyBondCount()>0,"disconnected converted body");}
 require(bonds/2>=ids.size()-1,"incomplete assembly graph");
 for(std::size_t i=0;i<ids.size();++i)for(std::size_t j=i+1;j<ids.size();++j)require(!scene.findObject(ids[i])->softBody->IgnoresContactsWith(*scene.findObject(ids[j])->softBody),"assembly collisions disabled");
 std::cout<<"PASS assembly connected: bonds="<<bonds/2<<"; actor collision filtering enabled"<<std::endl;
 RenderSettings render;render.rayTracing=false;render.volumetricFog.enabled=false;render.bloom.enabled=false;render.lensFlare.enabled=false;scene.setRenderSettings(render);
 scene.camera()->position={6,5,7};scene.camera()->lookAt({0,1,0});
 float initialError=0;for(auto id:ids)initialError=std::max(initialError,scene.findObject(id)->softBody->AssemblyError());std::cout<<"initial_seam_error="<<initialError<<std::endl;
 std::vector<double> times;SoftBody::resetReadbackStats();
 for(int frame=0;frame<360;++frame){ui.beginFrame();const auto t=Clock::now();scene.update(1.f/60);glViewport(0,0,640,480);scene.render(0,640,480);glFinish();if(frame>=60)times.push_back(std::chrono::duration<double,std::milli>(Clock::now()-t).count());
  for(auto id:ids){auto* o=scene.findObject(id);require(o&&o->softBody,"body lost during simulation");const auto bounds=o->softBody->GetBounds();for(int a=0;a<3;++a)require(std::isfinite(bounds.first[a])&&std::isfinite(bounds.second[a])&&bounds.second[a]-bounds.first[a]<20,"exploded bounds");}
  if(frame==30||frame==359){std::vector<unsigned char> image(640*480*4);glReadPixels(0,0,640,480,GL_RGBA,GL_UNSIGNED_BYTE,image.data());std::ofstream file(frame==30?"car-soft-start.rgba":"car-soft-end.rgba",std::ios::binary);file.write(reinterpret_cast<const char*>(image.data()),image.size());}
  ui.render();window.swapBuffers();if(frame%60==0)std::cout<<"frame="<<frame<<std::endl;
 }
 std::sort(times.begin(),times.end());std::cout<<"360 frames avg_ms="<<std::accumulate(times.begin(),times.end(),0.)/times.size()<<" p95_ms="<<times[times.size()*95/100]<<" readbacks="<<SoftBody::readbackStats().calls<<std::endl;
 for(auto id:ids)require(scene.findObject(id)->softBody->GetBounds().first.y>-.25f,"soft body penetrated the ground");
 require(glGetError()==GL_NO_ERROR,"GL error");
 const auto renderReadbacks=SoftBody::readbackStats().calls;
 float attachmentError=0;for(auto id:ids)attachmentError=std::max(attachmentError,scene.findObject(id)->softBody->AssemblyError());
 std::cout<<"attachment_max_error="<<attachmentError<<std::endl;require(attachmentError<.03f,"soft assembly seams separated");
 require(renderReadbacks==0,"normal imported rendering must not read back GPU geometry");
 // Compare compute output with CPU barycentric skinning, and exercise edits.
 auto* probe=scene.findObject(ids.front());probe->softBody->SetStatic(true);auto transform=probe->transform();transform.position.y+=1;transform.scale*=1.2f;probe->setTransform(transform);probe->softBody->Sync();
 std::vector<glm::vec4> gpu(probe->softBody->GetRenderVertices().size());gl::BindBuffer(0x8F36,probe->softBody->GetMesh().gpuPositions());GpuCompute::load<void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*)>("glGetBufferSubData")(0x8F36,0,gpu.size()*sizeof(glm::vec4),gpu.data());gl::BindBuffer(0x8F36,0);
 probe->softBody->RefreshCpuGeometry();const auto& cpu=probe->softBody->GetRenderVertices();for(std::size_t i=0;i<gpu.size();++i)require(glm::length(glm::vec3(gpu[i])-cpu[i].position)<.001f,"GPU/CPU imported deformation mismatch");probe->softBody->SetStatic(false);
 std::cout<<"PASS GPU/CPU embedding parity, static toggle, translate and scale"<<std::endl;
 const auto sample=ids.front();const auto saved=EditorState::object(*scene.findObject(sample));scene.destroyObject(sample);EditorState::restoreObject(scene,sample,saved);require(bool(scene.findObject(sample)->softBody),"soft restore failed");
 ui.beginFrame();scene.update(1.f/60);scene.render(0,640,480);ui.render();window.swapBuffers();require(glGetError()==GL_NO_ERROR,"restored GL error");
 std::vector<EditorState::ObjectData> assemblySaved;for(auto id:ids)assemblySaved.push_back(EditorState::object(*scene.findObject(id)));
 for(auto id:ids)scene.destroyObject(id);
 require(scene.editorPhysicsWorld()->GetScene().getNbDeformableVolumes()==0,"deleted assembly actors remain active");
 for(std::size_t i=ids.size();i-->0;)EditorState::restoreObject(scene,ids[i],assemblySaved[i]);
 std::size_t restoredBonds=0;for(auto id:ids){const auto count=scene.findObject(id)->softBody->AssemblyBondCount();require(count>0,"undo lost assembly connections");restoredBonds+=count;}
 require(restoredBonds==bonds,"undo changed assembly graph");std::cout<<"PASS whole assembly delete and reverse-order undo retain all bonds"<<std::endl;
 for(auto id:ids)scene.destroyObject(id);EditorState::restoreObject(scene,carId,before);require(scene.findObject(carId)->assembly&&scene.objectCount()==originalCount,"rigid restore failed");
 std::cout<<"PASS restore soft / restore rigid; simulation finite; material slots preserved"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
