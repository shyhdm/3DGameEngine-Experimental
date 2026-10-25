#include "Core/Window.h"
#include "Editor/SceneArchiveCodec.h"
#include "Editor/EditorHistory.h"
#include "Scripting/LuaScript.h"
#include "Editor/ObjectDuplicator.h"
#include "Editor/PlayerViewSession.h"
#include "Imgui/PlayerMouseInput.h"
#include <iostream>
using namespace engine;
static void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
class TestScene final:public Scene {
public:PhysicsWorld physics{false};~TestScene(){objects_.clear();}void render(float,int,int)override{}PhysicsWorld* editorPhysicsWorld()noexcept override{return &physics;}
 Object* spawnPrefab(std::string_view name,glm::vec3 position,float size,bool)override{if(name!="Cube")return nullptr;RigidBodyDesc d;d.position=position;d.size=glm::vec3(size);return &addObject(std::make_unique<Object>(physics,d,ModelType::Box,glm::vec3(1),"Cube"));}

};
static std::unique_ptr<RigidBody> box(PhysicsWorld& world,glm::vec3 position,glm::vec3 size){RigidBodyDesc d;d.isStatic=true;d.position=position;d.size=size;return std::make_unique<RigidBody>(world,d);}
static void settle(PlayerController& player){for(int i=0;i<90;++i)player.move({},false,1.f/60);check(player.grounded(),"Player did not become grounded");}
int main(int argc,char** argv)try{
 ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={800,600};io.DeltaTime=1.f/60;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);

 {
 PlayerMouseInput gate;
 const auto frame=[&](bool captured,bool down,float wheel=0.f){io.AddMousePosEvent(30,30);io.AddMouseButtonEvent(0,down);if(wheel)io.AddMouseWheelEvent(0,wheel);gate.prepare(captured);gate.filterEvents();ImGui::NewFrame();gate.finish();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({300,200});ImGui::Begin("PlayerMouseGate",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);const bool clicked=ImGui::Button("Control",{100,60});if(captured)check(!ImGui::IsAnyItemActive()&&!ImGui::IsMouseClicked(0)&&io.MouseWheel==0,"Player mouse leaked into ImGui");ImGui::End();ImGui::Render();return clicked;};
 frame(false,false);frame(false,false);frame(false,true);check(ImGui::GetActiveID()!=0,"Mouse gate fixture failed to activate a real ImGui button");
 check(!frame(true,false,2)&&!frame(true,true,-2)&&!frame(true,false),"Captured player click activated an ImGui widget");
 check(!frame(false,true)&&!frame(false,false),"Capture release replayed a stale player click");frame(false,false);frame(false,true);check(frame(false,false),"Releasing player cursor did not restore ImGui interaction");check(!(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"Mouse gate failed to restore ImGui flags");
 }
 for(bool gpu:{false,true}){
 PhysicsWorld world(gpu);auto floor=box(world,{0,-.5f,0},{100,1,100});PlayerController p(world,{}, {0,2,0});settle(p);check(std::abs(p.position().y-.94f)<.07f,"Capsule floor height is wrong");
 auto start=p.position();for(int i=0;i<60;++i)p.move({1,1},false,1.f/60);auto delta=p.position()-start;delta.y=0;check(std::abs(glm::length(delta)-5)<.05f,"Diagonal movement was not normalized");
 float peak=p.position().y;const auto base=peak;p.move({},true,1.f/60);for(int i=0;i<120;++i){p.move({},false,1.f/60);peak=std::max(peak,p.position().y);}check(peak-base>1.0f&&peak-base<1.4f&&p.grounded(),"Jump height or landing failed");
 auto wall=box(world,{p.position().x,2,p.position().z-3},{5,4,.3f});auto before=p.position();for(int i=0;i<120;++i)p.move({0,1},false,1.f/60);check(p.position().z>before.z-2.6f,"Player crossed a wall");
 PlayerController second(world,{}, {20,2,0});settle(second);world.Update(1.f/60);check(second.actor()!=p.actor(),"Multiple players share an actor");
 }
 {
 PhysicsWorld world(false);PlayerControllerSettings settings;settings.gravity=80;PlayerController p(world,settings,{0,10,0});
 const auto fall=[&](float g){world.GetScene().setGravity({0,-g,0});p.setPosition({0,10,0});p.move({},false,.1f);return 10-p.position().y;};
 const float light=fall(4),heavy=fall(16);check(light>.01f&&std::abs(heavy/light-4)<.01f,"Player did not follow changes in world gravity");check(std::abs(fall(0))<.0001f,"World zero gravity was ignored");
 settings.customGravityEnabled=true;settings.gravity=20;p.configure(settings,{0,10,0},{1,1,1});p.move({},false,.1f);check(10-p.position().y>.1f&&p.gravity()==20,"Custom gravity did not override world gravity");
 settings.customGravityEnabled=false;p.configure(settings,{0,10,0},{1,1,1});p.move({},false,.1f);check(std::abs(p.position().y-10)<.0001f,"Disabling custom gravity did not restore world gravity");
 }
 // Property height edits must not fail on the old eye height or push the capsule through the floor.
 for(bool gpu:{false,true}){
 PhysicsWorld world(gpu);auto floor=box(world,{0,-.5f,0},{100,1,100});PlayerController p(world,{}, {0,2,0});settle(p);
 for(float height:{1.f,.71f,3.f,.8f,1.8f}){
  const float foot=p.position().y-p.settings().height*.5f;auto settings=p.settings();settings.height=height;p.editSettings(settings);
  check(std::abs(p.position().y-height*.5f-foot)<.0001f,"Height edit moved the foot plane");check(p.settings().eyeHeight<=height-.029f,"Height edit left the eye outside the capsule");check(p.settings().radius==.35f,"Editing height unexpectedly changed the radius");
  auto mesh=p.surface();float bottom=100,top=-100;for(const auto& v:mesh->vertices){bottom=std::min(bottom,v.position.y);top=std::max(top,v.position.y);}check(std::abs(top-height*.5f)<.0001f&&std::abs(bottom+height*.5f)<.0001f,"Visible capsule height differs from the controller");
  check(p.eye().y>=p.position().y-height*.5f&&p.eye().y<p.position().y+height*.5f,"Eye escaped resized capsule");settle(p);check(std::abs(p.position().y-height*.5f-foot)<.01f,"Resized native collision sank or floated above the floor");
 }
 PlayerController scaled(world,{}, {20,2,0},{2,1,2});settle(scaled);const float foot=scaled.position().y-.9f;auto settings=scaled.settings();settings.height=scaled.minimumHeight(settings.radius);scaled.editSettings(settings);check(std::abs(scaled.position().y-settings.height*.5f-foot)<.0001f,"Scaled height edit moved the feet");settle(scaled);
 const auto before=scaled.position();settings.height=.2f;scaled.editSettings(settings);check(std::abs(scaled.position().y-before.y)<.0001f&&scaled.settings().height>=scaled.minimumHeight(settings.radius),"Height input was not constrained to its legal range");
 settings=scaled.settings();settings.radius=10;settings.skinWidth=10;settings.eyeHeight=30;settings.stepOffset=30;scaled.editSettings(settings);scaled.settings().validate();check(scaled.settings().radius<1&&scaled.settings().skinWidth<=scaled.settings().radius*.5f&&scaled.settings().eyeHeight<=scaled.settings().height&&scaled.settings().stepOffset<=scaled.settings().height,"Related controller inputs escaped their bounds");settle(scaled);
 }
 for(float height:{.2f,.7f}){PhysicsWorld world(false);auto floor=box(world,{0,-.5f,0},{50,1,50});auto step=box(world,{0,height*.5f,-3},{4,height,2});PlayerController p(world,{}, {0,2,0});settle(p);for(int i=0;i<90;++i)p.move({0,1},false,1.f/60);std::cout<<"step="<<height<<" position="<<p.position().z<<','<<p.position().y<<'\n';if(height<.3f)check(p.position().z< -4.5f,"Native CCT failed to climb a valid step");else check(p.position().z> -2,"Native CCT climbed an excessive step");}
 for(float slope:{25.f,60.f}){PhysicsWorld world(false);auto floor=box(world,{0,-.5f,0},{60,1,60});auto& physics=world.GetPhysics();CollisionLibrary library(physics);physics_detail::Owner<physx::PxMaterial> mat(physics.createMaterial(.5f,.5f,0));physics_detail::Owner<physx::PxRigidStatic> ramp(physics.createRigidStatic(physx::PxTransform(physx::PxIdentity)));float h=10*std::tan(glm::radians(slope));const glm::vec3 vertices[]={{-2,0,-2},{8,h,-2},{-2,0,2},{8,h,2}};const std::uint32_t indices[]={0,2,1,1,2,3};library.AttachTriangles(*ramp,{1,1,1},*mat,vertices,indices,false);world.GetScene().addActor(*ramp);PlayerController p(world,{}, {-4,2,0});settle(p);float peak=0;for(int i=0;i<120;++i){p.move({1,0},false,1.f/60);peak=std::max(peak,p.position().y);}std::cout<<"slope="<<slope<<" position="<<p.position().x<<','<<p.position().y<<" peak="<<peak<<'\n';if(slope<45)check(peak>2,"Native slope ascent failed");else check(p.position().x<0,"Native slope limit failed");}
 {
 TestScene scene;auto floor=box(scene.physics,{0,-.5f,0},{50,1,50});EditorHistory history;ImGui::NewFrame();history.beginFrame(&scene);auto& o=scene.createPlayer("玩家",{0,2,0});check(o.meshRenderer->color==glm::vec3(.55f,.15f,.8f),"Player is not purple");const auto playerId=o.id();history.endFrame();ImGui::Render();check(history.undo()&&!scene.findObject(playerId),"Player creation undo failed");check(history.redo()&&scene.findObject(playerId)->player,"Player creation redo failed");const auto worldGravityKey=EditorState::object(*scene.findObject(playerId)).key;auto custom=scene.findObject(playerId)->player->settings();custom.customGravityEnabled=true;scene.findObject(playerId)->player->configure(custom,{0,2,0},{1,1,1});auto data=EditorState::object(*scene.findObject(playerId));check(data.key!=worldGravityKey,"Custom gravity toggle did not change the saved object fingerprint");SceneArchiveCodec writer(&scene.physics),reader(&scene.physics);auto encoded=writer.encode(data);auto restored=reader.decode<EditorState::ObjectData>(encoded);EditorState::restoreObject(scene,playerId,restored);auto* player=scene.findObject(playerId);check(player&&player->player&&player->player->settings()==*data.player,"Player archive roundtrip failed");auto clone=ObjectDuplicator::copy(scene,*player);check(clone->player&&clone->player->actor()!=player->player->actor()&&clone->name==player->name,"Player duplication failed");clone.reset();
 auto& c=scene.createObject("Camera");c.camera=std::make_unique<SceneCamera>();c.camera->position={9,7,12};c.camera->yaw=17;c.camera->pitch=-20;const auto original=*c.camera;PlayerViewSession view;check(view.set(scene,player->id()),"Cannot enter player view");check(glm::length(c.camera->position-player->player->eye())<.001f,"Player camera eye is incorrect");
 Window window;Input input(window);
 const auto uprightKey=EditorState::object(*player).key;
 for(float pitch:{-89.f,-45.f,45.f,89.f}){player->player->pitch=pitch;view.input(scene,input,1.f/60,true,true);const auto pose=player->transform();const auto up=glm::vec3(player->matrix()[1]);check(pose.rotationDegrees.x==0&&pose.rotationDegrees.z==0&&glm::length(up-glm::vec3(0,pose.scale.y,0))<.0001f,"Looking up/down tilted the capsule model");check(c.camera->pitch==pitch,"Separating capsule pose broke camera pitch");check(EditorState::object(*player).key==uprightKey,"Camera pitch dirtied the capsule's saved transform");}
 auto pose=player->transform();pose.position.x+=1;pose.rotationDegrees.x=60;pose.rotationDegrees.z=30;player->setTransform(pose);check(player->player->pitch==89&&player->transform().rotationDegrees.x==0&&player->transform().rotationDegrees.z==0,"Object transform overwrote view pitch or tilted the capsule");player->player->pitch=0;
 view.input(scene,input,1.f/60,false,false);input.beginFrame();shortcut_test::key(window.nativeHandle(),GLFW_KEY_W,0,GLFW_PRESS,0);auto before=player->player->position();for(int i=0;i<30;++i)view.input(scene,input,1.f/60,false,false);check(player->player->position().z<before.z-2,"Player WASD routing failed");input.beginFrame();shortcut_test::key(window.nativeHandle(),GLFW_KEY_W,0,GLFW_RELEASE,0);shortcut_test::key(window.nativeHandle(),GLFW_KEY_ESCAPE,0,GLFW_PRESS,0);view.input(scene,input,1.f/60,false,false);check(!input.cursorCaptured()&&view.active(),"Esc should release mouse while retaining player view");
 const auto pausedCamera=*c.camera;const auto pausedPosition=player->player->position();input.beginFrame();shortcut_test::key(window.nativeHandle(),GLFW_KEY_ESCAPE,0,GLFW_RELEASE,0);shortcut_test::key(window.nativeHandle(),GLFW_KEY_W,0,GLFW_PRESS,0);shortcut_test::key(window.nativeHandle(),GLFW_KEY_SPACE,0,GLFW_PRESS,0);shortcut_test::cursor(window.nativeHandle(),120,70);for(int i=0;i<60;++i)view.input(scene,input,1.f/60,false,false);check(c.camera->position==pausedCamera.position&&c.camera->yaw==pausedCamera.yaw&&c.camera->pitch==pausedCamera.pitch&&player->player->position()==pausedPosition,"Released mouse did not freeze player/camera");check(!view.releaseForEscape()&&view.active(),"Second ESC must fall through to engine close confirmation, not exit player view");
 input.beginFrame();shortcut_test::key(window.nativeHandle(),GLFW_KEY_W,0,GLFW_RELEASE,0);shortcut_test::key(window.nativeHandle(),GLFW_KEY_SPACE,0,GLFW_RELEASE,0);shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,0);view.input(scene,input,1.f/60,false,false);check(input.cursorCaptured()&&view.active(),"Viewport click did not resume player view");check(view.releaseForEscape(),"Resuming player must reset the first-ESC stage");input.beginFrame();shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0);view.input(scene,input,1.f/60,false,false);const auto exitCamera=*c.camera;view.set(scene,0);check(c.camera->position==exitCamera.position&&c.camera->yaw==exitCamera.yaw&&c.camera->pitch==exitCamera.pitch,"Exit moved the scene camera away from the final player view");check(c.camera->nearPlane==original.nearPlane,"Exit did not restore scene projection settings");
 }
 {
 PhysicsWorld world(false);RigidBodyDesc d;d.isStatic=true;d.position={1000,1300,1000};d.size={5000,1,5000};d.terrain=std::make_shared<TerrainData>(129);RigidBody terrain(world,d);PlayerController p(world,{}, {1000,1303,1000});settle(p);check(std::abs(p.position().y-1301.44f)<.1f,"CCT failed on high-elevation large terrain");auto start=p.position();for(int i=0;i<60;++i)p.move({1,0},false,1.f/60);check(p.position().x>start.x+4.9f&&p.grounded(),"CCT failed to traverse large terrain");
 }
 if(argc>1){TestScene scene;auto& camera=scene.createObject("Camera");camera.camera=std::make_unique<SceneCamera>();auto& light=scene.createObject("Light");light.light=std::make_unique<DirectionalLight>();MaterialDefinition standard;standard.settings.id="material.standard";MaterialLibrary::replace({standard});LuaScript script(scene);check(script.load(std::filesystem::path(argv[1])),script.error().c_str());std::size_t players=0,statics=0;for(const auto& o:scene.objects()){if(o->player)++players;if(o->body){check(o->body->GetProperties().isStatic,"PlayerTest obstacle is dynamic");++statics;}}check(players==1&&statics==62,"PlayerTest data did not create expected player/course");check(scene.camera()->farPlane==250,"PlayerTest default camera not applied");
 PlayerController* course=nullptr;for(const auto& o:scene.objects())if(o->player)course=o->player.get();
 const auto walk=[&](glm::vec3 start,int frames){course->setPosition(start);course->yaw=-90;settle(*course);float peak=course->position().y;for(int i=0;i<frames;++i){course->move({0,1},false,1.f/60);peak=std::max(peak,course->position().y);}return std::pair{course->position(),peak};};
 auto low=walk({-16,.94f,12},120);auto high=walk({8,.94f,12},120);check(low.second>1.7f&&high.first.z>9.6f,"PlayerTest staircase collision layout failed");
 auto gentle=walk({-24,.94f,-4},120);auto steep=walk({24,.94f,-4},120);check(gentle.first.z< -11&&gentle.second>1.6f&&steep.first.z> -10,"PlayerTest slope collision layout failed");
 auto narrow=walk({18,.94f,-21},120);auto wide=walk({25,.94f,-21},120);check(narrow.first.z> -24&&wide.first.z< -29,"PlayerTest passage widths failed");
 std::cout<<"PlayerTest course: native controller traversed low steps/gentle slope/wide passage and was blocked by high steps/steep slope/narrow passage; PASS\n";
std::cout<<"PlayerTest JSON: 62 static course objects, one native CCT player, no behavior Lua; PASS\n";}
 ImGui::DestroyContext();
 std::cout<<"PASS native PhysX CCT: gravity/grounding, diagonal speed, jump/landing, walls, step and slope limits, multiple players, archive/copy, FPS input, ESC pause/close routing and retained exit camera pose; CPU/GPU, no window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
