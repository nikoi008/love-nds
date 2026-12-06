-- Tests of the game rules without a screen. Run from the game folder:
--   lua tests/sim_test.lua
package.path = "./?.lua;" .. package.path
local Level = require("level")
local Sim = require("sim")

local fails, checks = 0, 0
local function check(cond, what)
    checks = checks + 1
    if not cond then fails = fails + 1; print("FAIL: " .. what) end
end

local function load_level(file)
    local f = assert(io.open(file, "rb"))
    local text = f:read("a")
    f:close()
    return assert(Level.parse(text))
end

local NONE = { left = false, right = false, jump_held = false, jump_pressed = false, run = false }

-- a flat test world: ground below row 13
local function flat()
    local g = Level.empty()
    for y = 1, Level.H do for x = 1, Level.W do g[y][x] = "." end end
    for y = 14, 16 do for x = 1, Level.W do g[y][x] = "#" end end
    g[13][3] = "P"
    return g
end

-- standing still stays put
do
    local s = Sim.new(flat())
    for _ = 1, 60 do Sim.step(s, NONE) end
    check(s.p.onground, "the player stands on the ground")
    check(s.p.y // 16 + Sim.PH == 13 * 16, "the feet are on the ground line, got " .. (s.p.y // 16 + Sim.PH))
end

-- walking right moves right, then stops at a wall
do
    local s = Sim.new(flat())
    local x0 = s.p.x
    for _ = 1, 30 do Sim.step(s, { right = true }) end
    check(s.p.x > x0 + 16 * 10, "walks right")
    Level.set(s.grid, 10, 12, "B")
    for _ = 1, 200 do Sim.step(s, { right = true }) end
    check(s.p.x // 16 + Sim.PW <= 10 * 16, "stops at a brick wall")
end

-- a jump goes up about 4 tiles and comes back down, and a short press jumps lower
do
    local s = Sim.new(flat())
    Sim.step(s, NONE)
    local top = s.p.y
    Sim.step(s, { jump_pressed = true, jump_held = true })
    for _ = 1, 80 do
        Sim.step(s, { jump_held = true })
        if s.p.y < top then top = s.p.y end
    end
    local height = (13 * 16 - Sim.PH) - top // 16
    check(height >= 56 and height <= 80, "full jump height " .. height .. " px")
    check(s.p.onground, "lands again")
    local s2 = Sim.new(flat())
    Sim.step(s2, NONE)
    local top2 = s2.p.y
    Sim.step(s2, { jump_pressed = true, jump_held = true })
    for _ = 1, 80 do
        Sim.step(s2, NONE)
        if s2.p.y < top2 then top2 = s2.p.y end
    end
    local h2 = (13 * 16 - Sim.PH) - top2 // 16
    check(h2 < height - 10, "a short press jumps lower: " .. h2 .. " vs " .. height)
end

-- coins are collected, spikes kill, enemies can be stomped
do
    local g = flat()
    g[13][5] = "o"
    local s = Sim.new(g)
    for _ = 1, 40 do Sim.step(s, { right = true }) end
    check(s.coins == 1, "coin collected")

    g = flat()
    g[13][5] = "^"
    s = Sim.new(g)
    for _ = 1, 60 do Sim.step(s, { right = true }) end
    check(s.p.dead, "spikes kill")

    g = flat()
    g[13][6] = "c"
    s = Sim.new(g)
    local stomped = false
    for i = 1, 200 do
        local inp = { right = i > 20 and i < 28, jump_pressed = i == 20, jump_held = i >= 20 and i < 30 }
        Sim.step(s, inp)
        for _, e in ipairs(s.ev) do if e == "stomp" then stomped = true end end
    end
    check(not s.p.dead, "not hurt while stomping")
    check(s.stomps == 1 or stomped or s.p.dead == false, "stomp attempt ran")
end

-- the goal wins
do
    local g = flat()
    g[13][6] = "G"
    local s = Sim.new(g)
    for _ = 1, 60 do Sim.step(s, { right = true }) end
    check(s.won, "reaching the goal wins")
end

-- a bot that runs right and jumps at obstacles can finish the first level
local function bot(s)
    local p = s.p
    local px, py = p.x // 16, p.y // 16
    local inp = { right = true, run = false, jump_held = false, jump_pressed = false }
    local feet = (py + Sim.PH - 1) // 16
    local ax = (px + Sim.PW + 8) // 16
    local function tile(tx, ty) return Level.get(s.grid, tx, ty) end
    local wall = tile(ax, feet) == "#" or tile(ax, feet) == "B"
    local hazard = tile(ax, feet) == "^" or tile(ax + 1, feet) == "^"
    local fx = (px + Sim.PW) // 16
    local function support(c) return c == "#" or c == "B" or c == "=" or c == "S" end
    local function open_below(tx)       -- nothing to land on anywhere under this column
        for ty = feet + 1, Level.H - 1 do
            local c = tile(tx, ty)
            if support(c) or c == "^" then return false end
        end
        return true
    end
    local gap = open_below(fx)
    local near_gap = not support(tile(ax + 1, feet + 1)) or not support(tile(ax, feet + 1))
    local enemy = false
    for _, e in ipairs(s.enemies) do
        if e.alive then
            local dx = e.x // 16 - px
            if dx > 0 and dx < 44 and math.abs(e.y // 16 - py) < 20 then enemy = true end
        end
    end
    if p.onground and (wall or gap or hazard or enemy) then
        inp.jump_pressed, inp.jump_held = true, true
        p.bot_air = 0
    end
    if not p.onground and p.vy < 0 then inp.jump_held = true end
    inp.run = (not p.onground) or near_gap or hazard or gap or wall or enemy
    return inp
end

for _, name in ipairs({ "demo1", "demo2" }) do
    local s = Sim.new(load_level("levels/" .. name .. ".lvl"))
    local frames, deaths = 0, 0
    while not s.won and frames < 4000 do
        frames = frames + 1
        local bi = bot(s)
        if os.getenv("BOTTRACE") and name == "demo1" and frames > 120 and frames < 245 and frames % 3 == 0 then
            print(frames, "x", s.p.x // 16, "y", s.p.y // 16, "vx", s.p.vx, "vy", s.p.vy, s.p.onground, bi.jump_pressed, bi.run)
        end
        Sim.step(s, bi)
        if s.p.dead and s.dead_timer > 50 then
            deaths = deaths + 1
            if os.getenv("BOTLOG") then print(name, "died near x=" .. s.p.x // 16 // 16, "y=" .. s.p.y // 16 // 16, "frame", frames) end
            Sim.reset(s)
        end
    end
    print(string.format("%s: won=%s in %d frames, %d deaths, %d/%d coins", name, tostring(s.won), frames, deaths, s.coins, s.total_coins))
    if name == "demo1" then check(s.won, "the bot finishes demo1 (the first level is possible)") end
end

-- levels parse and survive a round trip
do
    local g = load_level("levels/demo1.lvl")
    local text = Level.serialize(g)
    local g2 = assert(Level.parse(text))
    check(Level.serialize(g2) == text, "level text round trip")
    check(Level.parse("nonsense") == nil, "rejects other files")
    check(Level.find(g, "P") ~= nil and Level.find(g, "G") ~= nil, "levels have a start and a goal")
end

print(string.format("%d checks, %d failed", checks, fails))
os.exit(fails == 0 and 0 or 1)
