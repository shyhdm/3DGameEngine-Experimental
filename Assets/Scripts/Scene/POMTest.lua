function on_start()
    local ground = assert(scene.spawn("Ground", 0, 0, 0, 1, true))
    assert(scene.set_name(ground, "POM Ground"))
    assert(scene.set_scale(ground, 8, 1, 8))
    assert(scene.set_material(ground, "material.standard", {
        color = {1, 1, 1}, metallic = 0, roughness = 0.85, ambient = 1,
    }))
    assert(scene.set_terrain(ground, {
        enabled = true, resolution = 129, height = 0, lod = false,
        texture = "rocky_sand", tile_meters = 4, height_meters = 0.154, pom = true,
    }))

    local sphere = assert(scene.spawn("Sphere", 0, 0.25, 0, 1, true))
    assert(scene.set_name(sphere, "POM Sphere"))
    assert(scene.set_static(sphere, true))
    assert(scene.set_material(sphere, "material.standard", {
        color = {0.92, 0.92, 0.92}, metallic = 0, roughness = 0.95, specular = 0.04, ambient = 1,
    }))
    assert(scene.set_camera(scene.camera(), {
        position = {1.1, 1.05, 1.4}, target = {0, 0.15, 0},
        fov = 55, near = 0.02, far = 100, move_speed = 2,
    }))
    assert(scene.set_light(scene.light(), {
        azimuth = 125, elevation = 35, color = {1, 0.96, 0.9},
        intensity = 6, angular_diameter = 0.53,
    }))
end
