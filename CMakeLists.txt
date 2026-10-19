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
if(WIN32)
    target_link_libraries(3DGameEngine INTERFACE bcrypt)
endif()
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
    add_executable(3DGameEngineDirectionalShadowTests UtilitiesTools/DirectionalShadowViewTest.cpp)
    target_link_libraries(3DGameEngineDirectionalShadowTests PRIVATE 3DGameEngine::Engine)
    add_test(NAME Graphics.DirectionalShadow COMMAND 3DGameEngineDirectionalShadowTests)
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
include(cmake/Nrd.cmake)
engine_copy_physx_runtime(3DGameEngineDemo)
target_compile_definitions(3DGameEngineDemo PRIVATE ENGINE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
add_custom_command(TARGET 3DGameEngineDemo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:3DGameEngineDemo>/assets")
set_target_properties(3DGameEngineDemo PROPERTIES
    OUTPUT_NAME 3DGameEngine
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(MSVC)
    target_compile_options(3DGameEngineDemo PRIVATE /W4 /permissive- /utf-8 /bigobj)
else()
    target_compile_options(3DGameEngineDemo PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Synchronize the organized GLSL and SPIR-V tree even on shader-only builds.
add_custom_target(EngineShaderAssets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Assets/Shaders")
if(TARGET EngineRayTracingShader)
    add_dependencies(EngineShaderAssets EngineRayTracingShader)
endif()
add_dependencies(3DGameEngineDemo EngineShaderAssets)

# Keep all asset attributions beside the executable, outside model assets.
add_custom_target(EngineLicenseAssets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Licenses" "$<TARGET_FILE_DIR:3DGameEngineDemo>/Licenses")
add_dependencies(3DGameEngineDemo EngineLicenseAssets)

# GPU soft-body integration test; requires a supported NVIDIA GPU and GL context.
option(ENGINE_BUILD_SOFTBODY_TESTS "Build PhysX GPU soft-body integration tests" OFF)
if(ENGINE_BUILD_SOFTBODY_TESTS)
    enable_testing()
    add_executable(3DGameEngineSoftBodyTests UtilitiesTools/SoftBodyPortTest.cpp)
    target_link_libraries(3DGameEngineSoftBodyTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineSoftBodyTests)
    if(MSVC)
        target_compile_options(3DGameEngineSoftBodyTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/SoftBodyPortTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_executable(3DGameEngineSoftBodyBenchmark UtilitiesTools/BenchmarkSoftBodies.cpp)
    target_link_libraries(3DGameEngineSoftBodyBenchmark PRIVATE 3DGameEngine::Engine)
    target_compile_definitions(3DGameEngineSoftBodyBenchmark PRIVATE OPTIMIZED_SOFT=1)
    engine_copy_physx_runtime(3DGameEngineSoftBodyBenchmark)
    set_property(SOURCE UtilitiesTools/BenchmarkSoftBodies.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    if(MSVC)
        target_compile_options(3DGameEngineSoftBodyBenchmark PRIVATE /utf-8 /bigobj)
    endif()
    add_executable(3DGameEngineSoftBodyBatchCacheTests UtilitiesTools/SoftBodyBatchCacheTest.cpp)
    target_link_libraries(3DGameEngineSoftBodyBatchCacheTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineSoftBodyBatchCacheTests)
    if(MSVC)
        target_compile_options(3DGameEngineSoftBodyBatchCacheTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/SoftBodyBatchCacheTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_executable(3DGameEngineImportedSoftBodyTests UtilitiesTools/ImportedSoftBodyTest.cpp)
    target_link_libraries(3DGameEngineImportedSoftBodyTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineImportedSoftBodyTests)
    if(MSVC)
        target_compile_options(3DGameEngineImportedSoftBodyTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/ImportedSoftBodyTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.ImportedSoftBody COMMAND 3DGameEngineImportedSoftBodyTests
        "${CMAKE_CURRENT_BINARY_DIR}/imported-softbody-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEngineImportedSoftHingeTests UtilitiesTools/ImportedSoftHingeTest.cpp)
    target_link_libraries(3DGameEngineImportedSoftHingeTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineImportedSoftHingeTests)
    if(MSVC)
        target_compile_options(3DGameEngineImportedSoftHingeTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/ImportedSoftHingeTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.ImportedSoftHinge COMMAND 3DGameEngineImportedSoftHingeTests
        "${CMAKE_CURRENT_BINARY_DIR}/imported-soft-hinge-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEnginePhysicsTypeSwitchTests UtilitiesTools/PhysicsTypeSwitchTest.cpp)
    target_link_libraries(3DGameEnginePhysicsTypeSwitchTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEnginePhysicsTypeSwitchTests)
    if(MSVC)
        target_compile_options(3DGameEnginePhysicsTypeSwitchTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/PhysicsTypeSwitchTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Editor.PhysicsTypeSwitch COMMAND 3DGameEnginePhysicsTypeSwitchTests
        "${CMAKE_CURRENT_BINARY_DIR}/physics-type-switch-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEngineSoftAssemblyDynamicDragTests UtilitiesTools/SoftAssemblyDynamicDragTest.cpp)
    target_link_libraries(3DGameEngineSoftAssemblyDynamicDragTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineSoftAssemblyDynamicDragTests)
    if(MSVC)
        target_compile_options(3DGameEngineSoftAssemblyDynamicDragTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/SoftAssemblyDynamicDragTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.SoftAssemblyDynamicDrag COMMAND 3DGameEngineSoftAssemblyDynamicDragTests
        "${CMAKE_CURRENT_BINARY_DIR}/soft-assembly-dynamic-drag-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEngineStaticImportedSoftImpactTests UtilitiesTools/StaticImportedSoftImpactTest.cpp)
    target_link_libraries(3DGameEngineStaticImportedSoftImpactTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineStaticImportedSoftImpactTests)
    if(MSVC)
        target_compile_options(3DGameEngineStaticImportedSoftImpactTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/StaticImportedSoftImpactTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.StaticImportedSoftImpact COMMAND 3DGameEngineStaticImportedSoftImpactTests
        "${CMAKE_CURRENT_BINARY_DIR}/static-imported-soft-impact-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEngineSoftAssemblyCollisionTests UtilitiesTools/SoftAssemblyCollisionTest.cpp)
    target_link_libraries(3DGameEngineSoftAssemblyCollisionTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineSoftAssemblyCollisionTests)
    if(MSVC)
        target_compile_options(3DGameEngineSoftAssemblyCollisionTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/SoftAssemblyCollisionTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.SoftAssemblyCollision COMMAND 3DGameEngineSoftAssemblyCollisionTests
        "${CMAKE_CURRENT_BINARY_DIR}/soft-assembly-collision-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEngineSoftRigidAssemblyCollisionTests UtilitiesTools/SoftRigidAssemblyCollisionTest.cpp)
    target_link_libraries(3DGameEngineSoftRigidAssemblyCollisionTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineSoftRigidAssemblyCollisionTests)
    if(MSVC)
        target_compile_options(3DGameEngineSoftRigidAssemblyCollisionTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/SoftRigidAssemblyCollisionTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Physics.SoftRigidAssemblyCollision COMMAND 3DGameEngineSoftRigidAssemblyCollisionTests
        "${CMAKE_CURRENT_BINARY_DIR}/soft-rigid-assembly-collision-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_executable(3DGameEnginePrefabLivePreviewTests UtilitiesTools/PrefabLivePreviewTest.cpp)
    target_link_libraries(3DGameEnginePrefabLivePreviewTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEnginePrefabLivePreviewTests)
    if(MSVC)
        target_compile_options(3DGameEnginePrefabLivePreviewTests PRIVATE /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/PrefabLivePreviewTest.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Editor.PrefabLivePreview COMMAND 3DGameEnginePrefabLivePreviewTests
        "${CMAKE_CURRENT_BINARY_DIR}/prefab-live-preview-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_test(NAME Physics.SoftBodyBatchCache COMMAND 3DGameEngineSoftBodyBatchCacheTests
        "${CMAKE_CURRENT_BINARY_DIR}/softbody-batch-cache-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
    add_test(NAME Physics.SoftBody COMMAND 3DGameEngineSoftBodyTests
        "${CMAKE_CURRENT_BINARY_DIR}/softbody-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
endif()

# Heightfield editor, CPU collision, asset and Lua regression coverage.
option(ENGINE_BUILD_TERRAIN_TESTS "Build terrain integration tests" OFF)
if(ENGINE_BUILD_TERRAIN_TESTS)
    enable_testing()
    add_executable(3DGameEngineTerrainTests UtilitiesTools/TerrainTests.cpp)
    target_link_libraries(3DGameEngineTerrainTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineTerrainTests)
    if(MSVC)
        target_compile_options(3DGameEngineTerrainTests PRIVATE /W4 /utf-8 /bigobj)
    endif()
    set_property(SOURCE UtilitiesTools/TerrainTests.cpp APPEND PROPERTY OBJECT_DEPENDS "${_engine_headers}")
    add_test(NAME Editor.Terrain COMMAND 3DGameEngineTerrainTests "${CMAKE_CURRENT_BINARY_DIR}/terrain-tests")
    add_executable(3DGameEngineTerrainMaterialTests UtilitiesTools/TerrainMaterialTest.cpp)
    target_link_libraries(3DGameEngineTerrainMaterialTests PRIVATE 3DGameEngine::Engine)
    engine_copy_physx_runtime(3DGameEngineTerrainMaterialTests)
    if(MSVC)
        target_compile_options(3DGameEngineTerrainMaterialTests PRIVATE /utf-8 /bigobj)
    endif()
    add_test(NAME Editor.TerrainMaterial COMMAND 3DGameEngineTerrainMaterialTests
        "${CMAKE_CURRENT_BINARY_DIR}/terrain-material-tests" "${CMAKE_CURRENT_SOURCE_DIR}/Assets")
endif()