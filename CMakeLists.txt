cmake_minimum_required(VERSION 3.24)

project(3DGameEngine VERSION 0.1.0 LANGUAGES CXX)

# Keep the Chinese compiler output and Ninja's byte-matched include prefix aligned.
# Override the incorrectly encoded prefix retained by old compiler detection.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    list(PREPEND CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_COMMAND}" -E env "VSLANG=2052")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:")
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:")
endif()

# Resolve packages from the active vcpkg installation, not an old cached directory.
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
find_package(Lua REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
include(cmake/PhysX.cmake)
include(cmake/ConvexDecomposition.cmake)

# All engine implementation lives in headers; consumers inherit dependencies.
add_library(3DGameEngine INTERFACE)
add_library(3DGameEngine::Engine ALIAS 3DGameEngine)
target_compile_features(3DGameEngine INTERFACE cxx_std_20)
target_include_directories(3DGameEngine INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty" ${LUA_INCLUDE_DIR})
target_link_libraries(3DGameEngine INTERFACE ${LUA_LIBRARIES} nlohmann_json::nlohmann_json)
target_link_libraries(3DGameEngine INTERFACE glfw OpenGL::GL glm::glm imgui::imgui Threads::Threads)
target_link_libraries(3DGameEngine INTERFACE PhysX::PhysX PhysX::PhysXCommon PhysX::PhysXFoundation PhysX::PhysXCooking engine_physx_drag engine_convex_decomposition)

# The engine is header-only. Track its headers explicitly as object inputs too:
# localized MSVC /showIncludes may lose dependencies in the Visual Studio host.
# Content edits rebuild consumers; adding/removing headers refreshes this list.
file(GLOB_RECURSE _engine_headers CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.inl"
    "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/*.inl")
file(GLOB_RECURSE _engine_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ImGui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
if(_engine_sources)
    set_property(SOURCE ${_engine_sources} APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
endif()
if(WIN32)
    target_link_libraries(3DGameEngine INTERFACE windowscodecs ole32 user32 imm32 pdh dxgi)
endif()

# Rendering regression tests create an invisible OpenGL window; a graphics driver is required.
option(ENGINE_BUILD_GRAPHICS_TESTS "Build Graphics rendering tests" OFF)
if(ENGINE_BUILD_GRAPHICS_TESTS)
    enable_testing()
    add_executable(3DGameEngineGraphicsTests tests/GraphicsTests.cpp)
    target_link_libraries(3DGameEngineGraphicsTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineGraphicsTests)
    target_compile_definitions(3DGameEngineGraphicsTests PRIVATE ENGINE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    if(MSVC)
        target_compile_options(3DGameEngineGraphicsTests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME Graphics.Rendering COMMAND 3DGameEngineGraphicsTests)
endif()

# Compile the matching ImGui renderer with draw-call observation; the static package supplies core and GLFW.
target_sources(3DGameEngine INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ImGui/imgui_impl_opengl3.cpp")
add_executable(3DGameEngineDemo src/Core/main.cpp)
if(WIN32)
    set_target_properties(3DGameEngineDemo PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(3DGameEngineDemo PRIVATE user32)
endif()
target_link_libraries(3DGameEngineDemo PRIVATE 3DGameEngine::Engine)
include(cmake/RayTracing.cmake)
engine_copy_physx_runtime(3DGameEngineDemo)
add_custom_command(TARGET 3DGameEngineDemo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Licenses/VHACD.txt" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses/VHACD.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Licenses/LegitProfiler.txt" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses/LegitProfiler.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Licenses/glTF-Sample-Renderer.txt" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses/glTF-Sample-Renderer.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Licenses/glTF-Sample-Renderer-NOTICE.txt" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses/glTF-Sample-Renderer-NOTICE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/ImGui/LICENSE.txt" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses/ImGui.txt")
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
