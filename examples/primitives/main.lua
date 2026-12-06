-- love-nds example: every love.graphics primitive, on two pages.
-- A / B: next / previous page. X: wireframe. Y: thick lines.

local g = love.graphics
local page = 1
local thick = false
local t = 0

local pages = {}

pages[1] = function()
    g.setColor(0.9, 0.3, 0.3)
    g.rectangle("fill", 8, 18, 50, 30)
    g.setColor(1, 1, 1)
    g.rectangle("line", 66, 18, 50, 30)
    g.setColor(0.3, 0.8, 0.4)
    g.rectangle("fill", 124, 18, 50, 30, 8)
    g.setColor(1, 0.8, 0.2)
    g.rectangle("line", 182, 18, 50, 30, 12, 6)

    g.setColor(0.3, 0.6, 1)
    g.circle("fill", 32, 80, 22)
    g.setColor(1, 1, 1)
    g.circle("line", 90, 80, 22)
    g.setColor(0.8, 0.4, 1)
    g.ellipse("fill", 148, 80, 26, 14)
    g.setColor(1, 0.5, 0.2)
    g.ellipse("line", 206, 80, 14, 24)

    g.setColor(1, 0.9, 0.3)
    g.arc("fill", 32, 140, 24, 0.3, math.pi * 1.7)                -- pie
    g.setColor(0.4, 1, 0.8)
    g.arc("line", "open", 90, 140, 24, 0, math.pi * 1.25)
    g.setColor(1, 0.4, 0.6)
    g.arc("line", "closed", 148, 140, 24, math.pi, math.pi * 2.2)
    g.setColor(0.6, 0.7, 1)
    g.arc("fill", 206, 140, 24, -t, -t + math.pi * 1.5)          -- animated

    g.setColor(0.7, 0.7, 0.7)
    g.print("rectangle, circle, ellipse, arc", 8, 2)
    g.print("page 1/2: A next", 8, 172)
end

pages[2] = function()
    g.setColor(0.7, 0.7, 0.7)
    g.print("line joins, polygons, points, transforms", 8, 2)

    local joins = { "miter", "bevel", "none" }
    for i, j in ipairs(joins) do
        g.setLineJoin(j)
        g.setColor(1, 1, 1)
        local x = 10 + (i - 1) * 50
        g.line(x, 60, x + 15, 25, x + 30, 60, x + 40, 30)
        g.setColor(0.6, 0.6, 0.6)
        g.print(j, x, 64)
    end
    g.setLineJoin("miter")

    g.setColor(0.4, 0.8, 1)
    g.polygon("fill", 170, 25, 200, 20, 220, 45, 200, 70, 165, 60)
    g.setColor(1, 1, 1)
    g.polygon("line", 170, 25, 200, 20, 220, 45, 200, 70, 165, 60)

    g.setPointSize(3)
    for i = 0, 15 do
        g.setColor(i / 15, 1 - i / 15, 1)
        g.points(10 + i * 10, 95 + math.sin(t * 3 + i * 0.5) * 6)
    end
    g.setPointSize(1)

    -- Transform stack: a little solar system.
    g.push()
    g.translate(128, 140)
    g.setColor(1, 0.8, 0.2)
    g.circle("fill", 0, 0, 10)
    g.rotate(t)
    g.translate(36, 0)
    g.setColor(0.3, 0.6, 1)
    g.circle("fill", 0, 0, 6)
    g.push()
    g.rotate(t * 3)
    g.translate(12, 0)
    g.scale(0.5)
    g.setColor(0.8, 0.8, 0.8)
    g.circle("fill", 0, 0, 5)
    g.pop()
    g.pop()

    -- Translucent overlapping shapes (alpha blending in painter's order).
    g.setColor(1, 0, 0, 0.5)
    g.rectangle("fill", 190, 110, 40, 40)
    g.setColor(0, 0, 1, 0.5)
    g.rectangle("fill", 205, 125, 40, 40)

    g.setColor(0.7, 0.7, 0.7)
    g.print("page 2/2: B back", 8, 172)
end

function love.load()
    g.setBackgroundColor(0.1, 0.1, 0.15)
end

function love.keypressed(key)
    if key == "x" then page = page % #pages + 1 end
    if key == "z" then page = (page - 2) % #pages + 1 end
    if key == "s" then g.setWireframe(not g.isWireframe()) end
    if key == "a" then thick = not thick end
end

function love.update(dt)
    t = t + dt
end

function love.draw()
    g.setLineWidth(thick and 3 or 1)
    pages[page]()
    local s = g.getStats()
    love.nds.console(string.format("\x1b[0;0Hprimitives example\n\nfps %-3d draws %-4d\npolys %-4d verts %-5d\n\n" ..
        "A/B page  X wireframe\nY line width (%d)\n", love.timer.getFPS(), s.drawcalls,
        s.polygons, s.vertices, g.getLineWidth()))
end
