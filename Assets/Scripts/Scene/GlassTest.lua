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
    return object("Cube", name, position, scale, "material.standard", {
        color = color, metallic = 0, roughness = 0.9, emissiveStrength = 0,
    }, nil, collision)
end

local function glass(prefab, name, position, material, rotation)
    local id = object(prefab, name, position, {1, 1, 1}, material, nil, rotation)
    assert(scene.set_static(id, false))
    -- Match Opengl_Physx: keep mass computed from density 10 and collision volume.
    return id
end

function on_start()
    local white = {0.86, 0.88, 0.87}
    local green = {0.20, 0.72, 0.55}
    local coral = {0.76, 0.36, 0.36}
    local frame = {0.36, 0.34, 0.28}
    wall("房间·浅色地板", {0, -0.5, 0}, {8.2, 1, 8.2}, white)
    -- 薄几何线条略高于地板，避免共面闪烁；不参与碰撞。
    for i = -5, 5 do
        local offset = i * 0.75
        wall("地砖·纵缝 " .. i, {offset, 0.002, 0}, {0.018, 0.004, 8}, {0.43, 0.48, 0.48}, false)
        wall("地砖·横缝 " .. i, {0, 0.002, offset}, {8, 0.004, 0.018}, {0.43, 0.48, 0.48}, false)
    end
    wall("房间·绿色左墙", {-4.1, 2.5, 0}, {0.2, 5, 8.4}, green)
    wall("房间·浅色后墙", {0, 2.5, -4.1}, {8.2, 5, 0.2}, white)
    wall("房间·后段顶板", {0, 5.1, -2.6}, {8.4, 0.2, 3}, white)

    -- 右墙保留宽大采光口，不放额外玻璃窗片，以便单独观察测试物体。
    wall("窗墙·下沿", {4.1, 0.25, 0}, {0.2, 0.5, 8.4}, coral)
    wall("窗墙·上沿", {4.1, 4.75, 0}, {0.2, 0.5, 8.4}, coral)
    wall("窗墙·后沿", {4.1, 2.5, -3.8}, {0.2, 4, 0.8}, coral)
    wall("窗墙·前沿", {4.1, 2.5, 3.8}, {0.2, 4, 0.8}, coral)
    for _, y in ipairs({0.5, 4.5}) do
        wall("窗框·横边 " .. y, {4.04, y, 0}, {0.16, 0.08, 6.8}, frame)
    end
    for _, z in ipairs({-3.4, -1.7, 0, 1.7, 3.4}) do
        wall("窗框·竖梃 " .. z, {4.04, 2.5, z}, {0.16, 4, 0.055}, frame)
    end
    wall("窗框·中横梃", {4.04, 2.5, 0}, {0.16, 0.055, 6.8}, frame)

    -- 四个可参与物理模拟的玻璃模型；初始底面距地板 0.01，避免穿插。
    -- 正面观察：方块在左，圆环居中，琥珀圆柱在其左后方，球体在右。
    glass("Cube", "玻璃·透明方块", {-1.9, 0.51, 0.35}, "material.glass.clear")
    glass("Cylinder", "玻璃·琥珀圆柱", {-0.3, 0.51, -0.8}, "material.glass.amber")
    glass("Torus", "玻璃·色散圆环", {0.1, 0.86, 0.15}, "material.glass.dispersive", {90, 0, 0})
    glass("Sphere", "玻璃·透明球", {2.0, 0.51, 0.55}, "material.glass.clear")

    assert(scene.set_name(scene.light(), "窗外·日光"))
    assert(scene.set_light(scene.light(), {
        azimuth = 75, elevation = 28, color = {1, 0.98, 0.94}, intensity = 6,
        angular_diameter = 0.53,
    }))
    -- 仅使用窗外日光；大窗、开放屋顶和浅色墙面保留室内采光。
    assert(scene.set_name(scene.camera(), "玻璃房观察相机"))
    assert(scene.set_camera(scene.camera(), {
        position = {0.6, 4.2, 9.2}, target = {0, 0.85, -0.1}, fov = 48,
        near = 0.03, far = 100, move_speed = 3,
    }))
end

