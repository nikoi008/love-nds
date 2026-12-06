-- Dual-screen example: both screens drawn with love.graphics, 30 fps each.
--   love.draw()           the top screen
--   love.draw_screen_1()  the bottom (touch) screen
-- A switches dual-screen mode off and on (off: the bottom screen is the text
-- console again, and only love.draw() is shown). B changes how often the
-- bottom screen is drawn: every 2nd frame (30 fps each screen), every 3rd
-- (top 40 fps, bottom 20), every 4th, or only when you touch it (top 60 fps).
-- Hold L+R and press SELECT for the profiler: it is drawn on the bottom screen.
local floor, balls, frames = nil, {}, 0
local pen = { x = 128, y = 96, down = false }
local taps = 0
local trail = {}
local intervals, which = { 2, 3, 4, 0 }, 1

function love.load()
    local img = love.graphics.newImage("gfx/tiles.png")
    local w, h = img:getDimensions()
    local a = love.graphics.newQuad(0, 0, 16, 16, w, h)
    local b = love.graphics.newQuad(16, 0, 16, 16, w, h)
    floor = love.graphics.newSpriteBatch(img, 192)
    for y = 0, 11 do
        for x = 0, 15 do floor:add((x + y) % 2 == 0 and a or b, x * 16, y * 16) end
    end
    for i = 1, 6 do
        balls[i] = { x = 20 + i * 30, y = 30 + i * 12, dx = (i % 2 == 0) and 2 or -2, dy = (i % 3) + 1 }
    end
end

function love.update(dt)
    frames = frames + 1
    for _, s in ipairs(balls) do
        s.x, s.y = s.x + s.dx, s.y + s.dy
        if s.x < 8 or s.x > 248 then s.dx = -s.dx end
        if s.y < 8 or s.y > 184 then s.dy = -s.dy end
    end
end

function love.mousepressed(x, y)
    pen.down, pen.x, pen.y = true, x, y
    taps = taps + 1
    love.nds.redrawBottom()                 -- needed when the interval is 0
end

function love.mousemoved(x, y)
    pen.x, pen.y = x, y
    love.nds.redrawBottom()
    if pen.down then
        trail[#trail + 1] = { x, y }
        if #trail > 200 then table.remove(trail, 1) end
    end
end

function love.mousereleased()
    pen.down = false
    love.nds.redrawBottom()
end

function love.keypressed(key)
    if key == "x" then                      -- the A button
        love.nds.setDualScreen(not love.nds.isDualScreen())
    elseif key == "z" then                  -- the B button
        which = which % #intervals + 1
        love.nds.setDualInterval(intervals[which])
        love.nds.redrawBottom()
    end
end

-- Top screen: a tiled floor from one SpriteBatch and bouncing balls.
function love.draw()
    love.graphics.draw(floor)
    love.graphics.setColor(1, 0.9, 0.2)
    for _, s in ipairs(balls) do love.graphics.circle("fill", s.x, s.y, 8) end
    love.graphics.setColor(1, 1, 1)
    love.graphics.print("top screen: love.draw()", 4, 4)
    love.graphics.print("frames " .. frames, 4, 20)
end

-- Bottom screen: a stylus pad.
function love.draw_screen_1()
    love.graphics.clear(0.1, 0.12, 0.25)
    love.graphics.setColor(0.4, 0.8, 1)
    for _, p in ipairs(trail) do love.graphics.rectangle("fill", p[1] - 1, p[2] - 1, 3, 3) end
    love.graphics.setColor(1, 1, 1)
    love.graphics.print("bottom screen: love.draw_screen_1()", 4, 4)
    love.graphics.print("touch to draw, taps " .. taps, 4, 20)
    local n = love.nds.getDualInterval()
    love.graphics.print(n == 0 and "bottom: only when touched" or ("bottom: every " .. n .. " frames"), 4, 36)
    love.graphics.print("A: dual on/off   B: bottom rate", 4, 172)
    if pen.down then love.graphics.circle("line", pen.x, pen.y, 6) end
end
