scene_group = "Test"
local display_size = 2.4
local gap = 0.45

-- Keep the overview lightweight; these assets remain available as prefabs.
local excluded_models = {
    ["Models/SampleAssets/Sponza.glb"] = true,
}

function on_start()
    local models = {}
    for _, model in ipairs(scene.prefabs("Models/SampleAssets/")) do
        if not excluded_models[model.model] then
            models[#models + 1] = model
        end
    end
    local columns = math.max(1, math.ceil(math.sqrt(#models)))
    local rows = math.max(1, math.ceil(#models / columns))
    local pitch = display_size + gap
    local width, depth = columns * pitch, rows * pitch
    local span = math.max(width, depth)

    local ground = assert(scene.spawn("Ground", 0, 0, 0, span + 4))
    assert(scene.set_material(ground, "material.standard"))
    scene.set_camera(scene.camera(), {
        position = {span * 0.72, span * 0.95, span * 0.98},
        target = {0, display_size * 0.4, 0},
        fov = 55, near = 0.05, far = math.max(100, span * 6),
        move_speed = 6,
    })
    scene.set_light(scene.light(), {
        azimuth = 21, elevation = 59, color = {1, 1, 1}, intensity = 3,
    })

    for index, model in ipairs(models) do
        local low, high = model.bounds_min, model.bounds_max
        local extent = math.max(high[1] - low[1], high[2] - low[2], high[3] - low[3], 0.001)
        local scale = math.max(0.001, math.min(1000, display_size / extent))
        local column = (index - 1) % columns
        local row = math.floor((index - 1) / columns)
        local x = (column - (columns - 1) / 2) * pitch - (low[1] + high[1]) * 0.5 * scale
        local y = 0.02 - low[2] * scale
        local z = (row - (rows - 1) / 2) * pitch - (low[3] + high[3]) * 0.5 * scale
        local id = assert(scene.spawn(model.name, x, y, z, scale, false))
        if model.name == "VirtualCity" or model.name == "PlaysetLightTest" or model.name == "GlassBrokenWindow" then
            assert(scene.set_multi_selection_disabled(id, true))
        end
    end

    -- Imported model lights become child objects during spawning.
    scene.remove_point_lights()
end
