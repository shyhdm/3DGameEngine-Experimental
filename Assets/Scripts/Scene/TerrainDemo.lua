local terrain = assert(scene.read_terrain("Data/Terrains/TerrainDemo.json"))

local size = 40

local function surface(ground, x, z)
    return assert(scene.terrain_height(ground, x / size + 0.5, z / size + 0.5))
end

function on_start()
    local camera = scene.camera() or assert(scene.create_camera("Demo Camera"))
    assert(scene.set_active_camera(camera))
    assert(scene.set_camera(camera, {
        position = {23, 20, 27}, target = {0, 1.5, 0}, fov = 52, far = 300,
    }))
    local light = scene.light() or assert(scene.create_light("Demo Sun"))
    assert(scene.set_active_light(light))
    assert(scene.set_light(light, {
        azimuth = 35, elevation = 42, color = {1, 0.94, 0.84}, intensity = 3,
    }))

    local ground = assert(scene.spawn("Ground", 0, 0, 0, size, {terrain = terrain}))
    assert(scene.set_name(ground, "Terrain Demo"))
    assert(scene.set_material(ground, "material.standard", {
        color = {0.35, 0.53, 0.24}, roughness = 0.95,
    }))

    local markers = {{-7, -4}, {9, -7}, {1, 10}}
    for i, point in ipairs(markers) do
        local x, z = point[1], point[2]
        local y = surface(ground, x, z)
        local marker = assert(scene.spawn("Cube", x, y + 1.1, z, 1))
        assert(scene.set_name(marker, "Summit " .. i))
        assert(scene.set_static(marker, true))
        assert(scene.set_scale(marker, 0.3, 2.2, 0.3))
        assert(scene.set_material(marker, "material.standard", {
            color = {0.95, 0.55, 0.12}, roughness = 0.5,
        }))
    end

    local drops = {{-4, -2}, {-9, 0}, {7, -5}, {10, -3}, {0, 7}, {3, 3}}
    for i, point in ipairs(drops) do
        local x, z = point[1], point[2]
        local ball = assert(scene.spawn("Sphere", x, surface(ground, x, z) + 3 + i * 0.3, z, 0.9))
        assert(scene.set_name(ball, "Terrain Ball " .. i))
        assert(scene.set_material(ball, "material.standard", {
            color = {0.18 + i * 0.08, 0.35, 0.9 - i * 0.07}, roughness = 0.3,
        }))
    end
end
