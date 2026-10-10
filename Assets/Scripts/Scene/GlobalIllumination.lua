function on_start()
    local room = assert(scene.spawn("SponzaGI", 0, 0, 0, 1, false))
    assert(scene.set_name(room, "全局光照·Sponza 大厅"))
    assert(scene.set_static(room, true))
    assert(scene.set_camera(scene.camera(), {
        position = {7, 1.8, 0}, target = {-7, 2.8, 0},
        fov = 65, near = 0.03, far = 100, move_speed = 4,
    }))
    assert(scene.set_name(scene.light(), "中庭太阳"))
    assert(scene.set_light(scene.light(), {
        azimuth = 35, elevation = 72,
        color = {1, 0.97, 0.92}, intensity = 10, angular_diameter = 0.53,
    }))
end
