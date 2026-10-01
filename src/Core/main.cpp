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
        // Read the editable project script during development; use packaged assets when deployed.
        auto script=std::filesystem::path(ENGINE_ASSET_DIR)/"Scripts"/"Game.lua";
        if(!std::filesystem::exists(script)) script=assets/"Scripts"/"Game.lua";
        app.scenes().emplace<engine::StandardScene>("Scene",assets / "shaders" / "StandardLighting.glsl",script);
        app.scenes().requestSwitch("Scene");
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
