find_package(Vulkan QUIET COMPONENTS glslangValidator)
if(WIN32 AND Vulkan_FOUND AND TARGET Vulkan::glslangValidator)
    target_include_directories(3DGameEngine INTERFACE ${Vulkan_INCLUDE_DIRS})
    target_compile_definitions(3DGameEngine INTERFACE ENGINE_VULKAN_RT=1)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl" _rt_source)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/RayReflections.comp" "#version 460\n${_rt_source}")
    set(_rt_shaders)
    foreach(_rt_pass Reflection Indirect Transmission ReflectionBasic IndirectBasic ReflectionClassic IndirectClassic SoftShadows)
        string(TOUPPER "${_rt_pass}" _rt_define)
        set(_rt_shader "${CMAKE_CURRENT_BINARY_DIR}/bin/Assets/Shaders/Ray${_rt_pass}.spv")
        add_custom_command(OUTPUT "${_rt_shader}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/bin/Assets/Shaders"
            COMMAND Vulkan::glslangValidator -V --target-env vulkan1.2 -S comp -DHARDWARE_RAY_QUERY=1 -DPASS_${_rt_define}=1
                -o "${_rt_shader}" "${CMAKE_CURRENT_BINARY_DIR}/RayReflections.comp"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/RayReflections.glsl")
        list(APPEND _rt_shaders "${_rt_shader}")
    endforeach()
    add_custom_target(EngineRayTracingShader DEPENDS ${_rt_shaders})
    add_dependencies(3DGameEngineDemo EngineRayTracingShader)
endif()
