-- The list of levels: three that come with the game, and SLOTS saved by the
-- player (levels/slotN.lvl in the save folder on the SD card).
local Level = require("level")

local Store = {}

Store.SLOTS = 6
Store.DEMOS = { "Green Hills", "Spike Valley", "Sky Garden" }

-- index 1..3 demos, 4.. slots
function Store.count() return #Store.DEMOS + Store.SLOTS end
function Store.is_slot(i) return i > #Store.DEMOS end

local function path(i)
    if i <= #Store.DEMOS then return "levels/demo" .. i .. ".lvl" end
    return "levels/slot" .. (i - #Store.DEMOS) .. ".lvl"
end

function Store.name(i)
    if i <= #Store.DEMOS then return Store.DEMOS[i] end
    return "Slot " .. (i - #Store.DEMOS)
end

-- Returns a grid, or nil if there is none (or it is damaged).
function Store.load(i)
    local text = love.filesystem.read(path(i))
    if not text then return nil end
    local g = Level.parse(text)
    return g
end

-- Returns true, or false and a message (no SD card, ...).
function Store.save(i, grid)
    if not Store.is_slot(i) then return false, "demo levels are read-only" end
    local ok, err = love.filesystem.write(path(i), Level.serialize(grid))
    if not ok then return false, tostring(err or "cannot write (no SD card?)") end
    return true
end

-- A summary of every entry for the pickers: { name, used, coins, enemies }.
function Store.list()
    local out = {}
    for i = 1, Store.count() do
        local g = Store.load(i)
        local e = { name = Store.name(i), used = g ~= nil, slot = Store.is_slot(i) }
        if g then
            e.coins = Level.count(g, "o")
            e.enemies = Level.count(g, "c") + Level.count(g, "k") + Level.count(g, "f")
        end
        out[i] = e
    end
    return out
end

return Store
