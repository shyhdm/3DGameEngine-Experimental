scene_group = "Test"
local function wall(name, x, y, z, sx, sy, sz, color)
    local id = assert(scene.spawn("Cube", x, y, z, 1, true))
    assert(scene.set_name(id, name))
    assert(scene.set_multi_selection_disabled(id, true))
    assert(scene.set_static(id, true))
    assert(scene.set_scale(id, sx, sy, sz))
    assert(scene.set_material(id, "material.standard", {
        color = color, metallic = 0, roughness = 0.95, specular = 0.04,
        ambient = 1, emissiveStrength = 0,
    }))
end

function on_start()
    local white = {0.88, 0.88, 0.86}
    local red = {0.82, 0.20, 0.12}
    local green = {0.18, 0.78, 0.22}
    wall("测试房·地板", 0, -0.1, 0, 5.9, 0.2, 5.9, white)
    wall("测试房·红色反弹墙", 0, 2.75, -2.85, 5.9, 5.5, 0.2, red)
    wall("测试房·绿色反弹墙", 2.85, 2.75, 0, 0.2, 5.5, 5.9, green)
    wall("测试房·浅色接收墙", -2.85, 2.75, 0, 0.2, 5.5, 5.9, white)
    wall("测试房·前墙", 0, 2.75, 2.85, 5.9, 5.5, 0.2, white)
    wall("天窗·左顶板", -1.825, 5.6, 0, 2.05, 0.2, 5.9, white)
    wall("天窗·右顶板", 1.825, 5.6, 0, 2.05, 0.2, 5.9, white)
    wall("天窗·前顶板", 0, 5.6, 1.825, 1.6, 0.2, 2.05, white)
    wall("天窗·后顶板", 0, 5.6, -1.825, 1.6, 0.2, 2.05, white)
    assert(scene.set_name(scene.camera(), "墙壁颜色反弹观察相机"))
    assert(scene.set_camera(scene.camera(), {
        position = {-1.35, 1.45, 2.25}, target = {0, 2.2, -2.2},
        fov = 90, near = 0.03, far = 40, move_speed = 2,
    }))
    assert(scene.set_name(scene.light(), "天窗太阳"))
    assert(scene.set_light(scene.light(), {
        azimuth = 0, elevation = 62, color = {1, 0.98, 0.95},
        intensity = 120, angular_diameter = 0.53,
    }))
end
