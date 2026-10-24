#include "Tools/Camera.h"
#include <iostream>
using namespace engine;
static void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
int main()try{
 static int forwarded=0;shortcut_test::key=[](GLFWwindow*,int,int,int,int){++forwarded;};
 Window window;Input input(window);SceneCamera camera;
 auto original=shortcut_test::key;
 // Native callbacks must continue forwarding to the UI even when scene queries are blocked.

 for(int letter:{GLFW_KEY_D,GLFW_KEY_S,GLFW_KEY_Z}){
  input.beginFrame();original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_PRESS,GLFW_MOD_CONTROL);original(window.nativeHandle(),letter,0,GLFW_PRESS,GLFW_MOD_CONTROL);input.reserveEditorShortcuts();check(forwarded>0,"Shortcut raw event did not reach UI callback");
  input.bindKey("action",letter);auto before=camera.position;camera.update(input,.016f);
  check(camera.position==before&&!input.keyDown(letter)&&!input.keyPressed(letter)&&!input.actionDown("action"),"Shortcut leaked into scene movement/action");
  shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS,GLFW_MOD_CONTROL);shortcut_test::cursor(window.nativeHandle(),100,30);shortcut_test::scroll(window.nativeHandle(),0,2);
  camera.update(input,.016f);check(camera.position==before&&!camera.looking()&&!input.mousePressed(GLFW_MOUSE_BUTTON_RIGHT)&&input.scrollDelta().y==0&&input.mouseDelta().x==0,"Shortcut leaked mouse scene operations");
  original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_RELEASE,0);input.beginFrame();original(window.nativeHandle(),letter,0,GLFW_REPEAT,0);input.reserveEditorShortcuts();camera.update(input,.016f);check(camera.position==before&&!input.keyRepeated(letter),"Releasing Ctrl first restored movement");
  original(window.nativeHandle(),letter,0,GLFW_RELEASE,0);shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE,0);input.beginFrame();input.reserveEditorShortcuts();
  original(window.nativeHandle(),letter,0,GLFW_PRESS,0);camera.update(input,.016f);check(input.keyDown(letter)&&input.actionPressed("action"),"Ordinary key did not recover");if(letter!=GLFW_KEY_Z)check(camera.position!=before,"Normal movement did not recover");original(window.nativeHandle(),letter,0,GLFW_RELEASE,0);
 }
 input.beginFrame();original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_PRESS,GLFW_MOD_CONTROL);input.reserveEditorShortcuts();shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,GLFW_MOD_CONTROL);check(input.keyDown(GLFW_KEY_LEFT_CONTROL)&&input.mousePressed(GLFW_MOUSE_BUTTON_LEFT),"Ctrl-only selection modifier was blocked");original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_RELEASE,0);
 input.beginFrame();original(window.nativeHandle(),GLFW_KEY_D,0,GLFW_PRESS,0);original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_PRESS,GLFW_MOD_CONTROL);input.reserveEditorShortcuts();check(!input.keyDown(GLFW_KEY_D),"Letter-before-Ctrl order leaked");original(window.nativeHandle(),GLFW_KEY_D,0,GLFW_RELEASE,GLFW_MOD_CONTROL);original(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_RELEASE,0);check(!input.keyPressed(GLFW_KEY_D)&&!input.keyReleased(GLFW_KEY_D),"Same-frame release leaked scene event");
 std::cout<<"PASS: production Input/SceneCamera shortcut exclusivity, Ctrl+D/S/Z, mouse/scroll blocking, repeat and Ctrl-first release, ordinary-key recovery, Ctrl-only selection, inverse press order; no window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
