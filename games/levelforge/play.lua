-- Playing a level. Top screen: the game. Bottom screen: status and buttons.
local Level = require("level")
local Sim = require("sim")
local Art = require("art")
local Snd = require("snd")
local UI = require("ui")

local Play = {}
local TS, W, H = Level.TS, Level.W, Level.H
local gfx = love.graphics

local s, back, index, title
local camx, camy = 0, 0
local batch, extra, built_c0, built_ver
local was_jump = false
local shown_coins, shown_deaths
local win_wait = 0

local buttons = {
    { x = 8, y = 152, w = 76, h = 32, label = "BACK", act = "back" },
    { x = 90, y = 152, w = 76, h = 32, label = "RESTART", act = "restart" },
    { x = 172, y = 152, w = 76, h = 32, label = "NEXT", act = "next" },
}

function Play.enter(grid, opts)
    opts = opts or {}
    back, index, title = opts.back or "menu", opts.index, opts.title or "Test"
    s = Sim.new(grid)
    batch = batch or love.graphics.newSpriteBatch(Art.tiles, 400)
    built_c0, built_ver = nil, nil
    camx, camy = 0, 0
    was_jump = false
    win_wait = 0
    shown_coins, shown_deaths = -1, -1
end

local function has_next() return back == "menu" and index and index < 3 end

local function do_action(a)
    if a == "back" then Game.go(back, index)
    elseif a == "restart" then Sim.reset(s); s.deaths = 0; Snd.play("click"); love.nds.redrawBottom()
    elseif a == "next" and has_next() then
        Game.go("play", require("store").load(index + 1), { back = back, index = index + 1, title = require("store").name(index + 1) })
    end
end

function Play.update(dt)
    local kb = love.keyboard.isDown
    local jump = kb("x")
    local inp = {
        left = kb("left"), right = kb("right"),
        jump_held = jump, jump_pressed = jump and not was_jump,
        run = kb("z"),
    }
    was_jump = jump
    Sim.step(s, inp)
    for _, e in ipairs(s.ev) do Snd.play(e) end

    if s.dead_timer and s.dead_timer >= 60 then Sim.reset(s) end
    if s.won then win_wait = win_wait + 1 end

    local p = s.p
    local tx = (p.x // 16) + 5 - 128 + (p.face * 24)
    tx = math.max(0, math.min(W * TS - 256, tx))
    camx = camx + (tx - camx) // 4
    local ty = (p.y // 16) + 7 - 100
    ty = math.max(0, math.min(H * TS - 192, ty))
    camy = camy + (ty - camy) // 4

    if s.coins ~= shown_coins or s.deaths ~= shown_deaths or s.won then
        shown_coins, shown_deaths = s.coins, s.deaths
        love.nds.redrawBottom()
    end
end

function Play.keypressed(k)
    if k == "return" then do_action("back")
    elseif k == "escape" then do_action("restart")
    elseif s.won and win_wait > 30 and k == "x" then
        if has_next() then do_action("next") else do_action("back") end
    end
end

function Play.mousepressed(x, y)
    for _, b in ipairs(buttons) do
        if UI.hit(b, x, y) and (b.act ~= "next" or has_next()) then
            Snd.play("click")
            do_action(b.act)
            return
        end
    end
end

local function sprite(img, q, x, y, flip)
    if flip then gfx.draw(img, q, x + 16, y, 0, -1, 1) else gfx.draw(img, q, x, y) end
end

function Play.draw_top()
    local g = love.graphics
    Art.draw_bg(camx, camy)
    local c0 = camx // TS
    if c0 ~= built_c0 or s.version ~= built_ver then
        extra = Art.fill(batch, s.grid, c0 - 1, camy // TS - 1, c0 + 17, camy // TS + 13, false)
        built_c0, built_ver = c0, s.version
    end
    g.push()
    g.translate(-camx, -camy)
    g.draw(batch)
    Art.draw_extra(extra, s.frame, s.spring_anim)
    for _, e in ipairs(s.enemies) do
        local ex, ey = e.x // 16, e.y // 16
        if ex > camx - 16 and ex < camx + 256 then
            if not e.alive then
                if e.flat > 0 and e.kind == "c" then sprite(Art.chars, Art.cq[7], ex - 1, ey - 4, false) end
            elseif e.kind == "c" then
                sprite(Art.chars, Art.cq[5 + (e.t // 10) % 2], ex - 1, ey - 4, e.dir > 0)
            elseif e.kind == "k" then
                sprite(Art.chars, Art.cq[8 + (e.t // 12) % 2], ex - 1, ey - 4, e.dir > 0)
            else
                sprite(Art.chars, Art.cq[10 + (e.t // 6) % 2], ex - 2, ey - 3, e.dir > 0)
            end
        end
    end
    local p = s.p
    local f = 0
    if p.dead then f = 4
    elseif not p.onground then f = 3
    elseif math.abs(p.vx) > 0 then f = 1 + (p.anim // 48) % 2 end
    sprite(Art.chars, Art.cq[f], p.x // 16 - 3, p.y // 16 - 2, p.face < 0)
    g.pop()

    UI.shadow(("gears %d/%d"):format(s.coins, s.total_coins), 4, 4)
    if s.won then
        g.setColor(0, 0, 0, 0.6)
        g.rectangle("fill", 48, 56, 160, 72)
        g.setColor(1, 1, 1)
        g.print("LEVEL CLEAR!", 88, 64)
        g.print(("gears %d/%d   deaths %d"):format(s.coins, s.total_coins, s.deaths), 62, 88)
        if win_wait > 30 then g.print("press A", 106, 108) end
    end
end

function Play.draw_bottom()
    local g = love.graphics
    g.clear(0.12, 0.14, 0.24)
    UI.shadow(title, 8, 8)
    UI.shadow(("gears   %d / %d"):format(s.coins, s.total_coins), 8, 32)
    UI.shadow(("deaths  %d"):format(s.deaths), 8, 48)
    UI.shadow(("stomps  %d"):format(s.stomps or 0), 8, 64)
    if s.won then UI.shadow("Level clear!", 8, 96) end
    g.setColor(0.7, 0.75, 0.9)
    g.print("D-pad move  B run  A jump", 8, 120)
    g.setColor(1, 1, 1)
    for _, b in ipairs(buttons) do
        if b.act ~= "next" or has_next() then UI.button(b) end
    end
end

return Play
