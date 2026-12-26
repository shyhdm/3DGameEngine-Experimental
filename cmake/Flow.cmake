# NvFlowLoader resolves the Vulkan backend on demand. Keep the SDK and DLLs paired.
set(_flow_archive "${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/Flow/Flow-win64.tar.xz")
set(_flow_hash "2cdab93cebd7291470b2467c21f43e3e6d5f152dd03e4e49f09df44ee8dffdb6")
set(_flow_dir "${CMAKE_BINARY_DIR}/_deps/flow/${_flow_hash}")
if(NOT EXISTS "${_flow_dir}/ready")
    file(SHA256 "${_flow_archive}" _flow_actual)
    if(NOT _flow_actual STREQUAL _flow_hash)
        message(FATAL_ERROR "Invalid NVIDIA Flow package. Restore ${_flow_archive} from Git.")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_flow_archive}" DESTINATION "${_flow_dir}")
    file(TOUCH "${_flow_dir}/ready")
endif()
add_custom_target(EngineFlowRuntime
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${_flow_dir}/nvflow.dll" "${_flow_dir}/nvflowext.dll" "${CMAKE_BINARY_DIR}/bin"
    VERBATIM)
add_dependencies(3DGameEngineDemo EngineFlowRuntime)
