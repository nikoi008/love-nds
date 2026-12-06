-- love.errorhandler test: an error in love.update must reach the game's own
-- handler (with the failing stack still visible to debug.traceback), and
-- the loop it returns must run until it returns a value.
local frames = 0

function love.update()
    frames = frames + 1
    if frames == 5 then error("boom at frame 5") end
end

function love.errorhandler(msg)
    local tb = debug.traceback()
    print("errorhandler called: " .. tostring(msg))
    print("traceback shows love.update: " .. tostring(tb:find("love.update", 1, true) ~= nil))
    local n = 0
    return function()
        n = n + 1
        love.event.pump()
        love.graphics.origin()
        love.graphics.clear(0.3, 0, 0)
        love.graphics.print("Error: " .. msg, 4, 4)
        love.graphics.present()
        love.timer.sleep(1 / 60)
        if n == 3 then
            print("errorhandler loop ran " .. n .. " frames")
            return 0
        end
    end
end
