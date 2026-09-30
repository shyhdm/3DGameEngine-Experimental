cmake_minimum_required(VERSION 3.24)

# Dependency installation is explicit; normal configure never invokes vcpkg install.
# Keep installed packages outside out/build so deleting a CMake cache preserves them.
if(DEFINED VCPKG_MANIFEST_INSTALL AND NOT VCPKG_MANIFEST_INSTALL)
    foreach(_engine_package glfw3 glm imgui)
        if(NOT EXISTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${_engine_package}")
            message(FATAL_ERROR
                "Local dependencies are missing. Select the windows-dependencies configure preset once, "
                "wait for it to succeed, then return to windows-debug or windows-release. "
                "Do not delete the CMake cache to fix missing dependencies.")
        endif()
    endforeach()
endif()

# Detect changed dependency declarations even when automatic installation is disabled.
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg.json" _engine_manifest_hash)
set(_engine_dependency_signature "${_engine_manifest_hash};${VCPKG_TARGET_TRIPLET}")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg-configuration.json")
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg-configuration.json" _engine_registry_hash)
    string(APPEND _engine_dependency_signature ";${_engine_registry_hash}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg-configuration.json")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg.json")
set(_engine_stamp "${VCPKG_INSTALLED_DIR}/engine-dependencies.signature")
if(DEFINED VCPKG_MANIFEST_INSTALL AND NOT VCPKG_MANIFEST_INSTALL)
    if(EXISTS "${_engine_stamp}")
        file(READ "${_engine_stamp}" _engine_installed_signature)
    endif()
    if(NOT "${_engine_installed_signature}" STREQUAL "${_engine_dependency_signature}")
        message(FATAL_ERROR "Dependencies need preparation. Configure windows-dependencies once, then return to your normal preset.")
    endif()
endif()

project(3DGameEngine VERSION 0.1.0 LANGUAGES CXX)

# Old caches may still point at per-configuration installation directories.
if(DEFINED VCPKG_INSTALLED_DIR)
    foreach(_engine_package glfw3 glm imgui)
        unset(${_engine_package}_DIR CACHE)
    endforeach()
endif()

find_package(glfw3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(OpenGL REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(Threads REQUIRED)

if(VCPKG_MANIFEST_INSTALL AND DEFINED VCPKG_INSTALLED_DIR)
    file(WRITE "${_engine_stamp}" "${_engine_dependency_signature}")
endif()

# All engine implementation lives in headers; consumers inherit dependencies.
add_library(3DGameEngine INTERFACE)
add_library(3DGameEngine::Engine ALIAS 3DGameEngine)
target_compile_features(3DGameEngine INTERFACE cxx_std_20)
target_include_directories(3DGameEngine INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(3DGameEngine INTERFACE glfw OpenGL::GL glm::glm imgui::imgui Threads::Threads)
if(WIN32)
    target_link_libraries(3DGameEngine INTERFACE windowscodecs ole32 user32 pdh dxgi)
endif()

# Rendering regression tests create an invisible OpenGL window; a graphics driver is required.
option(ENGINE_BUILD_GRAPHICS_TESTS "Build Graphics rendering tests" OFF)
if(ENGINE_BUILD_GRAPHICS_TESTS)
    enable_testing()
    add_executable(3DGameEngineGraphicsTests tests/GraphicsTests.cpp)
    target_link_libraries(3DGameEngineGraphicsTests PRIVATE 3DGameEngine::Engine)
    target_compile_definitions(3DGameEngineGraphicsTests PRIVATE ENGINE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    if(MSVC)
        target_compile_options(3DGameEngineGraphicsTests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME Graphics.Rendering COMMAND 3DGameEngineGraphicsTests)
endif()

add_executable(3DGameEngineDemo src/Core/main.cpp)
if(WIN32)
    set_target_properties(3DGameEngineDemo PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(3DGameEngineDemo PRIVATE user32)
endif()
target_link_libraries(3DGameEngineDemo PRIVATE 3DGameEngine::Engine)
target_compile_definitions(3DGameEngineDemo PRIVATE ENGINE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
add_custom_command(TARGET 3DGameEngineDemo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:3DGameEngineDemo>/assets")
set_target_properties(3DGameEngineDemo PROPERTIES
    OUTPUT_NAME 3DGameEngine
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(MSVC)
    target_compile_options(3DGameEngineDemo PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(3DGameEngineDemo PRIVATE -Wall -Wextra -Wpedantic)
endif()
