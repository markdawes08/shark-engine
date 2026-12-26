-- Answer the distant beacon with a louder local pulse.
local active, paused = false, false

function on_init()
    shark.audio.set_looping(true)
    shark.audio.set_volume(0.5)
end

function on_fixed_update()
    if shark.input.action("interact").pressed then
        shark.audio.stop()
        active, paused = false, false
    elseif shark.input.action("primary").pressed then
        shark.audio.play()
        active, paused = true, false
    elseif active and shark.input.action("jump").pressed then
        paused = not paused
        if paused then
            shark.audio.pause()
        else
            shark.audio.resume()
        end
    end
end
