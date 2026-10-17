#include "Core/Application.h"
#include "Scene/StandardScene.h"
#include "Scripting/LuaGameConfig.h"

#include <exception>
#include <iostream>

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
#else
int main() {
#endif
    try {
        engine::Application app;
        std::filesystem::path assets = ENGINE_ASSET_DIR;
#ifdef _WIN32
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (length && length < executable.size()) {
            executable.resize(length);
            assets = std::filesystem::path(executable).parent_path() / "assets";
        }
#endif
        // Development scripts take precedence over packaged scripts.
        auto scripts=std::filesystem::path(ENGINE_ASSET_DIR)/"Scripts";
        if(!std::filesystem::exists(scripts/"Config"/"Game.lua"))scripts=assets/"Scripts";
        const auto game=engine::LuaGameConfig::load(scripts/"Config"/"Game.lua");
        const auto shader=engine::ShaderAssets::lighting(assets/"Shaders");
        const auto renderResources=app.scenes().renderResources();
        for(const auto& entry:game.scenes) {
            app.scenes().registerScene(entry.name,[shader,renderResources,script=entry.script] {
                return std::make_unique<engine::StandardScene>(shader,script,true,renderResources);
            });
        }
        app.scenes().requestSwitch(game.startup);
        return app.run();
    } catch (const std::exception& error) {
#ifdef _WIN32
        MessageBoxA(nullptr, error.what(), "3DGameEngine", MB_OK | MB_ICONERROR);
#else
        std::cerr << "3DGameEngine: " << error.what() << '\n';
#endif
        return 1;
    }
}
