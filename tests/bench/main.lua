-- love-nds bench: what one call of common functions costs on the DS.
--
-- Every frame runs each test N times and times it with love.timer.getTime;
-- the bottom screen shows the average microseconds per call (the empty loop's
-- cost subtracted), averaged since the start. Not an example: a measuring
-- tool for runtime work. Run it in melonDS or on a DS for ~10 s and read the
-- numbers (they settle after a few seconds).

local g = love.graphics
local getTime = love.timer.getTime
local N = 100
local font

local function nop() end
local sink = 0

local tests = {
    { "empty loop", function() for _ = 1, N do end end },
    { "Lua call", function() for _ = 1, N do nop() end end },
    { "float mul+add", function() local x = sink for _ = 1, N do x = x * 1.01 + 0.5 end sink = x % 7 end },
    { "math.sin", function() local s = math.sin for i = 1, N do s(i) end end },
    { "origin() C call", function() for _ = 1, N do g.origin() end end },
    { "setColor(r,g,b)", function() for _ = 1, N do g.setColor(0.5, 0.25, 0.75) end end },
    { "setColor({..})", function() local c = { 0.5, 0.25, 0.75 } for _ = 1, N do g.setColor(c) end end },
    { "rectangle fill", function() for i = 1, N do g.rectangle("fill", i % 200, 4, 2, 2) end end },
    { "rect 1x1 (star)", function() for i = 1, N do g.rectangle("fill", i % 200, 8, 1, 1) end end },
    { "i % 200 only", function() local x = 0 for i = 1, N do x = i % 200 end sink = x end },
    { "C call 5 args", function() for _ = 1, N do g.origin("fill", 10, 4, 2, 2) end end },
    { "cached fn call", function() local o = g.origin for _ = 1, N do o() end end },
    { "rect const args", function() for _ = 1, N do g.rectangle("fill", 10, 4, 2, 2) end end },
    { "rect alpha 0", function() g.setColor(1, 1, 1, 0) for _ = 1, N do g.rectangle("fill", 10, 4, 2, 2) end g.setColor(1, 1, 1) end },
    { "print 8 chars", function() for i = 1, N // 4 do g.print("love-nds", 0, 12) end end, N // 4 },
    { "draw(image)", nil },
}

local img
local sum, frames = {}, 0

function love.load()
    font = g.newFont(12)
    img = g.newImage("dot.png")
    tests[#tests][2] = function() for i = 1, N do g.draw(img, i % 200, 30) end end
    for i = 1, #tests do sum[i] = 0 end
end

function love.draw()
    g.setFont(font)
    g.setColor(1, 1, 1)
    frames = frames + 1
    for i, t in ipairs(tests) do
        local t0 = getTime()
        t[2]()
        sum[i] = sum[i] + (getTime() - t0)
    end
    g.origin()
    g.setColor(0, 0, 0)
    g.rectangle("fill", 0, 0, 256, 48)
    g.setColor(1, 1, 1)
    g.print(string.format("love-nds bench  %d frames  fps %d", frames, love.timer.getFPS()), 4, 4)
    g.print(string.format("lua heap %d KB  DSi mode %s", collectgarbage("count") // 1,
        love.nds.isDSi() and "yes" or "no"), 4, 20)
end

function love.update()
    if frames == 0 then return end
    local base = sum[1] / (frames * N)
    local out = { "\x1b[0;0Hus per call (loop subtracted)\n\n" }
    for i, t in ipairs(tests) do
        local n = t[3] or N
        local per = sum[i] / (frames * n) - (i > 1 and base or 0)
        out[#out + 1] = string.format("%-17s %7.2f\n", t[1], per * 1e6)
    end
    love.nds.console(table.concat(out))
end
