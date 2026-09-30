#include "Core/Application.h"
#include "Scene/DemoScene.h"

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
        app.scenes().emplace<engine::DemoScene>("Demo",assets / "shaders" / "Lit.glsl");
        app.scenes().requestSwitch("Demo");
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
