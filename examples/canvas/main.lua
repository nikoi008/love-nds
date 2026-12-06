-- Canvas example. A canvas is a picture you draw into with the normal
-- love.graphics functions and then draw like an image.
--
--  * "low" is a 128x48 canvas redrawn every frame and shown at twice the size:
--    the chunky pixel look of a low-resolution game.
--  * "ground" is drawn once (a tile map) and then only copied, which is much
--    cheaper than drawing the tiles again every frame. Touching the bottom
--    half adds a mark to it: a canvas keeps what was drawn into it.
--
-- A: switch the low-resolution canvas off and on. All canvases together have
-- to fit 128 KB of texture memory (a 256x192 one is 96 KB), and a canvas
-- has 5 bits per colour and one bit of alpha.
local low, ground, tiles
local balls, frames, use_low = {}, 0, true

function love.load()
    tiles = love.graphics.newImage("gfx/tiles.png")
    local w, h = tiles:getDimensions()
    local a = love.graphics.newQuad(0, 0, 16, 16, w, h)
    local b = love.graphics.newQuad(16, 0, 16, 16, w, h)

    low = love.graphics.newCanvas(128, 48)
    ground = love.graphics.newCanvas(256, 96)
    ground:renderTo(function()
        for y = 0, 5 do
            for x = 0, 15 do
                love.graphics.draw(tiles, (x + y) % 2 == 0 and a or b, x * 16, y * 16)
            end
        end
    end)
    for i = 1, 5 do
        balls[i] = { x = 20 + i * 18, y = 8 + i * 6, dx = (i % 2 == 0) and 1 or -1, dy = 1 }
    end
end

function love.update()
    frames = frames + 1
    for _, s in ipairs(balls) do
        s.x, s.y = s.x + s.dx, s.y + s.dy
        if s.x < 5 or s.x > 123 then s.dx = -s.dx end
        if s.y < 5 or s.y > 43 then s.dy = -s.dy end
    end
end

function love.mousepressed(x, y)
    if y >= 96 then
        ground:renderTo(function()
            love.graphics.setColor(1, 0.3, 0.3)
            love.graphics.circle("fill", x, y - 96, 5)
            love.graphics.setColor(1, 1, 1)
        end)
    end
end

function love.keypressed(key)
    if key == "x" then use_low = not use_low end        -- the A button
end

local function scene()
    love.graphics.setColor(1, 0.9, 0.2)
    for _, s in ipairs(balls) do love.graphics.circle("fill", s.x, s.y, 5) end
    love.graphics.setColor(1, 1, 1)
    love.graphics.print("128x48", 2, 2)
end

function love.draw()
    if use_low then
        low:renderTo(function()
            love.graphics.clear(0.1, 0.3, 0.2, 1)
            love.graphics.draw(ground, 0, 0, 0, 0.5, 0.5)       -- a canvas drawn into a canvas
            scene()
        end)
        love.graphics.draw(low, 0, 0, 0, 2, 2)                  -- scaled up: big pixels
    else
        love.graphics.clear(0.1, 0.3, 0.2, 1)
        scene()
    end
    love.graphics.draw(ground, 0, 96)                           -- the cached picture
    love.graphics.print("canvases: " .. love.graphics.getStats().canvases ..
                        "  low-res " .. (use_low and "on" or "off") .. " (A)", 4, 98)
    love.graphics.print("touch here to draw", 4, 178)
end
