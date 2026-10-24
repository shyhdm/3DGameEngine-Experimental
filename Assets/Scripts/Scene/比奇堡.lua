scene_group = "Standard"

function on_start()
    scene.set_camera(scene.camera(), {position = {0, 3, 8}, target = {0, 0, 0}, fov = 60})
end

function on_update(dt)
end

-- engine.scene-instances.begin
scene_instances = { version = 1, file = "scene.json" }
-- engine.scene-instances.end
