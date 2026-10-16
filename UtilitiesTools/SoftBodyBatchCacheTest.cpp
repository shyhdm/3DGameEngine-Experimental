#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include <fstream>
#include <iostream>

void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv)try{
 using namespace engine;
 require(argc==3,"scratch and assets required");const std::filesystem::path out=argv[1],assets=argv[2];
 std::filesystem::create_directories(out);std::ofstream(out/"empty.lua")<<"function on_start() end";
 WindowConfig config;config.visible=false;config.vsync=false;Window window(config);
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),out/"empty.lua",true);scene.onEnter();
 PhysicsSettings settings;settings.useGpu=true;scene.configurePhysics(settings);
 auto* ground=scene.spawnPrefab("Ground",{0,0,0},20);
 std::vector<Object*> objects;
 for(int i=0;i<16;++i)objects.push_back(scene.spawnSoftBody(ModelType::Box,{float(i%4)*1.2f,4,float(i/4)*1.2f},{0,0,0},1,0));
 Graphics graphics;SceneInstanceBatches batches;
 const auto make=[](Object* object){SceneMeshDraw draw;draw.object=object;draw.mesh=&object->softBody->GetMesh();draw.settings=&object->meshRenderer->material;draw.color=object->meshRenderer->color;draw.canInstance=true;return draw;};
 std::vector<SceneMeshDraw> draws;
 const auto refresh=[&]{draws.clear();for(auto* object:objects)draws.push_back(make(object));};refresh();
 std::size_t submits=0,vertices=0;
 const auto draw=[&](bool shadow=false,bool ray=false){submits=vertices=0;batches.draw(graphics,draws,shadow,[&](const SceneMeshDraw& item,GpuDrawBatch*,std::string_view){++submits;vertices+=item.mesh->vertexCount();},ray);require(glGetError()==GL_NO_ERROR,"GL error during cached soft submission");};
 SoftBody::resetReadbackStats();SceneInstanceBatches::resetSoftBatchStats();draw();draw(true);
 require(submits==1,"Compatible soft bodies did not merge");
 require(SceneInstanceBatches::softBatchStats().planBuilds==2,"Main/shadow plans were not independent");
 SceneInstanceBatches::resetSoftBatchStats();
 for(int i=0;i<30;++i){scene.update(1.f/60);refresh();draw();draw(true);}
 auto stats=SceneInstanceBatches::softBatchStats();
 require(stats.planBuilds==0&&stats.planReuses==60&&stats.orderTests==0,"Stable moving bodies rebuilt their batch plans");
 SoftGpuBuffer::resetCounters();draw();draw(true);require(SoftGpuBuffer::counters().maps==0,"Unchanged geometry was recopied");
 std::cout<<"PASS 60 moving main/shadow submissions: zero regrouping, zero crossing tests; unchanged GPU sync skipped\n";

 objects[0]->meshRenderer->material.roughness=.73f;draw();require(submits==2,"In-place material edit reused an incompatible group");
 require(SceneInstanceBatches::softBatchStats().planBuilds==1,"Material edit did not invalidate plan");
 objects[0]->meshRenderer->material.roughness=objects[1]->meshRenderer->material.roughness;draw();require(submits==1,"Restored material did not merge");
 draws[0].canInstance=false;draw();require(submits==2,"Special render path was merged");refresh();draw();
 draws.erase(draws.begin());draw();require(submits==1,"Visibility change broke batching");refresh();draw();
 const auto builds=SceneInstanceBatches::softBatchStats().planBuilds;draw(false,true);
 require(submits==objects.size()&&SceneInstanceBatches::softBatchStats().planBuilds==builds,"Ray inputs lost per-object identity");
 std::cout<<"PASS material edits, visibility, special paths, ray-input identity\n";

 // Preserve an object ID while replacing the body with a denser surface.
 const auto oldVertices=vertices;objects[0]->softBody=std::make_unique<SoftBody>(*scene.editorPhysicsWorld(),ModelType::Sphere,glm::vec3(0,4,0),glm::vec3(0),1,0,10);
 refresh();draw();std::size_t expected=0;for(auto* object:objects)expected+=object->softBody->GetRenderVertices().size();
 require(vertices==expected&&vertices!=oldVertices,"Same-ID topology replacement retained stale merged buffers");
 const auto removed=objects.back()->id();objects.pop_back();scene.destroyObject(removed);refresh();draw();
 objects.push_back(scene.spawnSoftBody(ModelType::Box,{0,4,0},{0,0,0},1,0));refresh();draw();
 std::cout<<"PASS precision/model replacement under same ID, deletion and addition\n";

 // A soft batch may cross a disjoint rigid draw, but must split as soon as
 // that draw overlaps the later member. Moving away must allow merging again.
 draws={make(objects[1]),make(objects[2])};draws[1].matrix=glm::mat4(1);
 auto obstacle=draws[1];obstacle.object=ground;obstacle.canInstance=false;obstacle.matrix=glm::translate(glm::mat4(1),glm::vec3(30,0,0));
 draws.insert(draws.begin()+1,obstacle);draw();require(submits==2,"Disjoint intervening geometry prevented valid merge");
 SceneInstanceBatches::resetSoftBatchStats();draw();require(SceneInstanceBatches::softBatchStats().planReuses==1,"Stable crossing plan not reused");
 draws[1].matrix=glm::mat4(1);draw();require(submits==3,"Moving blocker did not invalidate cached merge");
 draws[1].matrix=glm::translate(glm::mat4(1),glm::vec3(30,0,0));draw();require(submits==2,"Removed blocker did not restore merge");
 require(SoftBody::readbackStats().calls==0,"Batch planning forced CPU geometry readback");
 batches.clear();SceneInstanceBatches::resetSoftBatchStats();draw();require(SceneInstanceBatches::softBatchStats().planBuilds==1,"Clear retained stale plan");
 std::cout<<"PASS moving overlap/blocker invalidation, clear, zero CPU geometry readback\n";
 {
  SceneInstanceBatches shared;
  std::vector<const Object*> all(objects.begin(),objects.end());
  SoftGpuBuffer::resetCounters();SceneInstanceBatches::resetSoftBatchStats();shared.prepareSoftBodies(all);
  require(SoftGpuBuffer::counters().maps==1,"Shared soft storage did not update in one map");
  Shader shader;shader.loadSource(R"GLSL(
#ifdef VERTEX_SHADER
layout(location=0) in vec3 position;uniform mat4 vp;
uniform bool softGpu;uniform samplerBuffer softPositions;uniform usamplerBuffer softRanges;uniform usamplerBuffer softFaces;
out vec3 n;
void main(){uvec2 range=texelFetch(softRanges,gl_VertexID).rg;vec3 sum=vec3(0);
 for(uint j=0u;j<range.y;++j){int offset=int(range.x+j*3u);int a=int(texelFetch(softFaces,offset).r),b=int(texelFetch(softFaces,offset+1).r),c=int(texelFetch(softFaces,offset+2).r);sum+=cross(texelFetch(softPositions,b).xyz-texelFetch(softPositions,a).xyz,texelFetch(softPositions,c).xyz-texelFetch(softPositions,a).xyz);}
 n=dot(sum,sum)>1e-16?normalize(sum):vec3(0,1,0);gl_Position=vp*vec4(position,1);}
#endif
#ifdef FRAGMENT_SHADER
in vec3 n;out vec4 color;void main(){color=vec4(normalize(n)*.5+.5,1);}
#endif
)GLSL");
  const auto vp=glm::perspective(glm::radians(55.f),1.f,.1f,60.f)*glm::lookAt(glm::vec3(8,10,12),glm::vec3(2,3,2),glm::vec3(0,1,0));
  const auto pixels=[&](std::span<const SceneMeshDraw> input,bool merged,bool shadow){
   glViewport(0,0,256,256);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
   glClearColor(0,0,0,1);glClearDepth(1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);shader.use();shader.setMatrix4("vp",vp);
   if(merged)shared.draw(graphics,input,shadow,[&](const SceneMeshDraw& item,GpuDrawBatch*,std::string_view){item.mesh->bindSkin(shader);item.mesh->draw();});
   else for(const auto& item:input){item.object->softBody->Sync();item.mesh->bindSkin(shader);item.mesh->draw();}
   std::vector<unsigned char> image(256*256*4);glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,image.data());return image;
  };
  refresh();auto mainDraws=draws;std::vector<SceneMeshDraw> shadowDraws(draws.begin()+3,draws.end()-2);
  require(pixels(mainDraws,true,false)==pixels(mainDraws,false,false),"Shared main geometry/normals differ from individual drawing");
  SoftGpuBuffer::resetCounters();
  auto shadowImage=pixels(shadowDraws,true,true);require(SoftGpuBuffer::counters().maps==0,"Different shadow visibility recopied positions");
  require(shadowImage==pixels(shadowDraws,false,true),"Shared shadow subset drew the wrong bodies");
  SoftGpuBuffer::resetCounters();shared.prepareSoftBodies(all);pixels(mainDraws,true,false);pixels(shadowDraws,true,true);
  require(SoftGpuBuffer::counters().maps==0&&SceneInstanceBatches::softBatchStats().sharedSkips>0,"Unchanged full batch update did not skip");
  scene.update(1.f/60);SoftGpuBuffer::resetCounters();shared.prepareSoftBodies(all);pixels(mainDraws,true,false);pixels(shadowDraws,true,true);
  require(SoftGpuBuffer::counters().maps==1,"Main/shadow copied a simulation revision more than once");
  require(SoftBody::readbackStats().calls==0,"Shared views forced CPU geometry readback");
  require(glGetError()==GL_NO_ERROR,"GL error with shared GPU views");
  shared.clear();
  std::cout<<"PASS shared main/shadow positions, distinct visibility, pixel-identical geometry/normals, one map per update, zero unchanged-frame maps\n";
 }
 {
  SoftBody body(*scene.editorPhysicsWorld(),ModelType::Box,{-10,8,0},{0,0,0},1,0,10);
  require(body.editMirrorBytes()==0,"Soft body retained initialization/edit pinned buffers");
  auto saved=body.capture();require(body.editMirrorBytes()==0,"Capture retained temporary pinned buffers");
  body.SetVelocity({.5f,1,0});require(body.editMirrorBytes()==0,"Velocity edit retained pinned buffers");
  body.SetMass(15);require(body.editMirrorBytes()==0,"Mass edit retained pinned buffers");
  body.SetTransform({1,5,1},{15,25,5},glm::vec3(1.25f));require(body.editMirrorBytes()==0,"Transform edit retained pinned buffers");
  body.restore(saved);require(body.editMirrorBytes()==0,"Undo retained pinned buffers");
  const auto restored=body.capture();
  const auto equal=[](const auto& a,const auto& b){return a.size()==b.size()&&std::memcmp(a.data(),b.data(),a.size()*sizeof(physx::PxVec4))==0;};
  require(equal(saved.simulation,restored.simulation)&&equal(saved.velocity,restored.velocity)&&equal(saved.collision,restored.collision)&&equal(saved.rest,restored.rest),"Lazy edit buffers changed restored physical state");
  require(body.editMirrorBytes()==0,"Restored capture retained pinned buffers");
  std::cout<<"PASS zero persistent soft edit mirrors; velocity/mass/transform/undo; exact full-state restoration\n";
 }
 {
  SceneInstanceBatches retained;refresh();const Mesh* first=nullptr;
  retained.draw(graphics,draws,false,[&](const SceneMeshDraw& item,GpuDrawBatch*,std::string_view){first=item.mesh;});
  for(int i=0;i<20;++i)retained.draw(graphics,{},false,[](const SceneMeshDraw&,GpuDrawBatch*,std::string_view){});
  const Mesh* returned=nullptr;retained.draw(graphics,draws,false,[&](const SceneMeshDraw& item,GpuDrawBatch*,std::string_view){returned=item.mesh;});
  require(first==returned,"Off-screen soft batch was discarded after a few passes");
  std::cout<<"PASS soft batch survives 20 off-screen passes\n";
 }
 {
  SceneInstanceBatches rigidBatches;auto mesh=Mesh::cube();
  std::vector<Object*> rigidObjects;
  for(int i=0;i<16;++i)rigidObjects.push_back(scene.spawnPrefab("Cube",{float(i%4),6,float(i/4)},1));
  std::vector<SceneMeshDraw> input;
  for(auto* object:rigidObjects){SceneMeshDraw item;item.object=object;item.mesh=&mesh;item.settings=&object->meshRenderer->material;item.matrix=object->body->GetMatrix();item.canInstance=true;input.push_back(item);}
  GLuint originalBuffer=0;
  rigidBatches.draw(graphics,input,false,[&](const SceneMeshDraw&,GpuDrawBatch* batch,std::string_view){require(batch&&batch->instanceCount()==16,"Rigid bodies were not instanced");originalBuffer=batch->instanceBuffer();});
  for(int i=0;i<20;++i)rigidBatches.draw(graphics,{},false,[](const SceneMeshDraw&,GpuDrawBatch*,std::string_view){});
  rigidBatches.draw(graphics,input,false,[&](const SceneMeshDraw&,GpuDrawBatch* batch,std::string_view){require(batch&&batch->instanceBuffer()==originalBuffer,"Off-screen rigid batch lost persistent GPU instances");});
  for(auto& item:input)item.matrix=glm::translate(glm::mat4(1),glm::vec3(.2f,0,0))*item.matrix;
  rigidBatches.draw(graphics,input,false,[&](const SceneMeshDraw&,GpuDrawBatch* batch,std::string_view){require(batch&&batch->instanceBuffer()==originalBuffer,"Moving rigid bodies recreated instance storage");});
  using ReadBuffer=void(APIENTRY*)(GLenum,std::ptrdiff_t,std::ptrdiff_t,void*);
  const auto readBuffer=reinterpret_cast<ReadBuffer>(glfwGetProcAddress("glGetBufferSubData"));require(readBuffer!=nullptr,"GPU instance verification unavailable");
  std::vector<glm::mat4> uploaded(input.size());GLint previousBuffer=0;glGetIntegerv(gl::ArrayBufferBinding,&previousBuffer);
  gl::BindBuffer(gl::ArrayBuffer,originalBuffer);readBuffer(gl::ArrayBuffer,0,static_cast<std::ptrdiff_t>(uploaded.size()*sizeof(glm::mat4)),uploaded.data());gl::BindBuffer(gl::ArrayBuffer,previousBuffer);
  for(std::size_t i=0;i<input.size();++i)require(uploaded[i]==input[i].matrix,"Persistent rigid instance buffer retained an old transform");
  rigidObjects[0]->name="Renamed rigid";bool renamed=false;
  rigidBatches.draw(graphics,input,false,[&](const SceneMeshDraw&,GpuDrawBatch*,std::string_view names){renamed=names.find("Renamed rigid")!=std::string_view::npos;});require(renamed,"Cached batch labels ignored an object rename");
  rigidBatches.beginFrame();
  const auto submitShared=[&](const SceneMeshDraw&,GpuDrawBatch* batch,std::string_view){require(batch&&batch->instanceBuffer()==originalBuffer,"Main/shadow transforms were not shared");};
  rigidBatches.draw(graphics,input,false,submitShared);rigidBatches.draw(graphics,input,true,submitShared);
  SceneInstanceBatches::resetInstanceBatchStats();
  for(int frame=0;frame<60;++frame){
   rigidBatches.beginFrame();for(auto& item:input)item.matrix[3].x+=.001f;
   rigidBatches.draw(graphics,input,true,submitShared);rigidBatches.draw(graphics,input,false,submitShared);
  }
  auto rigidStats=SceneInstanceBatches::instanceBatchStats();
  require(rigidStats.planBuilds==0&&rigidStats.planReuses==120&&rigidStats.orderTests==0,"Stable moving rigid members rebuilt plans or repeated crossing tests");
  require(rigidStats.uploads==60,"Main/shadow uploaded the same moving transforms more than once per frame");
  require(rigidStats.materialChecks==60*input.size(),"Material validation was repeated across passes");
  std::cout<<"PASS 120 moving rigid submissions: zero regrouping, one material validation and one shared GPU transform upload per frame\n";
  const auto countDraws=[&](std::span<const SceneMeshDraw> visible){std::size_t count=0;rigidBatches.draw(graphics,visible,false,[&](const SceneMeshDraw&,GpuDrawBatch*,std::string_view){++count;});return count;};
  rigidObjects[0]->meshRenderer->material.mappings[13].rotation=.71f;rigidBatches.beginFrame();require(countDraws(input)==2,"Advanced in-place material edit did not split cached rigid group");
  rigidObjects[0]->meshRenderer->material.mappings[13].rotation=0;rigidBatches.beginFrame();require(countDraws(input)==1,"Restored rigid material did not merge");
  input[0].matrix[0]*=-1.f;rigidBatches.beginFrame();require(countDraws(input)==2,"Mirrored instance reused a group with different winding");
  input[0].matrix[0]*=-1.f;rigidBatches.beginFrame();require(countDraws(input)==1,"Restored winding did not merge");
  const auto beforeVisibility=SceneInstanceBatches::instanceBatchStats().planBuilds;countDraws(std::span(input).first(8));
  const auto afterVisibility=SceneInstanceBatches::instanceBatchStats().planBuilds;require(afterVisibility==beforeVisibility+1,"Visibility subset did not get a separate plan");
  for(int i=0;i<20;++i)countDraws({});countDraws(input);countDraws(std::span(input).first(8));
  require(SceneInstanceBatches::instanceBatchStats().planBuilds==afterVisibility,"Off-screen/main visibility changes discarded cached membership");
  std::cout<<"PASS rigid material edits, mirrored winding, distinct visibility and retained membership\n";
  // Reordering the third draw across an overlapping incompatible second draw
  // must still be rejected, even if compatible draws form a later contiguous run.
  auto mixed=std::vector<SceneMeshDraw>(input.begin(),input.begin()+4);
  for(auto& item:mixed)item.matrix=glm::mat4(1);
  mixed[1].color={1,0,0};mixed[2].matrix=glm::translate(glm::mat4(1),glm::vec3(20,0,0));
  std::size_t calls=0;rigidBatches.draw(graphics,mixed,false,[&](const SceneMeshDraw&,GpuDrawBatch*,std::string_view){++calls;});
  require(calls==3,"Rigid batching reordered a later overlapping draw across an incompatible object");
  mixed[2].matrix=glm::mat4(1);rigidBatches.beginFrame();const Object* grouped=nullptr;
  rigidBatches.draw(graphics,mixed,false,[&](const SceneMeshDraw& first,GpuDrawBatch* batch,std::string_view){if(batch)grouped=first.object;});
  require(grouped==mixed[2].object,"Moving overlap did not invalidate cached rigid crossing decisions");

  require(glGetError()==GL_NO_ERROR,"GL error during persistent rigid instancing");
  std::cout<<"PASS rigid instancing, 20 off-screen passes, moving-buffer reuse, rename and mixed-depth order\n";
 }
 {
  PhysicsWorld rigidWorld(false);RigidBodyDesc description;description.position={0,2,0};RigidBody rigid(rigidWorld,description);
  MousePicker picker;require(picker.Begin(rigidWorld,{0,6,0},{0,-1,0}),"Rigid body grab did not start");
  for(int i=0;i<120;++i){picker.Move({0,8,0},{0,-1,0});rigidWorld.Update(1.f/60);}
  require(rigid.GetPosition().y>3,"Rigid body grab failed to lift");picker.Clear();
  const auto released=rigid.GetPosition().y;for(int i=0;i<30;++i)rigidWorld.Update(1.f/60);
  require(rigid.GetPosition().y<released-.1f,"Released rigid body did not fall");
  std::cout<<"PASS rigid grab, lift, release and gravity\n";
 }
 return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<std::endl;return 1;}
