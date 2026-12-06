-- Images, quads and the tile batches shared by the game and the editor.
local Level = require("level")

local Art = {}
local TS, W, H = Level.TS, Level.W, Level.H
local get = Level.get

local tiles, chars, bg
local tq, cq = {}, {}

function Art.load()
    tiles = love.graphics.newImage("gfx/tiles.png")
    chars = love.graphics.newImage("gfx/chars.png")
    bg = love.graphics.newImage("gfx/bg.png")
    tiles:setFilter("nearest", "nearest")
    chars:setFilter("nearest", "nearest")
    local tw, th = tiles:getDimensions()
    local cw, ch = chars:getDimensions()
    for i = 0, 15 do
        tq[i] = love.graphics.newQuad((i % 8) * 16, (i // 8) * 16, 16, 16, tw, th)
        cq[i] = love.graphics.newQuad((i % 8) * 16, (i // 8) * 16, 16, 16, cw, ch)
    end
    Art.tiles, Art.chars, Art.bg = tiles, chars, bg
    Art.tq, Art.cq = tq, cq
end

-- the first character frame of each enemy kind (editor icons)
local ENEMY_FRAME = { c = 5, k = 8, f = 10 }
Art.ENEMY_FRAME = ENEMY_FRAME

-- Tile quad of a static cell (nil for empty or animated cells).
local function static_quad(g, tx, ty, c, editor)
    if c == "#" then
        return get(g, tx, ty - 1) == "#" and tq[1] or tq[0]
    elseif c == "B" then return tq[2]
    elseif c == "=" then return tq[3]
    elseif c == "^" then return tq[4]
    elseif c == "P" then return tq[7]
    elseif editor then
        if c == "o" then return tq[8] elseif c == "G" then return tq[10] elseif c == "S" then return tq[5] end
    end
    return nil
end

-- Fill a SpriteBatch with the cells tx0..tx1, ty0..ty1 at world pixel positions
-- (draw it translated by the camera). Returns a list of the animated cells and,
-- in the editor, the enemies: { kind, x, y } to be drawn one by one.
function Art.fill(batch, g, tx0, ty0, tx1, ty1, editor, scale)
    batch:clear()
    local extra = {}
    if tx0 < 0 then tx0 = 0 end
    if ty0 < 0 then ty0 = 0 end
    if tx1 > W - 1 then tx1 = W - 1 end
    if ty1 > H - 1 then ty1 = H - 1 end
    for ty = ty0, ty1 do
        local row = g[ty + 1]
        for tx = tx0, tx1 do
            local c = row[tx + 1]
            if c ~= "." then
                local q = static_quad(g, tx, ty, c, editor)
                if q then
                    if scale then batch:add(q, tx * TS * scale, ty * TS * scale, 0, scale, scale)
                    else batch:add(q, tx * TS, ty * TS) end
                    if c == "S" and not editor then extra[#extra + 1] = { "S", tx * TS, ty * TS } end
                elseif c == "o" or c == "G" or c == "S" then
                    extra[#extra + 1] = { c, tx * TS, ty * TS }
                elseif editor and ENEMY_FRAME[c] then
                    extra[#extra + 1] = { c, tx * TS, ty * TS }
                end
            end
        end
    end
    return extra
end

-- Draw the animated cells (coins, goal, springs) of a list from fill().
function Art.draw_extra(list, frame, spring)
    local gfx = love.graphics
    for i = 1, #list do
        local e = list[i]
        local k = e[1]
        if k == "o" then gfx.draw(tiles, tq[8 + (frame // 8) % 2], e[2], e[3])
        elseif k == "G" then gfx.draw(tiles, tq[10 + (frame // 12) % 2], e[2], e[3])
        elseif k == "S" then
            local down = spring and spring.tx * TS == e[2] and spring.ty * TS == e[3]
            gfx.draw(tiles, tq[down and 6 or 5], e[2], e[3])
        elseif ENEMY_FRAME[k] then gfx.draw(chars, cq[ENEMY_FRAME[k]], e[2], e[3])
        end
    end
end

-- A parallax background: the hills move at a quarter of the camera speed.
function Art.draw_bg(camx, camy)
    local x0 = -((camx // 4) % 256)
    local y = 128 - (camy // 4)
    love.graphics.draw(bg, x0, y)
    love.graphics.draw(bg, x0 + 256, y)
end

return Art
