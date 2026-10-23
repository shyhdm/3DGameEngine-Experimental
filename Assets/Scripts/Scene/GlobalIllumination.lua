scene_group = "Test"
function on_start()
    local room = assert(scene.spawn("SponzaGI", 0, 0, 0, 1, false))
    assert(scene.set_name(room, "全局光照·Sponza 大厅"))
    assert(scene.set_multi_selection_disabled(room, true))
    assert(scene.set_static(room, true))

    -- SponzaGI 的一层地面：模型原始坐标乘以 0.008。
    -- 碰撞盒顶部略低于可见地面，保留原地面的材质和外观。
    local floor_y = -0.022
    local floor = assert(scene.spawn("Cube", -0.5053, floor_y - 0.15, -0.2811, 1, true))
    assert(scene.set_name(floor, "城堡·一层地面碰撞盒"))
    assert(scene.set_multi_selection_disabled(floor, true))
    assert(scene.set_static(floor, true))
    assert(scene.set_scale(floor, 21.8457, 0.3, 9.7468))
    assert(scene.set_material(floor, "material.standard", {
        color = {0.5, 0.5, 0.5}, metallic = 0, roughness = 0.95,
        emissiveStrength = 0,
    }))

    -- 外围碰撞墙与地面边界重叠；仅参与物理，不新增可见墙体。
    local center_x, center_z = -0.5053, -0.2811
    local width, depth = 21.8457, 9.7468
    local thickness, height = 0.3, 8
    local wall_y = floor_y + height * 0.5 - 0.15
    assert(scene.create_box_collider("城堡·西墙碰撞盒",
        center_x - width * 0.5, wall_y, center_z, thickness, height, depth + thickness))
    assert(scene.create_box_collider("城堡·东墙碰撞盒",
        center_x + width * 0.5, wall_y, center_z, thickness, height, depth + thickness))
    assert(scene.create_box_collider("城堡·北墙碰撞盒",
        center_x, wall_y, center_z - depth * 0.5, width + thickness, height, thickness))
    assert(scene.create_box_collider("城堡·南墙碰撞盒",
        center_x, wall_y, center_z + depth * 0.5, width + thickness, height, thickness))

    local emitter = assert(scene.spawn("Cube", 0, floor_y + 0.5, 0, 1, true))
    assert(scene.set_name(emitter, "城堡·红色自发光正方体"))
    assert(scene.set_static(emitter, false))
    assert(scene.set_material(emitter, "material.standard", {
        color = {1, 0, 0}, metallic = 0, roughness = 0.6,
        emissiveColor = {1, 0, 0}, emissiveStrength = 5,
    }))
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
