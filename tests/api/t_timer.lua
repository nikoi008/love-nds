-- love.timer
local T = require("tlib")
local t = {}

function t.time_moves_forward()
    local a = love.timer.getTime()
    love.timer.sleep(2 / 60)
    local b = love.timer.getTime()
    T.ok(b > a, "getTime increases across sleep")
    T.near(b - a, 2 / 59.8261, 0.004, "two vblanks")
end

function t.step_and_delta()
    local dt = love.timer.step()
    T.ok(dt >= 0 and dt <= 0.25, "dt clamped to [0, 0.25]")
    T.eq(love.timer.getDelta(), dt, "getDelta")
    T.eq(math.type(love.timer.getFPS()), "integer", "fps integer")
end

return t
