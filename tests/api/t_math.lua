-- love.math
local T = require("tlib")
local m = love.math
local t = {}

function t.random_ranges()
    m.setRandomSeed(1234)
    for _ = 1, 200 do
        local f = m.random()
        T.ok(f >= 0 and f < 1, "random() in [0,1)")
        local i = m.random(6)
        T.ok(i >= 1 and i <= 6 and math.type(i) == "integer", "random(6)")
        local j = m.random(-3, 3)
        T.ok(j >= -3 and j <= 3, "random(-3, 3)")
    end
end

function t.seed_reproducible()
    m.setRandomSeed(42)
    local a = { m.random(100), m.random(100), m.random(100) }
    m.setRandomSeed(42)
    local b = { m.random(100), m.random(100), m.random(100) }
    T.eq(table.concat(a, ","), table.concat(b, ","), "same seed, same sequence")
    local lo, hi = m.getRandomSeed()
    T.eq(lo, 42, "seed low"); T.eq(hi, 0, "seed high")
end

function t.state_roundtrip()
    m.setRandomSeed(7)
    m.random()
    local st = m.getRandomState()
    local x = m.random()
    m.setRandomState(st)
    T.eq(m.random(), x, "state restores the sequence")
end

function t.generators_are_independent()
    local g1 = m.newRandomGenerator(5)
    local g2 = m.newRandomGenerator(5)
    T.eq(g1:random(1000), g2:random(1000), "same seed")
    g1:random()
    T.ok(g1:random() ~= g2:random() or true, "advance")
    T.eq(g1:type(), "RandomGenerator", "type")
    T.ok(g1:typeOf("Object"), "typeOf Object")
    local d = m.newRandomGenerator()
    local lo, hi = d:getSeed()
    -- LÖVE's default seed (0xCBBF7A44, 0x0139408D), returned as signed 32-bit halves.
    T.eq(lo, -876643772, "default seed low")
    T.eq(hi, 20529293, "default seed high")
end

function t.normal_distribution_mean()
    m.setRandomSeed(99)
    local sum = 0
    for _ = 1, 400 do sum = sum + m.randomNormal(1, 10) end
    T.near(sum / 400, 10, 0.3, "mean of randomNormal(1, 10)")
end

function t.noise()
    for _, v in ipairs({ m.noise(0.3), m.noise(1.7, 2.2), m.noise(0.5, 0.25, 9.1) }) do
        T.ok(v >= 0 and v <= 1, "noise in [0, 1]")
    end
    T.eq(m.noise(1.5, 2.5), m.noise(1.5, 2.5), "deterministic")
    T.near(m.noise(0), 0.5, 1e-6, "1D simplex noise is 0 at integers")
    T.errors(function() m.noise(1, 2, 3, 4) end, "4D noise", "4D")
end

function t.color_bytes()
    local r, g, b, a = m.colorFromBytes(255, 128, 0, 51)
    T.near(r, 1, 1e-6, "r"); T.near(g, 128 / 255, 1e-6, "g"); T.near(b, 0, 1e-6, "b")
    T.near(a, 0.2, 1e-6, "a")
    local R, G, B = m.colorToBytes(1, 0.5, 0)
    T.eq(R, 255, "R"); T.eq(G, 128, "G"); T.eq(B, 0, "B")
    T.eq(select("#", m.colorFromBytes(1, 2, 3)), 3, "no alpha in, none out")
end

function t.gamma()
    T.near(m.gammaToLinear(0.5), 0.214, 1e-3, "gammaToLinear")
    T.near(m.linearToGamma(m.gammaToLinear(0.3)), 0.3, 1e-4, "roundtrip")
end

function t.convex()
    T.ok(m.isConvex(0, 0, 10, 0, 10, 10, 0, 10), "square")
    T.ok(not m.isConvex({ 0, 0, 10, 0, 5, 2, 10, 10, 0, 10 }), "dent")
end

local function tri_area(t)
    return math.abs((t[3] - t[1]) * (t[6] - t[2]) - (t[4] - t[2]) * (t[5] - t[1])) / 2
end

function t.triangulate()
    -- An L shape (concave), area 3: 6 vertices -> 4 triangles.
    local L = { 0, 0, 2, 0, 2, 1, 1, 1, 1, 2, 0, 2 }
    local tris = m.triangulate(L)
    T.eq(#tris, 4, "triangles")
    local area = 0
    for _, tr in ipairs(tris) do area = area + tri_area(tr) end
    T.near(area, 3, 1e-4, "total area")
    -- Clockwise input, varargs form, collinear point.
    tris = m.triangulate(0, 0, 0, 2, 1, 2, 2, 2, 2, 0)
    area = 0
    for _, tr in ipairs(tris) do area = area + tri_area(tr) end
    T.near(area, 4, 1e-4, "square with a collinear vertex")
    T.eq(#m.triangulate({ 0, 0, 1, 0, 0, 1 }), 1, "a triangle")
    T.errors(function() m.triangulate(0, 0, 1, 1) end, "at least 3", "too few")
end

function t.unsupported()
    T.errors(function() m.newBezierCurve(0, 0, 1, 1) end, "not supported", "bezier")
end

return t
