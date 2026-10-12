#include "Core/Application.h"
#include "Scene/StandardScene.h"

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
        auto scripts=std::filesystem::path(ENGINE_ASSET_DIR)/"Scripts"/"Scene";
        if(!std::filesystem::exists(scripts/"Default.lua"))scripts=assets/"Scripts"/"Scene";
        const auto shader=engine::ShaderAssets::lighting(assets/"Shaders");
        const auto renderResources=app.scenes().renderResources();
        for(const auto& entry:std::filesystem::directory_iterator(scripts)) {
            if(!entry.is_regular_file()||entry.path().extension()!=".lua")continue;
            const auto utf8=entry.path().stem().u8string();const std::string name(utf8.begin(),utf8.end());
            app.scenes().registerScene(name,[shader,renderResources,script=entry.path()] {
                return std::make_unique<engine::StandardScene>(shader,script,true,renderResources);
            });
        }
        app.scenes().requestSwitch("Default");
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
