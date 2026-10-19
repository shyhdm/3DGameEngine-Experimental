#include "Core/Window.h"
#include "Scene/StandardScene.h"
#include "Imgui/ImGuiSystem.h"
#include <thread>
#include <iostream>
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void pump(){for(int i=0;i<5;++i){engine::LiveFiles::poll();std::this_thread::sleep_for(std::chrono::milliseconds(260));}}
int main(int argc,char** argv)try{
 using namespace engine;const auto assets=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(argv[1]);std::filesystem::current_path(argv[1]);WindowConfig c;c.visible=false;Window w(c);ImGuiSystem ui(w);
 const auto path=std::filesystem::absolute("reload-scene.lua");const std::string original="function on_start() scene.spawn('Cube',0,5,0,1) end";std::ofstream(path)<<original;
 StandardScene scene(ShaderAssets::lighting(assets/"Shaders"),path,true);scene.onEnter();auto* world=scene.editorPhysicsWorld();const auto count=scene.objectCount();
 std::ofstream(path)<<"function invalid syntax";pump();check(scene.objectCount()==count&&!LiveFiles::error().empty(),"invalid Lua destroyed live scene or failed to report");
 std::ofstream(path)<<"function on_start() scene.spawn('Cube',0,5,0,1);scene.spawn('Cube',2,5,0,1) end";pump();check(scene.objectCount()==count+1&&LiveFiles::error().empty(),"fixed Lua did not apply");check(scene.editorPhysicsWorld()==world,"Lua update rebuilt physics world");
 std::ofstream(path)<<"function on_start() error('RELOAD_RUNTIME_ERROR') end";pump();check(LiveFiles::error().find("RELOAD_RUNTIME_ERROR")!=std::string::npos,"Lua runtime error missing");
 std::ofstream(path)<<original;pump();check(scene.objectCount()==count&&LiveFiles::error().empty(),"Lua runtime recovery failed");
 std::cout<<"PASS Lua syntax rollback, code update, runtime failure and recovery; physics world retained"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
