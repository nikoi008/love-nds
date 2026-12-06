-- The game rules: the player, the enemies and the level, with no drawing and
-- no LÖVE calls, so they can be tested outside the DS (tests/sim_test.lua).
--
-- Positions are integers in 1/16 of a pixel (a tile is 16 pixels = 256 units),
-- so the physics needs no floating point, which the DS has no hardware for.

local Level = require("level")

local Sim = {}

local TS, W, H = Level.TS, Level.W, Level.H
local get = Level.get

-- physics, in 1/16 pixel per frame (and per frame squared)
local GRAV, MAXFALL = 5, 150
local WALK, RUN = 22, 34
local ACC, AIRACC, FRIC = 2, 1, 3
local JUMPV, SPRINGV, STOMPV = -104, -170, -76
local COYOTE, JBUF = 6, 6

local PW, PH = 10, 14               -- the player's hitbox in pixels
Sim.PW, Sim.PH = PW, PH

-- enemy kinds: hitbox size, speed (units per frame), can be stomped
local KINDS = {
    c = { w = 14, h = 12, speed = 9, stomp = true },
    k = { w = 14, h = 12, speed = 7, stomp = false },
    f = { w = 12, h = 10, speed = 0, stomp = true },
}
Sim.KINDS = KINDS

local SIN = {}
for i = 0, 63 do SIN[i] = math.floor(math.sin(i / 64 * 2 * math.pi) * 12 + 0.5) end

local function solid(c) return c == "#" or c == "B" end
local function oneway(c) return c == "=" or c == "S" end

local function solid_at(s, tx, ty)
    return solid(get(s.grid, tx, ty))
end

local function overlaps_solid(s, px, py, w, h)
    for ty = py // TS, (py + h - 1) // TS do
        for tx = px // TS, (px + w - 1) // TS do
            if solid_at(s, tx, ty) then return true end
        end
    end
    return false
end

-- Move an entity horizontally by its velocity, stopping at walls. Returns
-- true if it hit one.
local function move_x(s, e, w, h)
    e.x = e.x + e.vx
    local px, py = e.x // 16, e.y // 16
    if overlaps_solid(s, px, py, w, h) then
        if e.vx > 0 then
            e.x = (((px + w - 1) // TS) * TS - w) * 16
        else
            e.x = ((px // TS) + 1) * TS * 16
        end
        e.vx = 0
        return true
    end
    return false
end

-- Move vertically: land on ground and one-way platforms, bump heads on solids.
-- Sets e.onground and e.under (the tile landed on).
local function move_y(s, e, w, h)
    local old_bottom = e.y // 16 + h
    e.y = e.y + e.vy
    local px, py = e.x // 16, e.y // 16
    e.onground, e.under = false, nil
    if e.vy >= 0 then
        local by = (py + h - 1) // TS
        for tx = px // TS, (px + w - 1) // TS do
            local c = get(s.grid, tx, by)
            if solid(c) or (oneway(c) and old_bottom <= by * TS) then
                e.y = (by * TS - h) * 16
                e.vy = 0
                e.onground = true
                e.under = c
                e.under_tx, e.under_ty = tx, by
                break
            end
        end
        if not e.onground and (py + h) % TS == 0 then
            -- resting exactly on a tile edge (sub-pixel gravity has not moved the
            -- body into the tile yet): still on the ground
            local by2 = (py + h) // TS
            for tx = px // TS, (px + w - 1) // TS do
                local c = get(s.grid, tx, by2)
                if solid(c) or (oneway(c) and old_bottom <= by2 * TS) then
                    e.y = py * 16
                    e.vy = 0
                    e.onground = true
                    e.under = c
                    e.under_tx, e.under_ty = tx, by2
                    break
                end
            end
        end
    else
        local ty = py // TS
        for tx = px // TS, (px + w - 1) // TS do
            if solid(get(s.grid, tx, ty)) then
                e.y = (ty + 1) * TS * 16
                e.vy = 0
                break
            end
        end
    end
end

local function emit(s, name) s.ev[#s.ev + 1] = name end

-- --------------------------------------------------------------------- setup

local function spawn_enemy(s, kind, tx, ty)
    local k = KINDS[kind]
    s.enemies[#s.enemies + 1] = {
        kind = kind, w = k.w, h = k.h,
        x = (tx * TS + (TS - k.w) // 2) * 16,
        y = (ty * TS + TS - k.h) * 16,
        vx = 0, vy = 0, dir = -1, alive = true, flat = 0, t = 0,
        x0 = tx * TS + (TS - k.w) // 2, y0 = ty * TS + TS - k.h,
    }
end

function Sim.new(grid)
    local s = { grid = Level.copy(grid), ev = {}, enemies = {}, frame = 0, deaths = 0 }
    s.start_tx, s.start_ty = Level.find(s.grid, "P")
    if not s.start_tx then s.start_tx, s.start_ty = 2, H - 4 end
    s.start_grid = Level.copy(s.grid)       -- to restart after a death
    Sim.reset(s)
    return s
end

-- Put everything back to the start of the level (keeps the death count).
function Sim.reset(s)
    s.grid = Level.copy(s.start_grid)
    s.enemies = {}
    s.coins, s.total_coins = 0, Level.count(s.grid, "o")
    s.won, s.dead_timer, s.version = false, nil, 0
    s.frame, s.spring_anim = 0, nil
    for ty = 0, H - 1 do
        for tx = 0, W - 1 do
            local c = s.grid[ty + 1][tx + 1]
            if KINDS[c] then
                spawn_enemy(s, c, tx, ty)
                s.grid[ty + 1][tx + 1] = "."
            end
        end
    end
    s.p = {
        x = (s.start_tx * TS + (TS - PW) // 2) * 16,
        y = ((s.start_ty + 1) * TS - PH) * 16,
        vx = 0, vy = 0, face = 1, onground = true, coyote = 0, jbuf = 0,
        dead = false, springing = false, anim = 0,
    }
end

-- --------------------------------------------------------------------- player

local function kill_player(s)
    local p = s.p
    if p.dead then return end
    p.dead = true
    p.vx, p.vy = 0, -90
    s.dead_timer = 0
    s.deaths = s.deaths + 1
    emit(s, "hurt")
end

local function touching(s, c, px, py, w, h)
    for ty = py // TS, (py + h - 1) // TS do
        for tx = px // TS, (px + w - 1) // TS do
            if get(s.grid, tx, ty) == c then return tx, ty end
        end
    end
    return nil
end

local function update_player(s, inp)
    local p = s.p
    if p.dead then
        s.dead_timer = s.dead_timer + 1
        p.vy = math.min(MAXFALL, p.vy + GRAV)
        p.y = p.y + p.vy
        return
    end

    -- horizontal
    local maxv = inp.run and RUN or WALK
    local acc = p.onground and ACC or AIRACC
    if inp.right and not inp.left then
        if p.vx < 0 then p.vx = p.vx + acc * 2 elseif p.vx < maxv then p.vx = math.min(maxv, p.vx + acc) end
        if p.vx > maxv then p.vx = p.vx - FRIC end
        p.face = 1
    elseif inp.left and not inp.right then
        if p.vx > 0 then p.vx = p.vx - acc * 2 elseif p.vx > -maxv then p.vx = math.max(-maxv, p.vx - acc) end
        if p.vx < -maxv then p.vx = p.vx + FRIC end
        p.face = -1
    elseif p.onground then
        if p.vx > 0 then p.vx = math.max(0, p.vx - FRIC) elseif p.vx < 0 then p.vx = math.min(0, p.vx + FRIC) end
    end

    -- jumping: a few frames of forgiveness before landing and after leaving a ledge
    if inp.jump_pressed then p.jbuf = JBUF elseif p.jbuf > 0 then p.jbuf = p.jbuf - 1 end
    if p.onground then p.coyote = COYOTE elseif p.coyote > 0 then p.coyote = p.coyote - 1 end
    if p.jbuf > 0 and p.coyote > 0 then
        p.vy = JUMPV
        p.jbuf, p.coyote = 0, 0
        p.onground = false
        p.springing = false
        emit(s, "jump")
    end
    if not inp.jump_held and p.vy < -40 and not p.springing then p.vy = -40 end
    if p.vy >= 0 then p.springing = false end

    p.vy = math.min(MAXFALL, p.vy + GRAV)
    move_x(s, p, PW, PH)
    move_y(s, p, PW, PH)

    if p.onground and p.under == "S" and p.vy == 0 then
        p.vy = SPRINGV
        p.springing = true
        p.onground = false
        s.spring_anim = { tx = p.under_tx, ty = p.under_ty, t = 10 }
        emit(s, "spring")
    end
    p.anim = p.anim + math.abs(p.vx)

    local px, py = p.x // 16, p.y // 16

    -- coins
    for ty = py // TS, (py + PH - 1) // TS do
        for tx = px // TS, (px + PW - 1) // TS do
            if get(s.grid, tx, ty) == "o" then
                Level.set(s.grid, tx, ty, ".")
                s.coins = s.coins + 1
                s.version = s.version + 1
                emit(s, "coin")
            end
        end
    end

    -- spikes hurt on the lower half of their tile
    for ty = py // TS, (py + PH - 1) // TS do
        for tx = px // TS, (px + PW - 1) // TS do
            if get(s.grid, tx, ty) == "^" then
                local sy = ty * TS + 8
                if px < tx * TS + 14 and px + PW > tx * TS + 2 and py < sy + 8 and py + PH > sy then
                    kill_player(s)
                end
            end
        end
    end

    if touching(s, "G", px, py, PW, PH) then
        s.won = true
        emit(s, "win")
    end
    if py > H * TS + 24 then kill_player(s) end
end

-- --------------------------------------------------------------------- enemies

local function update_enemy(s, e)
    if not e.alive then
        if e.flat > 0 then e.flat = e.flat - 1 end
        return
    end
    e.t = e.t + 1
    if e.kind == "f" then
        local ph = e.t % 256
        local tri = ph < 128 and ph or 255 - ph
        local nx = e.x0 + tri - 64
        e.dir = nx >= e.x // 16 and 1 or -1
        e.x = nx * 16
        e.y = (e.y0 + SIN[(e.t * 3) % 64]) * 16
        return
    end
    local k = KINDS[e.kind]
    e.vy = math.min(MAXFALL, e.vy + GRAV)
    e.vx = e.dir * k.speed
    if move_x(s, e, e.w, e.h) then e.dir = -e.dir end
    move_y(s, e, e.w, e.h)
    if e.onground then
        -- turn round at a ledge
        local fx = e.x // 16 + (e.dir > 0 and e.w or -1)
        local fy = (e.y // 16 + e.h)
        local c = get(s.grid, fx // TS, fy // TS)
        if not (solid(c) or oneway(c)) then e.dir = -e.dir end
    end
end

local function hit_enemies(s)
    local p = s.p
    if p.dead then return end
    local px, py = p.x // 16, p.y // 16
    for _, e in ipairs(s.enemies) do
        if e.alive then
            local ex, ey = e.x // 16, e.y // 16
            if px < ex + e.w and px + PW > ex and py < ey + e.h and py + PH > ey then
                local k = KINDS[e.kind]
                if k.stomp and p.vy > 0 and py + PH - ey <= 9 then
                    e.alive = false
                    e.flat = 30
                    p.vy = STOMPV
                    p.springing = false
                    p.onground = false
                    s.stomps = (s.stomps or 0) + 1
                    emit(s, "stomp")
                else
                    kill_player(s)
                end
            end
        end
    end
end

-- --------------------------------------------------------------------- step

-- One frame. inp = { left, right, jump_held, jump_pressed, run }.
-- Afterwards s.ev lists what happened ("jump", "coin", "stomp", "hurt",
-- "spring", "win") for the sound code, s.won is set at the goal and
-- s.dead_timer counts frames since a death (restart after about 60).
function Sim.step(s, inp)
    s.ev = {}
    s.frame = s.frame + 1
    if s.won then return end
    update_player(s, inp)
    for _, e in ipairs(s.enemies) do update_enemy(s, e) end
    hit_enemies(s)
    if s.spring_anim then
        s.spring_anim.t = s.spring_anim.t - 1
        if s.spring_anim.t <= 0 then s.spring_anim = nil end
    end
end

return Sim
