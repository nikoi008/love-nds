-- DSi memory test: fills the Lua heap in 256 KB steps until the cap stops it,
-- then shows how far it got. Build with: lovends build tests/dsiram --dsi-only
-- (lovends.json here sets dsi_only, so a plain build is DSi-only too).
local blocks = {}
local reached, err

function love.load()
    local _, _, cap = love.nds.getMemory()
    local chunk = string.rep("x", 1024)
    local ok, e = pcall(function()
        while true do
            -- 256 distinct 1 KB strings per step (distinct, so Lua keeps them all)
            local t = {}
            for i = 1, 256 do t[i] = chunk .. #blocks .. ":" .. i end
            blocks[#blocks + 1] = t
        end
    end)
    err = e
    local used, peak = love.nds.getMemory()
    reached = peak
    blocks = {}
    collectgarbage()
    print(string.format("DSi mode: %s", tostring(love.nds.isDSi())))
    print(string.format("cap  %.2f MB", cap / 1048576))
    print(string.format("peak %.2f MB", reached / 1048576))
    print("stopped by: " .. tostring(err):sub(1, 60))
end

function love.draw()
    local _, _, cap = love.nds.getMemory()
    love.graphics.print("DSi mode: " .. tostring(love.nds.isDSi()), 10, 10)
    love.graphics.print(string.format("Lua heap cap: %.2f MB", cap / 1048576), 10, 30)
    love.graphics.print(string.format("filled to:    %.2f MB", reached / 1048576), 10, 50)
    love.graphics.print("stopped by:", 10, 80)
    love.graphics.printf(tostring(err), 10, 100, 236)
end
