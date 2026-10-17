local cube_count = 20
local cube_size = 1
local first_height = 1.5
local height_step = 1.25

function on_start()
    assert(scene.set_camera(scene.camera(), {
        position = {9, 4.5, 11}, target = {0, 1, 0},
        fov = 60, near = 0.05, far = 150, move_speed = 6,
    }))
    assert(scene.set_light(scene.light(), {
        azimuth = 25, elevation = 55, color = {1, 1, 1}, intensity = 3,
    }))

    local ground = assert(scene.spawn("Ground", 0, 0, 0, 15))
    assert(scene.set_name(ground, "测试地面"))
    assert(scene.set_material(ground, "material.checkerboard", {
        tilingX = 15, tilingY = 15,
    }))

    for index = 1, cube_count do
        local height = first_height + (index - 1) * height_step
        local id = assert(scene.spawn_soft("Cube", 0, height, 0, cube_size, 10))
        assert(scene.set_name(id, string.format("软体正方体 %02d", index)))
    end
end
