-- love-nds hello: a plain LÖVE program loaded from NitroFS.
--
-- D-pad moves the square, A ("x") changes its colour, B ("z") pauses the
-- spinner, the stylus drags a dot, START ("return") raises a test error,
-- SELECT ("escape") quits.

local util = require("util")        -- nitro:/util.lua, tests require()

local player = { x = 112, y = 80, speed = 120 }
local colours = { {1, 1, 1}, {0.3, 0.6, 1}, {1, 0.3, 0.8} }
local colour = 1
local angle = 0
local paused = false
local touch = nil
local log = {}

local function note(s)
    table.insert(log, 1, s)
    if #log > 4 then log[5] = nil end
end

function love.load()
    love.graphics.setBackgroundColor(0.09, 0.09, 0.16)
    note("love.load ok")
end

function love.keypressed(key)
    note("keypressed " .. key)
    if key == "x" then colour = colour % #colours + 1 end
    if key == "z" then paused = not paused end
    if key == "return" then error("test error from love.keypressed") end
    if key == "escape" then love.event.quit() end
end

function love.mousepressed(x, y) touch = { x = x, y = y } end
function love.mousemoved(x, y) if touch then touch.x, touch.y = x, y end end
function love.mousereleased() touch = nil end

function love.update(dt)
    local k = love.keyboard.isDown
    local s = player.speed * dt
    if k("left") then player.x = player.x - s end
    if k("right") then player.x = player.x + s end
    if k("up") then player.y = player.y - s end
    if k("down") then player.y = player.y + s end
    player.x = util.clamp(player.x, 0, 256 - 32)
    player.y = util.clamp(player.y, 0, 192 - 32)
    if not paused then angle = angle + dt * 2 end
end

function love.draw()
    local g = love.graphics

    g.setColor(1, 0.25, 0.25, 0.65)
    g.rectangle("fill", 16, 16, 80, 56)
    g.setColor(0.25, 1, 0.25, 0.65)
    g.rectangle("fill", 48, 40, 80, 56)

    g.setLineWidth(2)
    g.setColor(1, 1, 0)
    g.rectangle("line", 160, 16, 80, 48)
    g.setLineWidth(1)
    g.setColor(0, 0.8, 1)
    for i = 0, 7 do g.line(160, 80 + i * 4, 240, 112 - i * 4) end

    g.setColor(1, 0.5, 0)
    g.circle("fill", 40, 150, 24)
    g.setLineWidth(3)
    g.setColor(1, 1, 1)
    g.circle("line", 100, 150, 20)
    g.setLineWidth(1)

    -- spinner through the transform stack
    g.push()
    g.translate(200, 150)
    g.rotate(angle)
    g.scale(1 + 0.25 * math.sin(angle * 2))
    for i = 0, 3 do
        g.setColor(i / 3, 1 - i / 3, 1)
        g.rectangle("fill", -16 + (i % 2) * 16, -16 + (i // 2) * 16, 16, 16)
    end
    g.pop()

    local c = colours[colour]
    g.setColor(c[1], c[2], c[3])
    g.rectangle("fill", player.x, player.y, 32, 32)

    if touch then
        g.setColor(1, 1, 1, 0.8)
        g.circle("fill", touch.x, touch.y, 6, 8)
    end

    -- bottom screen: status console
    local used, peak, cap = love.nds.getMemory()
    local st = g.getStats()
    love.nds.console(string.format(
        "\x1b[0;0Hlove-nds hello  %s %s\n\n" ..
        "fps %-3d  cpu %5d us   \n" ..
        "draws %-4d polys %-4d    \n" ..
        "lua heap %4d KB peak %4d KB\n" ..
        "player %3d,%3d          \n\n" ..
        "D-pad move   A colour\nB pause      SELECT quit\n" ..
        "START test error\nstylus drag dot\n\n" ..
        "%-31s\n%-31s\n%-31s\n%-31s\n",
        _VERSION, love.system.getOS(),
        love.timer.getFPS(), love.nds.getCPU(),
        st.drawcalls, st.polygons,
        used // 1024, peak // 1024,
        math.floor(player.x), math.floor(player.y),
        log[1] or "", log[2] or "", log[3] or "", log[4] or ""))
end
