find_package(Vulkan QUIET COMPONENTS glslangValidator)
if(WIN32 AND Vulkan_FOUND AND TARGET Vulkan::glslangValidator)
    target_include_directories(3DGameEngine INTERFACE ${Vulkan_INCLUDE_DIRS})
    target_compile_definitions(3DGameEngine INTERFACE ENGINE_VULKAN_RT=1)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl" _rt_source)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/RayReflections.comp" "#version 460\n${_rt_source}")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayProbeGI.glsl" _probe_source)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayProbeGI.glsl")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/RayProbeGI.comp" "#version 460\n${_probe_source}")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayWorldCache.glsl" _world_source)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayWorldCache.glsl")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/RayWorldCache.comp" "#version 460\n${_world_source}")
    set(_rt_shaders)
    foreach(_rt_pass Reflection Indirect Transmission ReflectionBasic IndirectBasic ReflectionClassic IndirectClassic SoftShadows ProbeResolve ProbeResolveBasic ProbeResolveClassic ProbeIndirect ProbeIndirectBasic ProbeIndirectClassic WorldUpdate)
        string(TOUPPER "${_rt_pass}" _rt_define)
        string(REGEX REPLACE "^PROBEINDIRECT" "INDIRECT" _rt_define "${_rt_define}")
        if(_rt_pass STREQUAL "WorldUpdate")
            set(_rt_input "${CMAKE_CURRENT_BINARY_DIR}/RayWorldCache.comp")
            set(_rt_dependency "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayWorldCache.glsl")
        elseif(_rt_pass MATCHES "^Probe")
            set(_rt_input "${CMAKE_CURRENT_BINARY_DIR}/RayProbeGI.comp")
            set(_rt_dependency "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayProbeGI.glsl")
        else()
            set(_rt_input "${CMAKE_CURRENT_BINARY_DIR}/RayReflections.comp")
            set(_rt_dependency "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl")
        endif()
        set(_rt_shader "${CMAKE_CURRENT_BINARY_DIR}/CompiledRayShaders/Ray${_rt_pass}.spv")
        add_custom_command(OUTPUT "${_rt_shader}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/CompiledRayShaders"
            COMMAND Vulkan::glslangValidator -V --target-env vulkan1.2 -S comp -DHARDWARE_RAY_QUERY=1 -DPASS_${_rt_define}=1
                -o "${_rt_shader}" "${_rt_input}"
            DEPENDS "${_rt_dependency}")
        list(APPEND _rt_shaders "${_rt_shader}")
    endforeach()
    # Keep generated binaries outside the asset-copy destination. The demo reads
    # source assets; synchronize both locations even on shader-only builds.
    add_custom_target(EngineRayTracingShader
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/bin/Assets/Shaders"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_rt_shaders} "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_rt_shaders} "${CMAKE_CURRENT_BINARY_DIR}/bin/Assets/Shaders"
        DEPENDS ${_rt_shaders})
    add_dependencies(3DGameEngineDemo EngineRayTracingShader)
endif()
