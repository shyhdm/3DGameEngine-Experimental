scene_group = "Test"
local function structure(name, position, scale, color)
    local id = assert(scene.spawn("Cube", position[1], position[2], position[3], 1, true))
    assert(scene.set_name(id, name))
    assert(scene.set_multi_selection_disabled(id, true))
    assert(scene.set_static(id, true))
    assert(scene.set_scale(id, scale[1], scale[2], scale[3]))
    assert(scene.set_material(id, "material.standard", {
        color = color, metallic = 0, roughness = 0.9, specular = 0.04, ambient = 1,
    }))
    return id
end

function on_start()
    local white = {0.78, 0.78, 0.75}
    local floor = {0.78, 0.78, 0.75}
    local blue = {0.12, 0.25, 0.92}
    local green = {0.20, 0.88, 0.16}
    local red = {0.68, 0.10, 0.065}
    structure("大厅·地板", {0, -0.2, 0}, {24.8, 0.4, 40.8}, floor)
    structure("大厅·蓝色反弹墙", {-12.2, 4.5, 0}, {0.4, 9, 40.8}, blue)
    structure("大厅·绿色后墙", {0, 4.5, -20.2}, {24, 9, 0.4}, green)
    structure("大厅·红色前墙", {0, 4.5, 20.2}, {24, 9, 0.4}, red)
    structure("侧窗·下墙", {12.2, 0.65, 0}, {0.4, 1.3, 40.8}, white)
    structure("侧窗·上墙", {12.2, 7.45, 0}, {0.4, 3.1, 40.8}, white)
    local windows = {-15, -9, -3, 3, 9, 15}
    local edge = -20.4
    for i, center in ipairs(windows) do
        local left = center - 1.7
        structure("侧窗·窗间墙 " .. i, {12.2, 3.6, (edge + left) * 0.5}, {0.4, 4.6, left - edge}, white)
        edge = center + 1.7
    end
    structure("侧窗·末端墙", {12.2, 3.6, (edge + 20.4) * 0.5}, {0.4, 4.6, 20.4 - edge}, white)
    structure("天窗·左顶板", {-7.7, 9.2, 0}, {9.4, 0.4, 40.8}, white)
    structure("天窗·右顶板", {7.7, 9.2, 0}, {9.4, 0.4, 40.8}, white)
    structure("天窗·前顶板", {0, 9.2, 12.2}, {6, 0.4, 16.4}, white)
    structure("天窗·后顶板", {0, 9.2, -12.2}, {6, 0.4, 16.4}, white)
    for row, z in ipairs({-15, -9, -3, 3, 9, 15}) do
        structure("柱廊·左柱 " .. row, {-5.5, 4.5, z}, {0.9, 9, 0.9}, white)
        structure("柱廊·右柱 " .. row, {5.5, 4.5, z}, {0.9, 9, 0.9}, white)
    end
    assert(scene.set_name(scene.camera(), "大厅观察相机"))
    assert(scene.set_camera(scene.camera(), {
        position = {0.5, 2.2, 16.5}, target = {1.0, 3.6, -12},
        fov = 72, near = 0.03, far = 150, move_speed = 5,
    }))
    assert(scene.set_name(scene.light(), "侧窗与天窗太阳"))
    assert(scene.set_light(scene.light(), {
        azimuth = 75, elevation = 12,
        color = {1, 0.97, 0.92}, intensity = 10, angular_diameter = 0.53,
    }))
end
