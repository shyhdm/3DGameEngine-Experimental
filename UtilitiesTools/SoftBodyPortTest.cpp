#include "Core/Application.h"
#include "Scene/StandardScene.h"
#include <fstream>
#include <iostream>
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}

// Physical regression: moving a grasp target must lift the whole body at every
// selectable precision, including a large body and an explicit mass override.
void highPrecisionDragRegression(){
 struct Case{engine::ModelType model;unsigned resolution;float scale,mass;};
 const Case cases[]={
  {engine::ModelType::Box,4,1,0},{engine::ModelType::Box,6,1,0},{engine::ModelType::Box,10,1,0},
  {engine::ModelType::Sphere,4,1,0},{engine::ModelType::Sphere,6,1,0},{engine::ModelType::Sphere,10,1,0},
  {engine::ModelType::Box,10,8.75f,0},{engine::ModelType::Sphere,10,1,9}
 };
 for(const auto& test:cases){
  using namespace physx;
  engine::PhysicsWorld world(true);
  engine::physics_detail::Owner<PxMaterial> material(world.GetPhysics().createMaterial(.6f,.5f,.15f));
  engine::physics_detail::Owner<PxRigidStatic> floor(world.GetPhysics().createRigidStatic(PxTransform(PxVec3(0,-.5f,0))));
  auto* shape=world.GetPhysics().createShape(PxBoxGeometry(20,.5f,20),*material,true);floor->attachShape(*shape);shape->release();world.GetScene().addActor(*floor);
  engine::SoftBody body(world,test.model,{0,test.scale*.5f+.5f,0},{0,0,0},test.scale,test.mass,test.resolution);
  const auto step=[&]{world.Update(1.f/60,[&](float dt){body.UpdateDrag(dt);});};
  for(int frame=0;frame<90;++frame)step();
  const auto initial=body.GetPosition();const auto origin=initial+glm::vec3(0,test.scale+2,0);float distance=100;
  require(body.Raycast(origin,{0,-1,0},distance),"High-precision soft surface could not be picked");
  body.BeginDrag(origin,{0,-1,0},distance);require(body.IsDragging(),"High-precision soft attachment did not start");
  for(int frame=0;frame<240;++frame){body.MoveDrag(origin+glm::vec3(0,3.f*std::min(1.f,float(frame)/90),0),{0,-1,0});step();}
  const auto final=body.GetPosition();const auto lift=final.y-initial.y;
  std::cout<<"Drag model="<<static_cast<int>(test.model)<<" precision="<<test.resolution<<" scale="<<test.scale<<" mass="<<body.GetMass()<<" lift="<<lift<<std::endl;
  require(std::isfinite(final.x)&&std::isfinite(final.y)&&std::isfinite(final.z)&&lift>2.f&&lift<4.f,"Soft drag failed to lift the body after increasing precision");
  body.StopDrag();require(world.GetScene().getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC)==0&&world.GetScene().getNbConstraints()==0,"High-precision drag leaked anchor or joint");
  for(int frame=0;frame<30;++frame)step();
  require(body.GetPosition().y<final.y-.2f,"Released high-precision body did not fall");
 }
 std::cout<<"PASS high-precision drag lift/release: box/sphere at 4/6/10, large scale and explicit mass"<<std::endl;
}


void softGridDepthRegression(){
 engine::PhysicsWorld world(true);engine::SoftBody body(world,engine::ModelType::Box,{0,0,0},{0,0,0},1,10,10);
 engine::PhysicsDebugRenderer debug;engine::Shader fill;
 fill.loadSource(R"GLSL(
#ifdef VERTEX_SHADER
layout(location=0) in vec3 position;uniform mat4 vp;
void main(){gl_Position=vp*vec4(position,1);}
#endif
#ifdef FRAGMENT_SHADER
out vec4 color;void main(){color=vec4(0,0,0,1);}
#endif
)GLSL");
 const auto vp=glm::perspective(glm::radians(45.f),1.f,.1f,20.f)*glm::lookAt(glm::vec3(2,1.5f,3),glm::vec3(0),glm::vec3(0,1,0));
 glViewport(0,0,256,256);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
 const auto clear=[](double depth){glDepthMask(GL_TRUE);glClearDepth(depth);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);};
 const auto countGreen=[] {
  std::vector<unsigned char> pixels(256*256*4);glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  std::size_t count=0;for(std::size_t i=0;i<pixels.size();i+=4)if(pixels[i+1]>200&&pixels[i]<130&&pixels[i+2]<150)++count;return count;
 };
 engine::SoftBody::resetReadbackStats();
 clear(0);debug.DrawSoft(body.GetMesh(),vp);const auto hidden=countGreen();
 require(hidden==0,"Soft grid rendered through a closer occluder");
 clear(1);debug.DrawSoft(body.GetMesh(),vp);const auto all=countGreen();
 require(all>100,"Soft grid disappeared with unoccluded depth");
 clear(1);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);fill.use();fill.setMatrix4("vp",vp);body.GetMesh().bindSkin(fill);body.GetMesh().draw();
 // The overlay must enforce occlusion even if the preceding pass disabled depth.
 glDisable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glDepthFunc(GL_GREATER);glEnable(GL_CULL_FACE);
 glDisable(GL_POLYGON_OFFSET_LINE);glPolygonOffset(2,3);
 debug.DrawSoft(body.GetMesh(),vp);const auto front=countGreen();
 require(front>100&&front<all*.95,"Soft grid failed to hide back-side edges or lost visible surface edges");
 GLint depthFunc=0;GLboolean write=GL_FALSE;GLfloat factor=0,units=0;
 glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&factor);glGetFloatv(GL_POLYGON_OFFSET_UNITS,&units);
 require(!glIsEnabled(GL_DEPTH_TEST)&&glIsEnabled(GL_CULL_FACE)&&!glIsEnabled(GL_POLYGON_OFFSET_LINE)&&write&&depthFunc==GL_GREATER&&factor==2&&units==3,"Soft grid leaked depth/cull/offset state");
 require(engine::SoftBody::readbackStats().calls==0,"Soft grid depth handling forced CPU geometry readback");
 require(glGetError()==GL_NO_ERROR,"OpenGL error in soft grid depth regression");
 std::cout<<"PASS soft grid occlusion: hidden="<<hidden<<" visible="<<front<<" unoccluded="<<all<<"; state restored; zero CPU readback"<<std::endl;
 engine::gl::UseProgram(0);engine::gl::BindVertexArray(0);glClearDepth(1);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glPolygonOffset(0,0);glViewport(0,0,900,700);
}

int main(int argc,char** argv)try {
 require(argc==3,"scratch and assets directories required");std::filesystem::path out=argv[1],assets=argv[2];std::filesystem::create_directories(out);
 engine::WindowConfig config;config.width=900;config.height=700;config.visible=false;config.vsync=false;engine::Window window(config);engine::ImGuiSystem ui(window);
 std::cout<<"GPU "<<glGetString(GL_RENDERER)<<std::endl;
 highPrecisionDragRegression();
 softGridDepthRegression();
 {std::ofstream(out/"empty.lua")<<"function on_start() end";}
 {
 engine::StandardScene scene(engine::ShaderAssets::lighting(assets/"Shaders"),out/"empty.lua",true);scene.onEnter();
 engine::PhysicsSettings settings;settings.useGpu=true;scene.configurePhysics(settings);
 scene.spawnPrefab("Ground",{0,0,0},20);
 auto* world=scene.editorPhysicsWorld();
 for(int model=0;model<8;++model){
  auto* object=scene.spawnSoftBody(static_cast<engine::ModelType>(model),{0,3,0},{0,0,0},1,10);const auto id=object->id();auto& body=*object->softBody;
  auto* flowProxy=body.GetFlowCollider();require(flowProxy&&flowProxy==body.GetFlowCollider()&&!flowProxy->getScene(),"Source Flow proxy must be lazy, reused and outside FEM scene");
  body.SetMaterial(.6f,.22f);require(std::abs(body.GetPhysicalMaterial().getYoungsModulus()-60000.f)<1,"Soft stiffness did not reach PhysX");body.SetMaterial(.2f,.35f);
  body.SetSimulationSettings(16,true);require(!body.GetActor().getDeformableBodyFlags().isSet(physx::PxDeformableBodyFlag::eDISABLE_SELF_COLLISION),"Self collision flag did not apply");
  auto state=body.capture();double mass=0;for(const auto& p:state.simulation)if(p.w>0)mass+=1/p.w;
  require(std::abs(mass-10)<.01,"Soft projectile mass differs from requested kg");
  const auto initial=body.GetPosition();const auto revision=body.GetMesh().geometryRevision();
  const auto shapeSize=[](const engine::SoftBody& b){double sum=0;for(const auto& v:b.GetMesh().vertices()){auto d=v.position-b.GetPosition();sum+=glm::dot(d,d);}return sum/b.GetMesh().vertices().size();};
  const double initialShape=shapeSize(body);double deformation=0;
  for(int i=0;i<150;++i){scene.update(1.f/60);deformation=std::max(deformation,std::abs(shapeSize(body)-initialShape));}
  require(deformation>1e-5,"FEM body moved but did not deform");
  const auto position=body.GetPosition();require(std::isfinite(position.y)&&position.y<initial.y-.2f&&position.y>-.5f,"Soft body did not fall and collide with ground");
  require(body.GetMesh().geometryRevision()>revision,"Deformation did not reach engine geometry");
  scene.setDebugOptions(false,true);auto paused=body.capture();for(int i=0;i<3;++i)scene.update(1.f/60);auto held=body.capture();
  require(paused.simulation.size()==held.simulation.size()&&memcmp(paused.simulation.data(),held.simulation.data(),held.simulation.size()*sizeof(physx::PxVec4))==0,"Global pause failed to stop soft body");scene.setDebugOptions(false,false);
  auto snapshot=engine::EditorState::object(*object);const auto graphicsBefore=engine::SoftGpuBuffer::liveBuffers();scene.destroyObject(id);require(engine::SoftGpuBuffer::liveBuffers()+1==graphicsBefore,"Undo retention kept deleted OpenGL resources alive");require(world->GetScene().getNbDeformableVolumes()==0,"Deleted soft body remains in simulation");
  engine::EditorState::restoreObject(scene,id,snapshot);require(world->GetScene().getNbDeformableVolumes()==1,"Undo did not restore soft actor");
  auto* restored=scene.findObject(id);require(restored&&restored->softBody,"Undo lost soft-body component");
  auto restoredState=restored->softBody->capture();
  restored->softBody->SetTransform(restored->softBody->GetPosition()+glm::vec3(2,1,0),{0,30,0},glm::vec3(1.5f));
  auto scaled=restored->softBody->capture();double scaledMass=0;for(const auto& p:scaled.simulation)if(p.w>0)scaledMass+=1/p.w;require(std::abs(scaledMass-10)<.01,"Scale changed projectile mass");restored->softBody->restore(restoredState);
  scene.destroyObject(id);snapshot={};require(world->GetScene().getNbDeformableVolumes()==0,"Soft actor leaked after undo/delete");
  std::cout<<"PASS model "<<model<<": mass, fall/contact, mesh update, global pause, delete/undo"<<std::endl;
 }
 // Lua is the game-facing creation/control interface.
 {std::ofstream(out/"lua-soft.lua")<<"function on_start() id=assert(scene.spawn_soft('Sphere',0,3,0,1,7));assert(scene.set_velocity(id,1,0,0));assert(scene.set_mass(id,9));assert(scene.set_physics(id,{stiffness=0.4,poisson_ratio=0.25}));end";}
 require(scene.loadScript(out/"lua-soft.lua"),scene.scriptError().c_str());
 require(world->GetScene().getNbDeformableVolumes()==1,"Lua creation failed");
 auto* sphere=scene.objects().back().get();require(std::abs(sphere->softBody->GetBaseStiffness()-.4f)<.0001f&&std::abs(sphere->softBody->GetPhysicalMaterial().getPoissons()-.25f)<.0001f,"Lua soft physical material did not apply");auto p=sphere->softBody->GetPosition();sphere->softBody->BeginDrag(p+glm::vec3(0,.3f,0));sphere->softBody->MoveDrag(p+glm::vec3(0,1,0));for(int i=0;i<30;++i)scene.update(1.f/60);sphere->softBody->StopDrag();
 std::cout<<"PASS Lua spawn/velocity/mass and soft drag attachment lifecycle"<<std::endl;
 // Source mouse interaction: soft attachment to an anchor, not a rigid mouse joint on the soft actor.
 {
  using namespace physx;
  auto& soft=*sphere->softBody;
  const auto actorsBefore=world->GetScene().getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC);
  const auto constraintsBefore=world->GetScene().getNbConstraints();
  const auto origin=soft.GetPosition()+glm::vec3(0,2,0);float hitDistance=100;
  require(soft.Raycast(origin,{0,-1,0},hitDistance),"Source soft surface raycast missed");
  soft.BeginDrag(origin,{0,-1,0},hitDistance);
  require(soft.IsDragging(),"Source attachment did not begin");
  require(world->GetScene().getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC)==actorsBefore+1,"Soft drag must create one hidden rigid anchor");
  require(world->GetScene().getNbConstraints()==constraintsBefore+1,"Soft drag anchor must have one D6 joint");
  std::vector<PxConstraint*> constraints(world->GetScene().getNbConstraints());world->GetScene().getConstraints(constraints.data(),static_cast<PxU32>(constraints.size()));
  PxU32 type=0;auto* joint=static_cast<PxD6Joint*>(constraints.back()->getExternalReference(type));
  require(joint!=nullptr,"Cannot inspect drag joint");
  auto drive=joint->getDrive(PxD6Drive::eX);
  require(drive.stiffness==120&&drive.damping==22&&drive.forceLimit==PX_MAX_F32&&drive.flags.isSet(PxD6JointDriveFlag::eACCELERATION),"Source soft drive parameters changed");
  const auto before=joint->getLocalPose(PxJointActorIndex::eACTOR0).p;
  soft.MoveDrag(origin+glm::vec3(1,0,0),{0,-1,0});
  require((joint->getLocalPose(PxJointActorIndex::eACTOR0).p-before).magnitudeSquared()==0,"Mouse input must only store desired target");
  soft.UpdateDrag(0);
  require((joint->getLocalPose(PxJointActorIndex::eACTOR0).p-before).magnitudeSquared()==0,"Invalid dt must not update source drag");
  scene.update(1.f/60);
  require((joint->getLocalPose(PxJointActorIndex::eACTOR0).p-before-PxVec3(1,0,0)).magnitude()<.0001f,"Physics step did not apply source target");
  soft.StopDrag();
  require(!soft.IsDragging()&&world->GetScene().getNbActors(PxActorTypeFlag::eRIGID_DYNAMIC)==actorsBefore&&world->GetScene().getNbConstraints()==constraintsBefore,"Soft release leaked anchor or joint");
  require(soft.GetActor().getWakeCounter()>=.39f,"Source release did not wake soft body");
  // Original frame timing discards elapsed time above one step.
  const auto revisionBefore=engine::PhysicsWorld::CurrentFrameTiming().steps;
  scene.update(.2f);
  require(engine::PhysicsWorld::CurrentFrameTiming().steps==revisionBefore+1,"Soft world no longer follows source single-step time clamp");
  std::cout<<"PASS source soft raycast/anchor/drive/deferred target/physics step/release/timing"<<std::endl;
 }

 // The real launcher exercises both branches and all selectable models.
 engine::PhysicsLauncher launcher;scene.camera()->position={0,3,6};scene.camera()->lookAt({0,3,0});
 for(int kind=0;kind<2;++kind)for(int model=0;model<8;++model){settings.projectileType=kind;settings.projectile=model;auto before=scene.objectCount();require(launcher.fire(scene,settings),launcher.error().c_str());require(scene.objectCount()==before+1,"Launcher did not create one object");auto* shot=scene.objects().back().get();require(kind?bool(shot->softBody):bool(shot->body),"Launcher created wrong body type");scene.destroyObject(shot->id());}
 std::cout<<"PASS actual launcher: both types, eight models"<<std::endl;
 {
  const glm::vec3 colors[]={{.75f,.18f,.10f},{.55f,.60f,.65f},{.12f,.35f,.85f},{.16f,.60f,.28f},{.85f,.55f,.12f},{.55f,.22f,.75f},{.12f,.65f,.65f}};
  const glm::vec2 surfaces[]={{.25f,32},{.05f,8},{.65f,96},{.20f,24},{.15f,16},{.45f,64},{.50f,64}};
  for(int model=0;model<7;++model){
   auto* source=scene.spawnSoftBody(static_cast<engine::ModelType>(model),{0,4,0},{0,0,0},1,0);
   require(source->meshRenderer->color==colors[model]&&source->meshRenderer->surface==surfaces[model],"Source model material palette changed");
   const auto state=source->softBody->capture();double mass=0;for(const auto& v:state.simulation)if(v.w>0)mass+=1/v.w;
   require(std::abs(mass-source->softBody->GetMass())<.02,"Density-derived mass not exposed to engine");
   require(model!=0||std::abs(mass-100)<.1,"Source unit cube density must be 100 kg/m3");
   scene.destroyObject(source->id());
  }
  std::cout<<"PASS seven source model colors/surfaces and density-derived soft mass"<<std::endl;
  auto* paused=scene.spawnSoftBody(engine::ModelType::Box,{0,4,0},{0,0,0},1,0);
  paused->softBody->BeginDrag({0,4.3f,0});scene.setDebugOptions(false,true);scene.update(1.f/60);
  require(!paused->softBody->IsDragging(),"Global pause did not release source soft attachment");
  scene.setDebugOptions(false,false);scene.update(1.f/60);scene.destroyObject(paused->id());
  auto* outside=scene.spawnSoftBody(engine::ModelType::Box,{0,-31,0},{0,0,0},1,0);const auto outsideId=outside->id();
  scene.update(1.f/60);require(!scene.findObject(outsideId),"Source out-of-bounds soft cleanup missing");
  std::cout<<"PASS pause releases attachment and source out-of-bounds cleanup"<<std::endl;
 }

 // Verify the optimization itself, not only physical motion.
 {
 require(scene.loadScript(out/"empty.lua"),scene.scriptError().c_str());scene.spawnPrefab("Ground",{0,0,0},20);
 std::vector<engine::Object::Id> softIds;
 for(int i=0;i<16;++i)softIds.push_back(scene.spawnSoftBody(engine::ModelType::Sphere,{(i%4-1.5f)*1.4f,2,(i/4-1.5f)*1.4f},{0,0,0},1,10)->id());
 scene.camera()->position={7,6,10};scene.camera()->lookAt({0,1,0});
 engine::RenderSettings settings;settings.volumetricFog.enabled=false;settings.bloom.enabled=false;settings.lensFlare.enabled=false;scene.setRenderSettings(settings);
 engine::DrawCalls drawCalls;
 const auto frame=[&](bool debug,bool paused=false){scene.setDebugOptions(debug,paused);ui.beginFrame();drawCalls.beginFrame();scene.update(1.f/60);glViewport(0,0,900,700);scene.render(0,900,700);glFinish();require(glGetError()==GL_NO_ERROR,"OpenGL error in GPU soft-body rendering");drawCalls.endFrame();ui.render();window.swapBuffers();};
 engine::SoftBody::resetReadbackStats();engine::SoftGpuBuffer::resetCounters();engine::SceneInstanceBatches::resetSoftBatchStats();frame(false);
 require(engine::SoftBody::readbackStats().calls==0,"Normal rendering read back CPU geometry");
 auto batches=engine::SceneInstanceBatches::softBatchStats();require(batches.draws>0&&batches.bodies>=batches.draws*8,"Compatible soft meshes were not merged");
 require(engine::SoftGpuBuffer::counters().maps<=3,"Soft buffers were mapped per object");
 engine::SoftGpuBuffer::resetCounters();frame(false,true);require(engine::SoftGpuBuffer::counters().maps==0,"Paused rendering recopied unchanged GPU positions");
 scene.selectHierarchyObjects({softIds[0],softIds[1]});engine::SoftBody::resetReadbackStats();frame(false);frame(true);
 require(engine::SoftBody::readbackStats().calls==0,"Selection mask/collision overlay forced CPU readback");scene.selectObject(nullptr);
 auto* picked=scene.findObject(softIds[0]);auto origin=picked->softBody->GetPosition()+glm::vec3(0,4,0);float distance=20;glm::vec3 normal;
 engine::SoftBody::resetReadbackStats();require(picked->softBody->GetMesh().raycast(glm::mat4(1),origin,{0,-1,0},distance,normal),"Lazy soft surface could not be picked");
 require(engine::SoftBody::readbackStats().calls==0,"GPU picking downloaded the CPU surface");const float firstDistance=distance;distance=20;
 require(picked->softBody->GetMesh().raycast(glm::mat4(1),origin,{0,-1,0},distance,normal)&&std::abs(distance-firstDistance)<1e-4f,"Repeated GPU picking changed the current hit");
 require(engine::SoftBody::readbackStats().calls==0,"Repeated GPU picking downloaded CPU geometry");
 require(!picked->softBody->GetVertices().empty()&&engine::SoftBody::readbackStats().calls==1,"Explicit CPU geometry access did not refresh the surface");
 picked->softBody->GetVertices();require(engine::SoftBody::readbackStats().calls==1,"Repeated CPU access redownloaded unchanged geometry");
 for(int i=0;i<16;++i)scene.findObject(softIds[i])->meshRenderer->color=i<8?glm::vec3(.8f,.1f,.1f):glm::vec3(.1f,.3f,.8f);
 engine::SoftBody::resetReadbackStats();frame(false);require(engine::SoftBody::readbackStats().calls==0,"Material regrouping read back GPU data");
 for(int i=0;i<4;++i)scene.findObject(softIds[i])->meshRenderer->material.transmission=1;
 engine::SoftBody::resetReadbackStats();frame(false);require(engine::SoftBody::readbackStats().calls==0,"Transparent soft draws forced CPU readback");
 for(int i=0;i<4;++i)scene.findObject(softIds[i])->meshRenderer->material.transmission=0;
 auto saved=engine::EditorState::object(*scene.findObject(softIds[0]));scene.destroyObject(softIds[0]);engine::SoftBody::resetReadbackStats();frame(false);engine::EditorState::restoreObject(scene,softIds[0],saved);engine::SoftBody::resetReadbackStats();frame(false);
 require(engine::SoftBody::readbackStats().calls==0,"Delete/undo batch rebuild read back geometry");
 std::cout<<"PASS zero readback: raster, outlines, collision overlay, material edits, delete/undo; batched GPU maps; unchanged-frame skip; lazy picking"<<std::endl;
 }
 // Verify deforming geometry reaches the normal renderer and collision overlay.
 require(scene.loadScript(out/"empty.lua"),scene.scriptError().c_str());scene.spawnPrefab("Ground",{0,0,0},20);
 scene.spawnSoftBody(engine::ModelType::Box,{-1,1.4f,0},{0,-5,0},1.4f,10);scene.spawnSoftBody(engine::ModelType::Sphere,{1,1.8f,0},{0,-4,0},1.4f,10);
 scene.camera()->position={4,3,6};scene.camera()->lookAt({0,.6f,0});for(int i=0;i<60;++i)scene.update(1.f/60);
 engine::RenderSettings render;render.volumetricFog.enabled=false;render.bloom.enabled=false;render.lensFlare.enabled=false;scene.setRenderSettings(render);scene.setDebugOptions(false,true);
 engine::DrawCalls calls;
 for(int frame=0;frame<2;++frame){ui.beginFrame();calls.beginFrame();glViewport(0,0,900,700);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);scene.setDebugOptions(frame==1,true);scene.render(0,900,700);glFinish();
  std::vector<unsigned char> pixels(900*700*4);glReadPixels(0,0,900,700,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream f(out/(frame?"soft-collision.rgba":"soft-render.rgba"),std::ios::binary);f.write((const char*)pixels.data(),pixels.size());
  require(glGetError()==GL_NO_ERROR,"OpenGL error drawing deformed geometry");calls.endFrame();ui.render();window.swapBuffers();}
 std::cout<<"PASS deformed mesh rendering and collision overlay"<<std::endl;
 // Capture the actual ImGui panel for layout QA.
 settings.projectileType=1;settings.middleLaunch=true;settings.collisionGrid=true;
 for(int frame=0;frame<3;++frame){ui.beginFrame();ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({360,600});ImGui::Begin("Soft-body settings");ImGui::SetNextItemOpen(true,ImGuiCond_Always);
   ImGui::PushID("PhysicsConfig");ImGui::GetStateStorage()->SetInt(ImGui::GetID("发射"),1);ImGui::PopID();engine::PhysicsConfig::draw(settings,false);ImGui::End();glViewport(0,0,900,700);glClearColor(.09f,.12f,.16f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);ui.render();glFinish();
   if(frame==2){std::vector<unsigned char> pixels(900*700*4);glReadPixels(0,0,900,700,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream f(out/"settings.rgba",std::ios::binary);f.write((const char*)pixels.data(),pixels.size());}window.swapBuffers();}
 }
 {engine::PhysicsWorld cpu(false);bool rejected=false;try{engine::SoftBody b(cpu,engine::ModelType::Box,{0,3,0},{0,0,0},1,10);}catch(const std::exception&){rejected=true;}require(rejected,"Soft body incorrectly accepted CPU physics");}
 std::cout<<"PASS CPU rejection and GPU scene cleanup"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
