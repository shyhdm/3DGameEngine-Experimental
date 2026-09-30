-- Scene contents are defined here. C++ starts with an empty world.
function on_start()
    -- Ground position is its top surface; size is its width and depth.
    assert(scene.spawn("Ground", 0, 0, 0, 200))
    assert(scene.spawn("Cube", 0, 3, 0, 1))
end

function on_update(dt)
    -- Add game logic here. Physics and rendering are handled by the engine.
end
