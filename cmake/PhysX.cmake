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
