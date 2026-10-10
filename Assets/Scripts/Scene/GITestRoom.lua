local function matte(model, name, position, scale, color, rotation)
    local id = assert(scene.spawn(model, position[1], position[2], position[3], 1, false))
    assert(scene.set_name(id, name))
    assert(scene.set_static(id, true))
    assert(scene.set_scale(id, scale[1], scale[2], scale[3]))
    if rotation then assert(scene.set_rotation(id, rotation[1], rotation[2], rotation[3])) end
    assert(scene.set_material(id, "material.standard", {
        color = color, metallic = 0, roughness = 1, specular = 0, ambient = 1,
    }))
    return id
end

function on_start()
    assert(scene.set_camera(scene.camera(), {
        position = {0, 1.65, 2.3}, target = {0, 1.15, -1.7},
        fov = 68, near = 0.01, far = 30, move_speed = 2,
    }))
    assert(scene.set_light(scene.light(), {
        azimuth = 45, elevation = 15, intensity = 10,
        color = {1, 0.97, 0.92}, angular_diameter = 0.53,
    }))
    local white = {0.78, 0.78, 0.78}
    matte("Cube", "白色地板", {0, -0.1, 0}, {6.4, 0.2, 6.4}, white)
    matte("Cube", "白色天花板", {0, 3.1, 0}, {6.4, 0.2, 6.4}, white)
    matte("Cube", "白色后墙", {0, 1.5, -3.1}, {6.4, 3, 0.2}, white)
    matte("Cube", "红色反弹墙", {-3.1, 1.5, 0}, {0.2, 3, 6.4}, {0.75, 0.035, 0.025})
    matte("Cube", "蓝色反弹墙", {3.1, 1.5, 0}, {0.2, 3, 6.4}, {0.025, 0.12, 0.75})
    matte("Cube", "窗墙左侧", {-2.1, 1.5, 3.1}, {2.2, 3, 0.2}, white)
    matte("Cube", "窗墙右侧", {2.1, 1.5, 3.1}, {2.2, 3, 0.2}, white)
    matte("Cube", "窗台下墙", {0, 0.4, 3.1}, {2, 0.8, 0.2}, white)
    matte("Cube", "窗洞上墙", {0, 2.8, 3.1}, {2, 0.4, 0.2}, white)
    matte("Cube", "窗框竖条", {0, 1.7, 3.1}, {0.08, 1.8, 0.28}, white)
    matte("Cube", "红墙旁白色方块", {-2.15, 0.5, -1.25}, {0.9, 1, 0.9}, white)
    matte("Cube", "蓝墙旁白色方块", {2.15, 0.5, -1.25}, {0.9, 1, 0.9}, white)
    matte("Cube", "中央遮挡块", {-0.6, 0.85, -0.8}, {1.1, 1.7, 1.1}, white, {0, 18, 0})
    matte("Sphere", "阴影内白球", {0.8, 0.5, -2}, {0.5, 0.5, 0.5}, white)
    matte("Cube", "后墙遮光顶板", {0, 1.5, -2.5}, {1.7, 0.15, 0.85}, white)
    matte("Cube", "遮光区白色参照", {0, 0.3, -2.55}, {0.55, 0.6, 0.55}, white)
end
