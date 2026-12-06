-- love-nds example: input. Shows the DS buttons, the LÖVE keys they are
-- mapped to, every event as it arrives, and the stylus.
--
-- SELECT swaps the screens (game on the touch screen), START toggles key
-- repeat. Remapping is done in conf.lua (t.nds.keymap).

local g = love.graphics
local log = {}
local trail = {}
local touching = false

-- name, centre x, centre y of each button box on the drawing of the DS.
local buttons = {
    { "l", 34, 24 }, { "r", 222, 24 },
    { "up", 52, 62 }, { "left", 22, 88 }, { "right", 82, 88 }, { "down", 52, 114 },
    { "x", 204, 62 }, { "y", 174, 88 }, { "a", 234, 88 }, { "b", 204, 114 },
    { "select", 104, 140 }, { "start", 152, 140 },
}
local BW, BH = 28, 13

local function note(s)
    table.insert(log, 1, s)
    log[9] = nil
end

function love.keypressed(key, scancode, isrepeat)
    note(string.format("keypressed %s%s", key, isrepeat and " (repeat)" or ""))
    if key == "escape" then
        local main = love.nds.getMainScreen() == "top" and "bottom" or "top"
        love.nds.setMainScreen(main)
        note("main screen: " .. main)
    elseif key == "return" then
        love.keyboard.setKeyRepeat(not love.keyboard.hasKeyRepeat())
        note("key repeat " .. tostring(love.keyboard.hasKeyRepeat()))
    end
end

function love.keyreleased(key) note("keyreleased " .. key) end
function love.touchpressed(id, x, y) touching = true; trail = { { x, y } }; note(("touchpressed %d,%d"):format(x, y)) end
function love.touchmoved(id, x, y) trail[#trail + 1] = { x, y }; if #trail > 64 then table.remove(trail, 1) end end
function love.touchreleased(id, x, y) touching = false; note(("touchreleased %d,%d"):format(x, y)) end
function love.mousepressed(x, y, b) note(("mousepressed %d,%d b%d"):format(x, y, b)) end
function love.focus(f) note("focus " .. tostring(f)) end

function love.draw()
    g.setColor(0.22, 0.22, 0.28)
    g.rectangle("fill", 2, 8, 252, 150, 14)
    for _, b in ipairs(buttons) do
        local name, x, y = b[1], b[2], b[3]
        local down = love.nds.isDown(name)
        g.setColor(down and 1 or 0.42, down and 0.75 or 0.42, down and 0.2 or 0.48)
        g.rectangle("fill", x - BW / 2, y - BH / 2, BW, BH, 4)
        g.setColor(1, 1, 1)
        g.printf(name, x - 20, y - 7, 40, "center")
        g.setColor(0.55, 0.85, 1)
        g.printf(love.nds.getKey(name) or "-", x - 24, y + 6, 48, "center")
    end
    g.setColor(0.9, 0.9, 0.9)
    g.printf("white: DS button\nblue: LÖVE key", 68, 40, 120, "center")

    if #trail > 1 then
        local pts = {}
        for _, p in ipairs(trail) do pts[#pts + 1] = p[1]; pts[#pts + 1] = p[2] end
        g.setColor(1, 0.4, 0.4, 0.8)
        g.line(pts)
    end
    if touching then
        local x, y = love.mouse.getPosition()
        g.setColor(1, 1, 0)
        g.circle("line", x, y, 6)
    end
    g.setColor(0.8, 0.8, 0.8)
    g.print(("stylus %d,%d%s  game on %s"):format(love.mouse.getX(), love.mouse.getY(),
        love.mouse.isDown(1) and " down" or "", love.nds.getMainScreen()), 4, 162)
    g.print("SELECT: swap screens  START: repeat", 4, 177)

    local lines = { "\x1b[0;0Hinput example: events\n" }
    for i = 1, 8 do lines[#lines + 1] = string.format("%-31s\n", log[i] or "") end
    love.nds.console(table.concat(lines))
end
