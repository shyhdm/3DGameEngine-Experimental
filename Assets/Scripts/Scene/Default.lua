scene_group = "Test"
-- 基础场景默认提供相机和平行光，Lua 负责配置它们和创建场景内容。
function on_start()
    scene.set_camera(scene.camera(), {
        position = {9, 7, 12}, target = {0, 2, 0}, fov = 60,
    })
    scene.set_light(scene.light(), {
        azimuth = 21, elevation = 59, color = {1, 1, 1}, intensity = 3,
    })
    scene.spawn("Ground", 0, 0, 0, 200)
    scene.spawn("Cube", 0, 3, 0, 1)
end

function on_update(dt)
    -- 在这里编写游戏逻辑；物理调试发射、模拟和绘制由 C++ 处理。
end

-- engine.scene-instances.begin
scene_instances = { version = 1, file = "scene.json" }
-- engine.scene-instances.end
