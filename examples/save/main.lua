-- Saving to the SD card: a launch counter and a tap counter.
-- Files go to /love/data/<title>/ on the SD card (see conf.lua).
local launches, taps = 0, 0
local status = ""

function love.load()
    local s = love.filesystem.read("save.txt")
    if s then
        launches, taps = s:match("(%d+),(%d+)")
        launches, taps = tonumber(launches) or 0, tonumber(taps) or 0
    end
    launches = launches + 1
    local ok, err = love.filesystem.write("save.txt", launches .. "," .. taps)
    status = ok and "saved" or ("not saved: " .. tostring(err))
end

function love.mousepressed()
    taps = taps + 1
    local ok, err = love.filesystem.write("save.txt", launches .. "," .. taps)
    status = ok and "saved" or ("not saved: " .. tostring(err))
end

function love.keypressed(key)
    if key == "escape" then   -- SELECT: forget everything
        love.filesystem.remove("save.txt")
        launches, taps, status = 0, 0, "save deleted"
    end
end

function love.draw()
    love.graphics.print("Save example", 8, 8)
    love.graphics.print("Launches: " .. launches, 8, 32)
    love.graphics.print("Taps: " .. taps .. "  (tap the screen)", 8, 48)
    love.graphics.print(status, 8, 72)
    love.graphics.print("Folder:", 8, 104)
    love.graphics.print(love.filesystem.getSaveDirectory() ~= "" and love.filesystem.getSaveDirectory() or "no SD card", 8, 120)
    love.graphics.print("SELECT deletes the save", 8, 168)
end
