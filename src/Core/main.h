#include "Core/Application.h"
#include "Scene/StandardScene.h"
#include "Scripting/LuaGameConfig.h"

#include <exception>
#include <iostream>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <cstring>
#endif

#ifdef _WIN32
extern "C" __declspec(dllexport) int EngineRun(const EngineHostBridge* host,char* errorBuffer,unsigned errorCapacity) {
#else
int main() {
#endif
    try {
        engine::WindowConfig config;
#ifdef _WIN32
        config.visible=false;
#endif
        engine::Application app(config);
#ifdef _WIN32
        app.setHost(host);
        auto child=glfwGetWin32Window(app.window().nativeHandle());auto parent=static_cast<HWND>(host->window);
        SetWindowLongPtrW(child,GWL_STYLE,(GetWindowLongPtrW(child,GWL_STYLE)&~(WS_OVERLAPPEDWINDOW|WS_VISIBLE))|WS_CHILD);
        SetParent(child,parent);RECT bounds;GetClientRect(parent,&bounds);SetWindowPos(child,nullptr,0,0,bounds.right,bounds.bottom,SWP_FRAMECHANGED|SWP_NOZORDER);
        // The host reveals the render child only after its first complete frame.
#endif
#ifdef _WIN32
        char smoke[8];if(GetEnvironmentVariableA("ENGINE_RELOAD_SMOKE",smoke,8))return app.run();
#endif
        std::filesystem::path assets = ENGINE_ASSET_DIR;
#ifdef _WIN32
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (length && length < executable.size()) {
            executable.resize(length);
            assets = std::filesystem::path(executable).parent_path() / "assets";
        }
#endif
        const bool packaged=std::filesystem::is_regular_file(assets.parent_path()/"portable.flag");
        const auto deployedScripts=packaged?std::filesystem::path{}:assets/"Scripts";
        if(!packaged&&std::filesystem::is_directory(ENGINE_ASSET_DIR))assets=ENGINE_ASSET_DIR;
        const auto scripts=assets/"Scripts";
        const auto game=engine::LuaGameConfig::load(scripts/"Config"/"Game.lua");
        const auto shader=engine::ShaderAssets::lighting(assets/"Shaders");
        const auto renderResources=app.scenes().renderResources();
        app.enableSceneFiles(scripts/"Config"/"Game.lua",[shader,renderResources](const std::filesystem::path& path){return std::make_unique<engine::StandardScene>(shader,path,true,renderResources);},deployedScripts);
        engine::LiveFiles::watch(&app,scripts/"Config"/"Game.lua",[&app]{app.syncSceneFiles();});
        for(const auto& entry:game.scenes) {
            app.scenes().registerScene(entry.name,[shader,renderResources,script=entry.script] {
                return std::make_unique<engine::StandardScene>(shader,script,true,renderResources);
            },entry.group);
        }
        auto startup=game.startup;
#ifdef _WIN32
        if(host->initialScene)for(const auto& entry:game.scenes)if(entry.name==host->initialScene)startup=entry.name;
#endif
        if(!startup.empty())app.scenes().requestSwitch(startup);
        if(!packaged&&std::filesystem::is_directory(ENGINE_ASSET_DIR))
            app.enableAutomation(assets.parent_path()/"out/runtime-probe");
#ifdef _WIN32
        if(packaged&&GetEnvironmentVariableW(L"ENGINE_PACKAGE_TEST",nullptr,0)>0)
            app.enableAutomation(assets.parent_path()/"out/runtime-probe");
#endif


        return app.run();
    } catch (const std::exception& error) {
#ifdef _WIN32
        if(errorCapacity){std::strncpy(errorBuffer,error.what(),errorCapacity-1);errorBuffer[errorCapacity-1]=0;}
#else
        std::cerr << "3DGameEngine: " << error.what() << '\n';
#endif
        return -1;
    }
}
