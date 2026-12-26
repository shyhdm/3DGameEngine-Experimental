#pragma once
#include "Scene/Scene.h"
#include "Tools/Input.h"
#include <optional>
namespace engine {
// Runtime-only camera ownership; no camera/player pointers survive object deletion or undo.
class PlayerViewSession final {
public:
 Object::Id active()const noexcept{return player_;}
 const SceneCamera* sourceCamera()const noexcept{return saved_?&*saved_:nullptr;}
 bool mouseCaptured()const noexcept{return player_&&capture_;}
 bool set(Scene& scene,Object::Id id){
  if(!id){if(saved_)if(auto* o=scene.findObject(camera_);o&&o->camera){const auto position=o->camera->position;const auto yaw=o->camera->yaw,pitch=o->camera->pitch,roll=o->camera->roll;const bool debugGrid=o->camera->debugGrid;*o->camera=*saved_;o->camera->debugGrid=debugGrid;o->camera->position=position;o->camera->yaw=yaw;o->camera->pitch=pitch;o->camera->roll=roll;o->camera->reset();}if(auto* o=scene.findObject(player_);o&&o->player)o->player->resetMotion();player_=camera_=0;saved_.reset();capture_=false;escapeReleased_=false;resumeBlocked_=false;refreshPending_=false;return true;}
  auto* object=scene.findObject(id);auto* camera=scene.camera();if(!object||!object->player||!camera)return false;
  if(player_)set(scene,0);saved_=*camera;for(const auto& o:scene.objects())if(o->camera.get()==camera){camera_=o->id();break;}
  player_=id;capture_=true;escapeReleased_=false;resumeBlocked_=false;object->player->resetMotion();mode_=object->player->settings().physicsMode;thirdPerson_=object->player->thirdPerson();transitioning_=false;camera->reset();camera->nearPlane=std::min(camera->nearPlane,.05f);apply(*camera,*object->player);return true;
 }
 bool releaseForEscape(){if(!player_||escapeReleased_)return false;capture_=false;escapeReleased_=true;resumeBlocked_=true;return true;}
 void input(Scene& scene,Input& input,float dt,bool mouseBlocked,bool keyboardBlocked){
  auto* object=scene.findObject(player_);auto* cameraObject=scene.findObject(camera_);if(!object||!object->player||!cameraObject||!cameraObject->camera||scene.camera()!=cameraObject->camera.get()){set(scene,0);input.releaseCursor();return;}
  if(!input.focused())capture_=false;
  if(input.keyPressed(GLFW_KEY_ESCAPE))releaseForEscape();
  if(!capture_&&resumeBlocked_){if(!input.mouseDown(GLFW_MOUSE_BUTTON_LEFT)&&!input.mousePressed(GLFW_MOUSE_BUTTON_LEFT))resumeBlocked_=false;}
  else if(!capture_&&input.focused()&&!mouseBlocked&&input.mousePressed(GLFW_MOUSE_BUTTON_LEFT)){capture_=true;escapeReleased_=false;}
  const bool wasCaptured=input.cursorCaptured();input.setCursorCaptured(capture_&&input.focused());auto& player=*object->player;glm::vec2 direction(0);bool jump=false;
  if(capture_&&input.focused()&&!keyboardBlocked){if(wasCaptured){const auto delta=input.mouseDelta();player.turnLocalYaw(float(delta.x)*player.settings().sensitivity);player.pitch=std::clamp(player.pitch-float(delta.y)*player.settings().sensitivity,-89.f,89.f);}direction={float(input.keyDown(GLFW_KEY_D))-float(input.keyDown(GLFW_KEY_A)),float(input.keyDown(GLFW_KEY_W))-float(input.keyDown(GLFW_KEY_S))};jump=input.keyPressed(GLFW_KEY_SPACE);}
  if(capture_&&input.focused()&&!keyboardBlocked)player.move(direction,jump,dt,input.keyDown(GLFW_KEY_LEFT_SHIFT)||input.keyDown(GLFW_KEY_RIGHT_SHIFT),input.keyDown(GLFW_KEY_SPACE)||input.keyDown(GLFW_KEY_W)||input.keyDown(GLFW_KEY_A)||input.keyDown(GLFW_KEY_S)||input.keyDown(GLFW_KEY_D));else {player.stopInput();if(!player.freeRigid())player.move({},false,dt);}follow(*cameraObject->camera,player,dt);refreshPending_=true;
 }
 // Resample after PhysX and render interpolation, without consuming input or advancing a mode transition twice.
 void refresh(Scene& scene){
  if(!std::exchange(refreshPending_,false))return;auto* player=scene.findObject(player_);auto* camera=scene.findObject(camera_);
  if(player&&player->player&&camera&&camera->camera)follow(*camera->camera,*player->player,0);
 }
private:
 static glm::quat cameraRotation(const SceneCamera& camera){return glm::normalize(glm::quat_cast(glm::mat3(camera.right(),camera.up(),-camera.forward())));}
 void follow(SceneCamera& camera,const PlayerController& player,float dt){
  const int mode=player.settings().physicsMode;
  if(mode!=mode_||thirdPerson_!=player.thirdPerson()){mode_=mode;thirdPerson_=player.thirdPerson();transitioning_=true;transitionTime_=0;transitionPosition_=camera.position;transitionRotation_=cameraRotation(camera);}
  else if(transitioning_&&std::isfinite(dt))transitionTime_=std::min(.2f,transitionTime_+std::max(0.f,dt));
  SceneCamera target=camera;apply(target,player);
  if(!transitioning_){camera.position=target.position;camera.yaw=target.yaw;camera.pitch=target.pitch;camera.roll=target.roll;return;}
  const float t=glm::smoothstep(0.f,.2f,transitionTime_);const auto rotation=glm::normalize(glm::slerp(transitionRotation_,cameraRotation(target),t));
  camera.position=glm::mix(transitionPosition_,target.position,t);camera.orient(rotation*glm::vec3(0,0,-1),rotation*glm::vec3(1,0,0));
  if(transitionTime_>=.2f)transitioning_=false;
 }
 static void apply(SceneCamera& camera,const PlayerController& player){camera.position=player.renderViewPosition();if(player.freeRigid()){Camera local;local.yaw=player.yaw;local.pitch=player.pitch;const auto rotation=player.visualOrientation();camera.orient(rotation*local.forward(),rotation*local.right());}else{camera.yaw=player.yaw;camera.pitch=player.pitch;camera.roll=0;}if(player.thirdPerson())camera.position=player.thirdPersonPosition(camera.forward(),camera.up());}
 int mode_=0;bool thirdPerson_=false,transitioning_=false,refreshPending_=false;float transitionTime_=0;glm::vec3 transitionPosition_{};glm::quat transitionRotation_{1,0,0,0};
 Object::Id player_=0,camera_=0;std::optional<SceneCamera> saved_;bool capture_=false,escapeReleased_=false,resumeBlocked_=false;
};
} // namespace engine
