-- SpriteBatch: a tiled floor plus a few coloured, rotating sprites.
local img, batch, tiles, t = nil, nil, {}, 0

function love.load()
    img = love.graphics.newImage("gfx/tiles.png")
    local w, h = img:getDimensions()
    tiles[1] = love.graphics.newQuad(0, 0, 16, 16, w, h)
    tiles[2] = love.graphics.newQuad(16, 0, 16, 16, w, h)
    batch = love.graphics.newSpriteBatch(img, 400)
    for y = 0, 11 do
        for x = 0, 15 do
            batch:add(tiles[(x + y) % 2 + 1], x * 16, y * 16)
        end
    end
end

function love.update(dt) t = t + dt end

function love.draw()
    love.graphics.draw(batch, 0, 0)
    for i = 1, 4 do
        love.graphics.setColor(i % 2, (i + 1) % 2, 1, 1)
        love.graphics.draw(img, tiles[1], 128 + math.cos(t + i) * 60, 96 + math.sin(t + i) * 40, t * 2, 1, 1, 8, 8)
    end
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.print("batch: " .. batch:getCount() .. " sprites", 4, 4)
end
