# Give each asset a real output/dependency edge. C++ relinks must not copy the
# entire asset tree; CONFIGURE_DEPENDS also discovers newly added source files.
function(engine_sync_assets target source destination)
    file(GLOB_RECURSE assets LIST_DIRECTORIES false CONFIGURE_DEPENDS "${source}/*")
    # Generated assets may not exist when configuring a clean checkout.
    list(APPEND assets ${ARGN})
    list(REMOVE_DUPLICATES assets)
    set(outputs)
    foreach(asset IN LISTS assets)
        file(RELATIVE_PATH relative "${source}" "${asset}")
        set(output "${destination}/${relative}")
        get_filename_component(directory "${output}" DIRECTORY)
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${asset}" "${output}"
            DEPENDS "${asset}"
            VERBATIM)
        list(APPEND outputs "${output}")
    endforeach()
    add_custom_target(${target} ALL DEPENDS ${outputs})
endfunction()
