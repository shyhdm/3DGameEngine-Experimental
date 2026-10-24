-- Stable array order is the terrain paint layer ID; append entries, do not reorder.
-- gpu_resolution controls resident copies; original .tex images remain lossless 4K.
return {
    gpu_resolution = 4096,
    textures = {
        { id = "farm_soil", name = "农田土壤", file = "Textures/terrain/farm_soil.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "dry_river_pebbles", name = "干河床卵石", file = "Textures/terrain/dry_river_pebbles.tex", tile_meters = 2, height_meters = 0.08, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "rocky_terrain", name = "岩石地表", file = "Textures/terrain/rocky_terrain.tex", tile_meters = 8, height_meters = 0.08, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "farm_furrows", name = "农田垄沟", file = "Textures/terrain/farm_furrows.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "clean_pebbles", name = "洁净卵石", file = "Textures/terrain/clean_pebbles.tex", tile_meters = 2, height_meters = 0.08, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "large_pebbles", name = "大颗卵石", file = "Textures/terrain/large_pebbles.tex", tile_meters = 2, height_meters = 0.08, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "gravel_floor", name = "碎石地面", file = "Textures/terrain/gravel_floor.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "brown_mud_leaves_01", name = "落叶泥地 01", file = "Textures/terrain/brown_mud_leaves_01.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "mud_cracked_dry_03", name = "干裂泥土 03", file = "Textures/terrain/mud_cracked_dry_03.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "forest_leaves_04", name = "林地落叶 04", file = "Textures/terrain/forest_leaves_04.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "snow_03", name = "积雪 03", file = "Textures/terrain/snow_03.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "snow_02", name = "积雪 02", file = "Textures/terrain/snow_02.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "brown_mud_03", name = "棕色泥地 03", file = "Textures/terrain/brown_mud_03.tex", tile_meters = 2, height_meters = 0.04, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "Grass004", name = "翠绿草地 004", file = "Textures/terrain/Grass004.tex", tile_meters = 10.70, height_meters = 0.04, pom = false, roughness_scale = 2.00, roughness_offset = 0.28, normal_strength = 1 },
        { id = "rocky_sand", name = "碎石沙地", file = "Textures/terrain/rocky_sand.tex", tile_meters = 2, height_meters = 0.077, pom = false, roughness_scale = 1, roughness_offset = 0, normal_strength = 1 },
        { id = "spongebob_beach", name = "海绵宝宝海滩地形纹理", file = "Textures/terrain/spongebob_beach.tex", tile_meters = 4, height_meters = 0, pom = false, roughness_scale = 1, roughness_offset = 0.04, normal_strength = 0.25 },
    }
}
