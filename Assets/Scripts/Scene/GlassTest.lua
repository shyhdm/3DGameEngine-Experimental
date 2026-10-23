scene_group = "Test"
-- 明亮玻璃测试房：正面和前半屋顶开放，方便观察折射与窗格投影。
local function object(prefab, name, position, scale, material, parameters, rotation, collision)
    local id = assert(scene.spawn(prefab, position[1], position[2], position[3], 1, collision ~= false))
    assert(scene.set_name(id, name))
    assert(scene.set_static(id, true))
    assert(scene.set_scale(id, scale[1], scale[2], scale[3]))
    assert(scene.set_material(id, material, parameters))
    if rotation then assert(scene.set_rotation(id, rotation[1], rotation[2], rotation[3])) end
    return id
end

local function wall(name, position, scale, color, collision)
    local id = object("Cube", name, position, scale, "material.standard", {
        color = color, metallic = 0, roughness = 0.9, emissiveStrength = 0,
    }, nil, collision)
    assert(scene.set_multi_selection_disabled(id, true))
    return id
end

local function glass(prefab, name, position, material, rotation)
    local id = object(prefab, name, position, {1, 1, 1}, material, nil, rotation)
    assert(scene.set_static(id, false))
    -- 摩擦负责滑动接触，阻尼让滚动和拖拽释放后的运动也能逐渐停下。
    assert(scene.set_physics(id, {
        static_friction = 0.85, dynamic_friction = 0.70, restitution = 0.05,
        linear_damping = 0.35, angular_damping = 0.8,
    }))
    -- 仍由密度和碰撞体积决定质量。
    return id
end

function on_start()
    local white = {0.86, 0.88, 0.87}
    local cyan = {0.02, 0.92, 0.72}
    local blue = {0.035, 0.16, 0.95}
    local red = {0.95, 0.035, 0.08}
    local frame = {0.36, 0.34, 0.28}
    -- 地板顶面保持 y=0，只减薄底部；可视几何与碰撞体一致。
    local floor = wall("房间·浅色地板", {0, -0.06, 0}, {8.2, 0.12, 8.2}, white)
    assert(scene.set_physics(floor, {
        static_friction = 0.9, dynamic_friction = 0.75, restitution = 0.05,
    }))
    -- 薄几何线条略高于地板，避免共面闪烁；不参与碰撞。
    for i = -5, 5 do
        local offset = i * 0.75
        wall("地砖·纵缝 " .. i, {offset, 0.002, 0}, {0.018, 0.004, 8}, {0.43, 0.48, 0.48}, false)
        wall("地砖·横缝 " .. i, {0, 0.002, offset}, {8, 0.004, 0.018}, {0.43, 0.48, 0.48}, false)
    end
    wall("房间·青色左墙", {-4.1, 2.5, 0}, {0.2, 5, 8.4}, cyan)
    wall("房间·蓝色后墙", {0, 2.5, -4.1}, {8.2, 5, 0.2}, blue)
    wall("房间·后段顶板", {0, 5.1, -2.6}, {8.4, 0.2, 3}, white)

    -- 右墙保留宽大采光口，不放额外玻璃窗片，以便单独观察测试物体。
    wall("窗墙·下沿", {4.1, 0.25, 0}, {0.2, 0.5, 8.4}, red)
    wall("窗墙·上沿", {4.1, 4.75, 0}, {0.2, 0.5, 8.4}, red)
    wall("窗墙·后沿", {4.1, 2.5, -3.8}, {0.2, 4, 0.8}, red)
    wall("窗墙·前沿", {4.1, 2.5, 3.8}, {0.2, 4, 0.8}, red)
    for _, y in ipairs({0.5, 4.5}) do
        wall("窗框·横边 " .. y, {4.04, y, 0}, {0.16, 0.08, 6.8}, frame)
    end
    for _, z in ipairs({-3.4, -1.7, 0, 1.7, 3.4}) do
        wall("窗框·竖梃 " .. z, {4.04, 2.5, z}, {0.16, 4, 0.055}, frame)
    end
    wall("窗框·中横梃", {4.04, 2.5, 0}, {0.16, 0.055, 6.8}, frame)

    -- 五个可参与物理模拟的玻璃模型；初始底面距地板 0.01，避免穿插。
    -- 正面观察：方块在左，圆环居中，琥珀圆柱在其左后方，球体在右，三棱柱在右后方。
    glass("Cube", "玻璃·透明方块", {-1.9, 0.51, 0.35}, "material.glass.clear")
    glass("Cylinder", "玻璃·琥珀圆柱", {-0.3, 0.51, -0.8}, "material.glass.amber")
    glass("Torus", "玻璃·色散圆环", {0.1, 0.86, 0.15}, "material.glass.dispersive", {90, 0, 0})
    glass("Sphere", "玻璃·透明球", {2.0, 0.51, 0.55}, "material.glass.clear")
    -- 使用默认模型，高度与圆柱一致，保持单位缩放；底面距地板 0.01。
    glass("TriangularPrism", "玻璃·色散三棱柱", {1.65, 0.51, -1.3}, "material.glass.dispersive", {0, 25, 0})

    assert(scene.set_name(scene.light(), "窗外·日光"))
    assert(scene.set_light(scene.light(), {
        azimuth = 75, elevation = 28, color = {1, 0.98, 0.94}, intensity = 6,
        angular_diameter = 0.53,
    }))
    -- 仅使用窗外日光；大窗、开放屋顶和浅色地板保留室内采光。
    assert(scene.set_name(scene.camera(), "玻璃房观察相机"))
    assert(scene.set_camera(scene.camera(), {
        position = {0.6, 4.2, 9.2}, target = {0, 0.85, -0.1}, fov = 48,
        near = 0.03, far = 100, move_speed = 3,
    }))
end

