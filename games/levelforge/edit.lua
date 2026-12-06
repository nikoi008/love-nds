-- The level editor. Bottom screen: a 16 x 10 tile window onto the level, a
-- row of tools and a row of buttons. Top screen: the whole level at 4 pixels
-- per tile, with a frame showing where the bottom window is.
local Level = require("level")
local Art = require("art")
local Snd = require("snd")
local UI = require("ui")

local Edit = {}
local TS, W, H = Level.TS, Level.W, Level.H
local VW, VH = 16, 10

local grid, slot
local cx, cy = 0, 0
local tool = 3
local msg, msg_t = "", 0
local painting, last_tx, last_ty = false, nil, nil
local dragx, dragy
local view, ov                      -- SpriteBatches
local view_extra, ov_extra
local view_key, ov_ver, ver = nil, -1, 0
local clr_armed = false
local snd_t = 0
local hold = 0

local TOOLS = {
    { name = "Hand (drag to scroll)", icon = "H" },
    { name = "Eraser", icon = "X", c = "." },
    { name = "Ground", c = "#" },
    { name = "Brick", c = "B" },
    { name = "Platform", c = "=" },
    { name = "Spikes", c = "^" },
    { name = "Gear (coin)", c = "o" },
    { name = "Spring", c = "S" },
    { name = "Start", c = "P" },
    { name = "Goal", c = "G" },
    { name = "Crawler", c = "c" },
    { name = "Spiker (no stomp)", c = "k" },
    { name = "Flutter", c = "f" },
}

local BUTTONS = {
    { x = 0, y = 176, w = 64, h = 16, label = "PLAY", act = "play" },
    { x = 64, y = 176, w = 64, h = 16, label = "SAVE", act = "save" },
    { x = 128, y = 176, w = 64, h = 16, label = "LOAD", act = "load" },
    { x = 192, y = 176, w = 64, h = 16, label = "CLEAR", act = "clear" },
}

local function say(t) msg, msg_t = t, 180 end

-- grid == nil keeps what is being edited (coming back from a test or a picker)
function Edit.enter(g, sl, message)
    if g then
        grid, slot = Level.copy(g), sl
        cx, cy, ver = 0, 0, ver + 1
        -- start looking at the start sign
        local sx, sy = Level.find(grid, "P")
        if sx then cx = math.max(0, math.min(W - VW, sx - 3)); cy = math.max(0, math.min(H - VH, sy - 5)) end
    end
    if not grid then grid, slot = Level.empty(), nil; ver = ver + 1 end
    view = view or love.graphics.newSpriteBatch(Art.tiles, 200)
    ov = ov or love.graphics.newSpriteBatch(Art.tiles, 1100)
    view_key, ov_ver = nil, -1
    clr_armed, painting = false, false
    if message then say(message) end
end

function Edit.grid() return grid end
function Edit.slot() return slot end
function Edit.set_slot(i) slot = i end

local function place(tx, ty)
    if tx < 0 or tx >= W or ty < 0 or ty >= H then return end
    local t = TOOLS[tool]
    if not t.c then return end
    if grid[ty + 1][tx + 1] == t.c then return end
    if t.c == "P" or t.c == "G" then Level.clear_char(grid, t.c) end
    grid[ty + 1][tx + 1] = t.c
    ver = ver + 1
    if snd_t <= 0 then Snd.play(t.c == "." and "erase" or "place"); snd_t = 5 end
end

local function paint_to(tx, ty)
    if last_tx then
        local dx, dy = tx - last_tx, ty - last_ty
        local n = math.max(math.abs(dx), math.abs(dy))
        for i = 1, n do place(last_tx + dx * i // n, last_ty + dy * i // n) end
        if n == 0 then place(tx, ty) end
    else
        place(tx, ty)
    end
    last_tx, last_ty = tx, ty
end

local function scroll(dx, dy)
    local nx = math.max(0, math.min(W - VW, cx + dx))
    local ny = math.max(0, math.min(H - VH, cy + dy))
    if nx ~= cx or ny ~= cy then cx, cy = nx, ny; love.nds.redrawBottom() end
end

function Edit.update(dt)
    if snd_t > 0 then snd_t = snd_t - 1 end
    if msg_t > 0 then
        msg_t = msg_t - 1
        if msg_t == 0 then love.nds.redrawBottom() end
    end
    local kb = love.keyboard.isDown
    local dx = (kb("right") and 1 or 0) - (kb("left") and 1 or 0)
    local dy = (kb("down") and 1 or 0) - (kb("up") and 1 or 0)
    if dx ~= 0 or dy ~= 0 then
        if hold == 0 or (hold > 15 and hold % 4 == 0) then scroll(dx, dy) end
        hold = hold + 1
    else
        hold = 0
    end
end

function Edit.keypressed(k)
    if k == "q" then scroll(-8, 0) elseif k == "w" then scroll(8, 0)
    elseif k == "return" then Edit.press("play")
    elseif k == "escape" then Game.go("menu") end
end

function Edit.press(act)
    Snd.play("click")
    if act ~= "clear" then clr_armed = false end
    if act == "play" then
        if not Level.find(grid, "G") then Snd.play("error"); say("Place a goal first!"); love.nds.redrawBottom(); return end
        Game.go("play", grid, { back = "edit", title = "Test play" })
    elseif act == "save" then Game.go("pick", "save", grid)
    elseif act == "load" then Game.go("pick", "load")
    elseif act == "clear" then
        if clr_armed then
            grid = Level.empty(); slot = nil; ver = ver + 1; clr_armed = false
            say("Level cleared"); Snd.play("erase")
        else
            clr_armed = true; say("Tap CLEAR again to wipe the level")
        end
        love.nds.redrawBottom()
    end
end

function Edit.mousepressed(x, y)
    if y >= 176 then
        for _, b in ipairs(BUTTONS) do if UI.hit(b, x, y) then Edit.press(b.act) return end end
    elseif y >= 160 then
        local i = x // 16 + 1
        if TOOLS[i] then tool = i; Snd.play("click"); love.nds.redrawBottom() end
    else
        local tx, ty = cx + x // 16, cy + y // 16
        if TOOLS[tool].icon == "H" then
            dragx, dragy = x, y
        else
            painting, last_tx, last_ty = true, nil, nil
            paint_to(tx, ty)
        end
        love.nds.redrawBottom()
    end
end

function Edit.mousemoved(x, y)
    if painting then
        if y < 160 then paint_to(cx + x // 16, cy + y // 16); love.nds.redrawBottom() end
    elseif dragx then
        local ddx, ddy = (dragx - x) // 16, (dragy - y) // 16
        if ddx ~= 0 or ddy ~= 0 then
            scroll(ddx, ddy)
            dragx, dragy = dragx - ddx * 16, dragy - ddy * 16
        end
    end
end

function Edit.mousereleased()
    painting, last_tx, last_ty, dragx = false, nil, nil, nil
end

local function counts()
    local e = Level.count(grid, "c") + Level.count(grid, "k") + Level.count(grid, "f")
    return Level.count(grid, "o"), e
end

function Edit.draw_bottom()
    local g = love.graphics
    g.clear(0.45, 0.7, 0.95)
    local key = cx * 100 + cy + ver * 100000
    if key ~= view_key then
        view_extra = Art.fill(view, grid, cx, cy, cx + VW - 1, cy + VH - 1, true)
        view_key = key
    end
    g.push()
    g.translate(-cx * TS, -cy * TS)
    g.draw(view)
    Art.draw_extra(view_extra, 0, nil)
    g.pop()
    -- grid lines and the level's edge
    g.setColor(0, 0, 0, 0.12)
    for i = 1, VW - 1 do g.line(i * 16, 0, i * 16, 160) end
    for i = 1, VH - 1 do g.line(0, i * 16, 256, i * 16) end
    g.setColor(1, 1, 1)
    -- tools
    g.setColor(0.12, 0.14, 0.24)
    g.rectangle("fill", 0, 160, 256, 32)
    g.setColor(1, 1, 1)
    for i, t in ipairs(TOOLS) do
        local x = (i - 1) * 16
        if i == tool then
            g.setColor(0.95, 0.75, 0.2); g.rectangle("fill", x, 160, 16, 16); g.setColor(1, 1, 1)
        end
        if t.icon then g.print(t.icon, x + 4, 162)
        elseif Art.ENEMY_FRAME[t.c] then g.draw(Art.chars, Art.cq[Art.ENEMY_FRAME[t.c]], x, 160)
        else
            local q = ({ ["#"] = 0, B = 2, ["="] = 3, ["^"] = 4, o = 8, S = 5, P = 7, G = 10 })[t.c]
            g.draw(Art.tiles, Art.tq[q], x, 160)
        end
    end
    for _, b in ipairs(BUTTONS) do UI.button(b, b.act == "clear" and clr_armed) end
end

function Edit.draw_top()
    local g = love.graphics
    g.setColor(0.08, 0.1, 0.2)
    g.rectangle("fill", 0, 0, 256, 192)
    g.setColor(0.45, 0.7, 0.95)
    g.rectangle("fill", 0, 40, 256, 64)
    g.setColor(1, 1, 1)
    if ov_ver ~= ver then
        ov_extra = Art.fill(ov, grid, 0, 0, W - 1, H - 1, true, 0.25)
        ov_ver = ver
    end
    g.push()
    g.translate(0, 40)
    g.draw(ov)
    for i = 1, #ov_extra do
        local e = ov_extra[i]
        if e[1] == "o" then g.setColor(1, 0.85, 0.2) elseif e[1] == "G" then g.setColor(0.3, 1, 0.4)
        elseif e[1] == "S" then g.setColor(1, 0.5, 0.8) else g.setColor(1, 0.2, 0.2) end
        g.rectangle("fill", e[2] // 4 + 1, e[3] // 4 + 1, 2, 2)
    end
    g.setColor(1, 1, 1)
    g.rectangle("line", cx * 4 + 0.5, cy * 4 + 0.5, VW * 4, VH * 4)
    g.pop()
    local coins, enemies = counts()
    UI.shadow("PIXEL FORGE - editor", 8, 8)
    UI.shadow("Tool: " .. TOOLS[tool].name, 8, 112)
    UI.shadow(("gears %d   enemies %d   %s"):format(coins, enemies, slot and ("slot " .. slot) or "unsaved"), 8, 128)
    UI.shadow("D-pad scroll  L/R jump  START play", 8, 148)
    if msg_t > 0 then UI.shadow(msg, 8, 168) end
end

return Edit
