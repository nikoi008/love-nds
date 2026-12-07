-- love-nds API test suite. A normal LÖVE game: runs on the DS (results on
-- the bottom screen and in the no$gba debug log) and in the host test build
-- (tools/test.sh), where a failure makes the run exit with an error.
--
-- Each tests/api/t_*.lua file returns a table of test functions.

local T = require("tlib")

local suites = {
    "t_compat", "t_graphics", "t_canvas", "t_image", "t_font", "t_math", "t_filesystem",
    "t_audio", "t_sound", "t_input", "t_event", "t_timer", "t_system", "t_camera",
}

local results

function love.load()
    for _, name in ipairs(suites) do
        T.run_suite(name, require(name))
    end
    require("t_event").arm()
    require("t_sound").arm()
    require("t_camera").arm()
    results = T.summary()
    print(results)
    love.nds.console("\x1b[2J" .. results .. "\n")
end

local frames = 0
function love.update()
    frames = frames + 1
    -- Give the event tests one frame of pumping, then finish.
    if frames == 3 then
        T.run_suite("t_event_after_frame", require("t_event").after_frame)
        T.run_suite("t_sound_after_frame", require("t_sound").after_frame)
        T.run_suite("t_camera_after_frame", require("t_camera").after_frame)
        results = T.summary()
        love.nds.console("\x1b[2J" .. results .. "\n")
        print(results)
        if T.failed() > 0 then
            error("API tests failed: " .. T.failed() .. " (see the console)", 0)
        end
        love.event.quit()
    end
end

function love.draw()
    local ok = T.failed() == 0
    love.graphics.setColor(ok and 0.2 or 0.8, ok and 0.7 or 0.2, 0.2)
    love.graphics.rectangle("fill", 0, 0, 256, 192)
end
