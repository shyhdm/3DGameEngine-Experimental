# GitHub source archives and clones without LFS may only contain pointer files.
set(_terrain_files
    "brown_mud_03.tex"
    "brown_mud_leaves_01.tex"
    "clean_pebbles.tex"
    "dry_river_pebbles.tex"
    "farm_furrows.tex"
    "farm_soil.tex"
    "forest_leaves_04.tex"
    "Grass004.tex"
    "gravel_floor.tex"
    "large_pebbles.tex"
    "mud_cracked_dry_03.tex"
    "rocky_sand.tex"
    "rocky_terrain.tex"
    "snow_02.tex"
    "snow_03.tex"
    "spongebob_beach.tex"
)
foreach(_texture IN LISTS _terrain_files)
    set(_file "${CMAKE_CURRENT_LIST_DIR}/../Assets/Textures/terrain/${_texture}")
    if(NOT EXISTS "${_file}")
        message(FATAL_ERROR "Missing ${_texture}. Use a Git clone and run git lfs pull.")
    endif()
    file(SIZE "${_file}" _size)
    if(_size LESS 1024)
        message(FATAL_ERROR "${_texture} is incomplete. Install Git LFS and run git lfs pull.")
    endif()
endforeach()
