-- Error-screen test: raises an error from love.update on the 30th frame,
-- through a nested call so the traceback has several levels.
local frames = 0

local function explode(n)
    if n == 0 then error("intentional test error (frame " .. frames .. ")") end
    return explode(n - 1)
end

function love.update()
    frames = frames + 1
    if frames == 30 then explode(2) end
end

function love.draw()
    love.graphics.rectangle("fill", 10, 10, 50, 50)
end
