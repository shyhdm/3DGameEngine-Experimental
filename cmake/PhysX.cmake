# Use the same local SDK as Opengl_Physx; no download and no vcpkg dependency.
set(PHYSX_ROOT "D:/Dev/.cpp/_Library/PhysX-main/physx" CACHE PATH "PhysX SDK directory containing include and bin")
set(PHYSX_BINARY_DIR "${PHYSX_ROOT}/bin/win.x86_64.vc143.md/release" CACHE PATH "Directory containing the PhysX DLLs and import libraries")
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "This local PhysX integration requires Windows x64.")
endif()
if(NOT EXISTS "${PHYSX_ROOT}/include/PxPhysicsAPI.h")
    message(FATAL_ERROR "PhysX headers not found. Set PHYSX_ROOT to the SDK's physx directory.")
endif()
foreach(_physx_component PhysXFoundation PhysXCommon PhysX PhysXCooking)
    foreach(_physx_extension lib dll)
        if(NOT EXISTS "${PHYSX_BINARY_DIR}/${_physx_component}_64.${_physx_extension}")
            message(FATAL_ERROR "Missing ${PHYSX_BINARY_DIR}/${_physx_component}_64.${_physx_extension}. Set PHYSX_BINARY_DIR to the built SDK directory.")
        endif()
    endforeach()
    add_library(PhysX::${_physx_component} SHARED IMPORTED GLOBAL)
    # DLL boundary: Debug /MTd and Release /MT both use these core import libraries.
    # Do not link the SDK's /MD Release static extensions into either executable.
    set_target_properties(PhysX::${_physx_component} PROPERTIES
        IMPORTED_IMPLIB "${PHYSX_BINARY_DIR}/${_physx_component}_64.lib"
        IMPORTED_LOCATION "${PHYSX_BINARY_DIR}/${_physx_component}_64.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${PHYSX_ROOT}/include")
endforeach()
if(NOT EXISTS "${PHYSX_BINARY_DIR}/PhysXGpu_64.dll")
    message(FATAL_ERROR "Missing ${PHYSX_BINARY_DIR}/PhysXGpu_64.dll. GPU PhysX requires the matching SDK GPU DLL.")
endif()
function(engine_copy_physx_runtime target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:PhysX::PhysXFoundation>"
            "$<TARGET_FILE:PhysX::PhysXCommon>"
            "$<TARGET_FILE:PhysX::PhysX>"
            "$<TARGET_FILE:PhysX::PhysXCooking>"
            "${PHYSX_BINARY_DIR}/PhysXGpu_64.dll"
            "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
endfunction()

# Compile the local SDK helpers with the engine's runtime library.
add_library(engine_physx_drag STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Physics/SoftBody/SoftTransformImplementation.h"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtD6Joint.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtJoint.cpp")
target_include_directories(engine_physx_drag PRIVATE
    "${PHYSX_ROOT}/source/common/include"
    "${PHYSX_ROOT}/source/common/src"
    "${PHYSX_ROOT}/source/geomutils/include"
    "${PHYSX_ROOT}/source/geomutils/src"
    "${PHYSX_ROOT}/source/physxextensions/src")
target_compile_definitions(engine_physx_drag PRIVATE PX_SUPPORT_PVD=0 PX_SUPPORT_OMNI_PVD=0)
target_link_libraries(engine_physx_drag PUBLIC PhysX::PhysX PhysX::PhysXCommon PhysX::PhysXFoundation)
set_target_properties(engine_physx_drag PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# FEM volume cooking and host-mirror helpers used by GPU soft bodies.
file(GLOB _physx_tet_sources CONFIGURE_DEPENDS "${PHYSX_ROOT}/source/physxextensions/src/tet/*.cpp")
target_sources(engine_physx_drag PRIVATE
    "${PHYSX_ROOT}/source/physxextensions/src/ExtDeformableVolumeExt.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtRemeshingExt.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtTetMakerExt.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtTetrahedronMeshExt.cpp"
    ${_physx_tet_sources})
if(MSVC)
    target_compile_options(engine_physx_drag PRIVATE /Gy)
endif()
target_include_directories(engine_physx_drag PRIVATE "${PHYSX_ROOT}/source/geomutils/src/mesh")

# Official dispatcher, compiled with the same /MT or /MTd runtime as the engine.
target_sources(engine_physx_drag PRIVATE
    "${PHYSX_ROOT}/source/physxextensions/src/ExtDefaultCpuDispatcher.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtCpuWorkerThread.cpp")

# Build official CCT with the same CRT as the engine, like the existing SDK helpers.
file(GLOB _physx_cct_sources CONFIGURE_DEPENDS "${PHYSX_ROOT}/source/physxcharacterkinematic/src/*.cpp")
target_sources(engine_physx_drag PRIVATE ${_physx_cct_sources})
target_include_directories(engine_physx_drag PRIVATE "${PHYSX_ROOT}/source/physxcharacterkinematic/src")

target_sources(engine_physx_drag PRIVATE
    "${PHYSX_ROOT}/source/physxextensions/src/ExtConvexCoreExt.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtRigidBodyExt.cpp"
    "${PHYSX_ROOT}/source/physxextensions/src/ExtTriangleMeshExt.cpp")
