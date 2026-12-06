-- Level data: a grid of 64 x 16 tiles, one character per tile.
--
--   .  empty        #  ground (grass on top)     B  brick
--   =  platform     ^  spikes                    o  coin (gear)
--   S  spring       G  goal beacon               P  start sign
--   c  crawler      k  spiker (not stompable)    f  flutter (flies)
--
-- A level file is plain text, so it can be read and edited anywhere:
--
--   PIXELFORGE 1
--   <16 lines of 64 characters>
--
-- Coordinates in this file are tile units, 0-based (the grid itself is
-- indexed from 1: grid[ty + 1][tx + 1]).

local Level = {}

Level.W, Level.H, Level.TS = 64, 16, 16

local W, H = Level.W, Level.H
local VALID = ".#B=^oSGPckf"

local valid = {}
for i = 1, #VALID do valid[VALID:sub(i, i)] = true end

function Level.empty()
    local g = {}
    for y = 1, H do
        local row = {}
        for x = 1, W do row[x] = "." end
        g[y] = row
    end
    for y = H - 2, H do
        for x = 1, W do g[y][x] = "#" end
    end
    g[H - 3][3] = "P"
    g[H - 3][W - 3] = "G"
    return g
end

function Level.copy(g)
    local c = {}
    for y = 1, H do
        local row, src = {}, g[y]
        for x = 1, W do row[x] = src[x] end
        c[y] = row
    end
    return c
end

-- The tile at (tx, ty). Outside the sides is a wall, above and below is open.
function Level.get(g, tx, ty)
    if tx < 0 or tx >= W then return "#" end
    if ty < 0 or ty >= H then return "." end
    return g[ty + 1][tx + 1]
end

function Level.set(g, tx, ty, c)
    if tx >= 0 and tx < W and ty >= 0 and ty < H then g[ty + 1][tx + 1] = c end
end

-- Where a character is (first one found), or nil.
function Level.find(g, c)
    for y = 1, H do
        local row = g[y]
        for x = 1, W do
            if row[x] == c then return x - 1, y - 1 end
        end
    end
    return nil
end

-- Make sure a tool that may only exist once (start, goal) does.
function Level.clear_char(g, c)
    for y = 1, H do
        local row = g[y]
        for x = 1, W do
            if row[x] == c then row[x] = "." end
        end
    end
end

function Level.serialize(g)
    local lines = { "PIXELFORGE 1" }
    for y = 1, H do lines[#lines + 1] = table.concat(g[y]) end
    return table.concat(lines, "\n") .. "\n"
end

-- Returns a grid, or nil and a message.
function Level.parse(text)
    if type(text) ~= "string" then return nil, "no data" end
    local lines = {}
    for line in text:gmatch("[^\r\n]+") do lines[#lines + 1] = line end
    if #lines < 2 or lines[1]:sub(1, 10) ~= "PIXELFORGE" then
        return nil, "not a Pixel Forge level"
    end
    local g = {}
    for y = 1, H do
        local line = lines[y + 1] or ""
        local row = {}
        for x = 1, W do
            local c = line:sub(x, x)
            row[x] = valid[c] and c or "."
        end
        g[y] = row
    end
    return g
end

-- Count what a level contains (for the HUD and the editor).
function Level.count(g, c)
    local n = 0
    for y = 1, H do
        local row = g[y]
        for x = 1, W do
            if row[x] == c then n = n + 1 end
        end
    end
    return n
end

return Level
