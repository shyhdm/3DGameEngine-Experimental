scene_group = "Test"
-- 四排材质对照，从后往前：反射、表面层、玻璃、其他高级材质。
-- 使用 Setting 中的光追开关、采样、反弹和降噪比较当前引擎的效果。
-- 材质展示保留现有渲染能力，不意味着玻璃焦散等尚未实现的效果已经支持。
local function object(prefab, name, position, size, material, rotation, parameters, scale)
    local id = assert(scene.spawn(prefab, position[1], position[2], position[3], size, true))
    assert(scene.set_name(id, name))
    assert(scene.set_static(id, true))
    assert(scene.set_material(id, material, parameters))
    if rotation then
        assert(scene.set_rotation(id, rotation[1], rotation[2], rotation[3]))
    end
    if scale then
        assert(scene.set_scale(id, scale[1], scale[2], scale[3]))
    end
    return id
end

local function diffuse(prefab, name, position, size, color, rotation, scale)
    return object(prefab, name, position, size, "material.standard", rotation, {
        color = color, metallic = 0, roughness = 0.9,
        ambient = 1, diffuse = 0.8, specular = 0, shininess = 8,
    }, scale)
end

local rows = {
    {
        z = -3.1,
        items = {
            {name = "反射·镜面", material = "material.metal.mirror"},
            {name = "反射·粗糙金属", material = "material.metal.rough"},
            {name = "反射·抛光铝", material = "material.metal.aluminum"},
            {name = "反射·黄金", material = "material.metal.gold"},
            {name = "反射·拉丝黄金", material = "material.metal.brushedgold"},
        },
    },
    {
        z = -1.05,
        items = {
            {name = "表面·哑光塑料", material = "material.plastic.matte"},
            {name = "表面·清漆对照红", material = "material.paint.red.base"},
            {name = "表面·车漆红", material = "material.paint.red.coated"},
            {name = "表面·釉面陶瓷", material = "material.ceramic.glazed"},
            {name = "表面·紫色丝绒", material = "material.fabric.velvet"},
        },
    },
    {
        z = 1.05, background = true,
        items = {
            {name = "玻璃·透明", material = "material.glass.clear"},
            {name = "玻璃·琥珀吸收", material = "material.glass.amber"},
            {name = "玻璃·色散", material = "material.glass.dispersive"},
            {name = "玻璃·粗糙对照", material = "material.glass.clear", parameters = {roughness = 0.35}},
            {name = "透明·混合", material = "material.alpha.blended"},
        },
    },
    {
        z = 3.1,
        items = {
            {name = "高级·虹彩", material = "material.metal.iridescent"},
            {name = "高级·回归反射", material = "material.reflective.retro"},
            {name = "高级·薄片透光", material = "material.translucent.leaf", prefab = "Plane", rotation = {90, 0, 0}},
            {name = "高级·散射玉石", material = "material.volume.jade"},
            {name = "对照·无光照", material = "material.unlit.white"},
        },
    },
}

function on_start()
    assert(scene.set_camera(scene.camera(), {
        position = {0, 11, 17}, target = {0, 1.1, 0}, fov = 48,
        near = 0.05, far = 100, move_speed = 4,
    }))
    assert(scene.set_light(scene.light(), {
        color = {1, 1, 1}, intensity = 0,
    }))

    assert(scene.set_multi_selection_disabled(diffuse("Plane", "Floor", {0, 0, 0}, 1, {0.75, 0.75, 0.75}, nil, {12, 1, 10}), true))
    assert(scene.set_multi_selection_disabled(diffuse("Plane", "BackWall", {0, 3, -5}, 1, {0.75, 0.75, 0.75}, {90, 0, 0}, {12, 1, 6}), true))
    assert(scene.set_multi_selection_disabled(diffuse("Plane", "RedWall", {-6, 3, 0}, 1, {0.65, 0.035, 0.025}, {0, 0, -90}, {6, 1, 10}), true))
    assert(scene.set_multi_selection_disabled(diffuse("Plane", "GreenWall", {6, 3, 0}, 1, {0.03, 0.55, 0.08}, {0, 0, 90}, {6, 1, 10}), true))
    assert(scene.set_multi_selection_disabled(diffuse("Plane", "Ceiling", {0, 6, 0}, 1, {0.75, 0.75, 0.75}, {0, 0, 180}, {12, 1, 10}), true))

    for _, row in ipairs(rows) do
        for column, sample in ipairs(row.items) do
            local x = (column - 3) * 2.25
            diffuse("Cube", sample.name .. "·底座", {x, 0.1, row.z}, 1, {0.15, 0.17, 0.19}, nil, {1.75, 0.2, 1.75})
            object(sample.prefab or "Sphere", sample.name, {x, 0.925, row.z}, 1.45,
                sample.material, sample.rotation, sample.parameters)
            if row.background then
                object("Cube", sample.name .. "·棋盘参照", {x, 0.9, row.z - 0.95}, 1,
                    "material.checkerboard", nil, {roughness = 0.9, specular = 0}, {1.6, 1.3, 0.08})
                diffuse("Cube", sample.name .. "·红色参照", {x - 0.45, 0.9, row.z - 0.88}, 1,
                    {0.7, 0.03, 0.02}, nil, {0.18, 1.3, 0.05})
                diffuse("Cube", sample.name .. "·蓝色参照", {x + 0.45, 0.9, row.z - 0.88}, 1,
                    {0.025, 0.10, 0.7}, nil, {0.18, 1.3, 0.05})
            end
        end
    end

    -- 猴子保留，用曲面和凹面检查反射；两侧镜面板检查多次反弹。
    diffuse("Cube", "Suzanne·底座", {0, 0.75, -4.35}, 1, {0.15, 0.17, 0.19}, nil, {1.7, 1.5, 1})
    object("Suzanne", "Suzanne", {0, 2.3, -4.25}, 1.6, "material.metal.mirror")
    object("Cube", "多次反射·左镜", {-5.85, 1.3, 2}, 1, "material.metal.mirror", nil, nil, {0.08, 2.2, 1.8})
    object("Cube", "多次反射·右镜", {5.85, 1.3, 2}, 1, "material.metal.mirror", nil, nil, {0.08, 2.2, 1.8})

    -- 靠近彩色墙的白块观察间接光串色，悬空块观察接触阴影与软阴影。
    diffuse("Cube", "间接光·红墙白块", {-5.35, 0.35, -4.25}, 0.7, {0.85, 0.85, 0.85})
    diffuse("Cube", "间接光·绿墙白块", {5.35, 0.35, -4.25}, 0.7, {0.85, 0.85, 0.85})
    diffuse("Cube", "阴影·悬空块", {-5.2, 0.9, 0.1}, 0.7, {0.75, 0.75, 0.75})
    object("Cube", "自发光·暖色", {3.0, 2.2, -4.4}, 1, "material.standard", nil, {
        color = {1, 0.7, 0.35}, metallic = 0, roughness = 0.6,
        emissiveColor = {1, 0.5, 0.12}, emissiveStrength = 5,
    }, {0.85, 0.5, 0.5})

    local key = scene.create_point_light("主光·软阴影")
    assert(scene.set_position(key, -2, 4.8, 1))
    assert(scene.set_light(key, {
        color = {1, 0.95, 0.88}, intensity = 110, range = 18, radius = 0.45, enabled = true,
    }))
    local fill = scene.create_point_light("补光·冷色")
    assert(scene.set_position(fill, 3.8, 3.2, -2.8))
    assert(scene.set_light(fill, {
        color = {0.7, 0.85, 1}, intensity = 35, range = 14, radius = 0.15, enabled = true,
    }))
    local spot = scene.create_spot_light("聚光·猴子")
    assert(scene.set_position(spot, 0, 5, -3.7))
    assert(scene.set_rotation(spot, -90, 0, 0))
    assert(scene.set_light(spot, {
        color = {1, 0.9, 0.75}, intensity = 25, range = 8, radius = 0.2,
        inner_angle = 15, outer_angle = 30, enabled = true,
    }))
end
