scene_group = "Test"
function on_start()
    local camera = scene.camera() or assert(scene.create_camera("Terrain Camera"))
    assert(scene.set_active_camera(camera))
    local light = scene.light() or assert(scene.create_light("Terrain Sun"))
    assert(scene.set_active_light(light))
    assert(scene.set_light(light, {
        azimuth = 35, elevation = 28, color = {1, 0.92, 0.78}, intensity = 3,
    }))
    local terrain = assert(scene.spawn("Ground", 0, 0, 0, 1, {
        terrain = {world = scene.data_file("terrain-world-main.json")},
    }))
    scene.set_instance_id(terrain, "terrain:main")
    local eye_height = scene.terrain_height(terrain, 0.5, 0.5) + 2
    assert(scene.set_camera(camera, {
        position = {0, eye_height, 0}, target = {0, eye_height, -40},
        fov = 65, near = 0.1, far = 70000, move_speed = 12,
    }))
end

function on_update()
    local status = scene.terrain_streaming()
    assert(status.error == "", status.error)
end
