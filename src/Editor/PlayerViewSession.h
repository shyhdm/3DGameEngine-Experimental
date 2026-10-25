#pragma once
#include "Scene/Scene.h"
#include "Tools/Input.h"
#include <optional>
namespace engine {
// Runtime-only camera ownership; no camera/player pointers survive object deletion or undo.
class PlayerViewSession final {
public:
 Object::Id active()const noexcept{return player_;}
 bool mouseCaptured()const noexcept{return player_&&capture_;}
 bool set(Scene& scene,Object::Id id){
  if(!id){if(saved_)if(auto* o=scene.findObject(camera_);o&&o->camera){const auto position=o->camera->position;const auto yaw=o->camera->yaw,pitch=o->camera->pitch;*o->camera=*saved_;o->camera->position=position;o->camera->yaw=yaw;o->camera->pitch=pitch;o->camera->reset();}if(auto* o=scene.findObject(player_);o&&o->player)o->player->resetMotion();player_=camera_=0;saved_.reset();capture_=false;escapeReleased_=false;resumeBlocked_=false;return true;}
  auto* object=scene.findObject(id);auto* camera=scene.camera();if(!object||!object->player||!camera)return false;
  if(player_)set(scene,0);saved_=*camera;for(const auto& o:scene.objects())if(o->camera.get()==camera){camera_=o->id();break;}
  player_=id;capture_=true;escapeReleased_=false;resumeBlocked_=false;object->player->resetMotion();camera->reset();camera->nearPlane=std::min(camera->nearPlane,.05f);apply(*camera,*object->player);return true;
 }
 bool releaseForEscape(){if(!player_||escapeReleased_)return false;capture_=false;escapeReleased_=true;resumeBlocked_=true;return true;}
 void input(Scene& scene,Input& input,float dt,bool mouseBlocked,bool keyboardBlocked){
  auto* object=scene.findObject(player_);auto* cameraObject=scene.findObject(camera_);if(!object||!object->player||!cameraObject||!cameraObject->camera||scene.camera()!=cameraObject->camera.get()){set(scene,0);input.releaseCursor();return;}
  if(!input.focused())capture_=false;
  if(input.keyPressed(GLFW_KEY_ESCAPE))releaseForEscape();
  if(!capture_&&resumeBlocked_){if(!input.mouseDown(GLFW_MOUSE_BUTTON_LEFT)&&!input.mousePressed(GLFW_MOUSE_BUTTON_LEFT))resumeBlocked_=false;}
  else if(!capture_&&input.focused()&&!mouseBlocked&&input.mousePressed(GLFW_MOUSE_BUTTON_LEFT)){capture_=true;escapeReleased_=false;}
  const bool wasCaptured=input.cursorCaptured();input.setCursorCaptured(capture_&&input.focused());auto& player=*object->player;glm::vec2 direction(0);bool jump=false;
  if(capture_&&input.focused()&&!keyboardBlocked){if(wasCaptured){const auto delta=input.mouseDelta();player.yaw=std::remainder(player.yaw+float(delta.x)*player.settings().sensitivity,360.f);player.pitch=std::clamp(player.pitch-float(delta.y)*player.settings().sensitivity,-89.f,89.f);}direction={float(input.keyDown(GLFW_KEY_D))-float(input.keyDown(GLFW_KEY_A)),float(input.keyDown(GLFW_KEY_W))-float(input.keyDown(GLFW_KEY_S))};jump=input.keyPressed(GLFW_KEY_SPACE);}
  if(capture_&&input.focused()&&!keyboardBlocked)player.move(direction,jump,dt,input.keyDown(GLFW_KEY_LEFT_SHIFT)||input.keyDown(GLFW_KEY_RIGHT_SHIFT));apply(*cameraObject->camera,player);
 }
private:
 static void apply(SceneCamera& camera,const PlayerController& player){camera.position=player.viewPosition();camera.yaw=player.yaw;camera.pitch=player.pitch;}
 Object::Id player_=0,camera_=0;std::optional<SceneCamera> saved_;bool capture_=false,escapeReleased_=false,resumeBlocked_=false;
};
} // namespace engine
