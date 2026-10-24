#include "Core/Window.h"
#include "Physics/DebugTools/PhysicsLauncher.h"
#include <iostream>
using namespace engine;
static void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
class TestScene final:public Scene {
public:int softShots=0;PhysicsWorld physics{false};~TestScene(){objects_.clear();}void render(float,int,int)override{}PhysicsWorld* editorPhysicsWorld()noexcept override{return &physics;}
 Object* spawnSoftBody(ModelType,glm::vec3 position,glm::vec3,float,float)override{++softShots;auto& o=createObject("Soft projectile");Transform t;t.position=position;o.setTransform(t);return &o;}
};
int main()try{
 ImGui::CreateContext();ImGui::GetIO().IniFilename=nullptr;
 TestScene scene;auto& camera=scene.createObject("Camera");camera.camera=std::make_unique<SceneCamera>();Window window;Input input(window);PhysicsLauncher launcher;PhysicsSettings settings;settings.middleLaunch=true;settings.projectileType=1;
 auto middle=[&](int action){input.beginFrame();shortcut_test::time+=1;shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_MIDDLE,action,0);input.reserveEditorShortcuts();};
 // No previous idle frame: the first fresh press must fire immediately.
 middle(GLFW_PRESS);launcher.handleInput(scene,settings,input,false);check(scene.softShots==1,"Initial middle press was swallowed");
 middle(GLFW_RELEASE);launcher.handleInput(scene,settings,input,false);
 ++shortcut_test::revision;middle(GLFW_PRESS);launcher.handleInput(scene,settings,input,false);check(scene.softShots==2,"Fresh press after focus change was swallowed");
 middle(GLFW_RELEASE);launcher.handleInput(scene,settings,input,false);middle(GLFW_PRESS);launcher.handleInput(scene,settings,input,true);check(scene.softShots==2,"UI click fired a projectile");
 // Dragging a held UI click out into the viewport must not fire.
 input.beginFrame();shortcut_test::time+=1;input.reserveEditorShortcuts();launcher.handleInput(scene,settings,input,false);check(scene.softShots==2,"Held UI click leaked into scene");
 middle(GLFW_RELEASE);launcher.handleInput(scene,settings,input,false);middle(GLFW_PRESS);launcher.handleInput(scene,settings,input,false);check(scene.softShots==3,"Valid middle click did not recover");
 middle(GLFW_RELEASE);launcher.handleInput(scene,settings,input,false);input.beginFrame();shortcut_test::key(window.nativeHandle(),GLFW_KEY_LEFT_CONTROL,0,GLFW_PRESS,GLFW_MOD_CONTROL);shortcut_test::key(window.nativeHandle(),GLFW_KEY_D,0,GLFW_PRESS,GLFW_MOD_CONTROL);shortcut_test::mouse(window.nativeHandle(),GLFW_MOUSE_BUTTON_MIDDLE,GLFW_PRESS,GLFW_MOD_CONTROL);input.reserveEditorShortcuts();launcher.handleInput(scene,settings,input,false);check(scene.softShots==3,"Shortcut also fired a projectile");
 ImGui::DestroyContext();std::cout<<"PASS: actual PhysicsLauncher/Input first press, focus regain, UI blocking/held click, normal middle launch, shortcut exclusion; CPU fixture, no window.\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
