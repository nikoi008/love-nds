-- love-nds example: text. Fonts are rendered on the PC by lovends (no
-- TrueType on the DS); sizes written as literals below are packaged
-- automatically.
--
-- A/B change the printf alignment, X toggles the colour-cycling title,
-- the D-pad scrolls the wrapped paragraph.

local g = love.graphics
local title, body, digits, small
local aligns = { "left", "center", "right", "justify" }
local align = 1
local cycle = true
local scroll = 0
local t = 0
local counter
local paragraph = "love-nds draws text with the DS 3D engine: one textured quad per " ..
    "glyph, batched into one draw call. printf wraps at spaces and aligns " ..
    "left, center, right or justify, as in LÖVE 11."

function love.load()
    title = g.newFont("fonts/Caladea-Regular.ttf", 22)
    body = g.newFont(12)                       -- the built-in default font
    small = g.newFont(9)
    digits = g.newImageFont("gfx/digits.png", " 0123456789SCORE:", 1)
    counter = g.newText(digits, "SCORE: 0")
    g.setBackgroundColor(0.08, 0.08, 0.14)
end

function love.keypressed(key)
    if key == "x" then align = align % #aligns + 1 end     -- A
    if key == "z" then align = (align - 2) % #aligns + 1 end -- B
    if key == "s" then cycle = not cycle end             -- X
end

function love.update(dt)
    t = t + dt
    if love.keyboard.isDown("up") then scroll = math.max(0, scroll - 60 * dt) end
    if love.keyboard.isDown("down") then scroll = math.min(80, scroll + 60 * dt) end
    counter:set("SCORE: " .. math.floor(t * 10))
end

function love.draw()
    g.setFont(title)
    if cycle then
        local r = 0.5 + 0.5 * math.sin(t * 2)
        g.print({ { 1, r, 0.3 }, "Hello, ", { 0.4, 0.8, 1 }, "Nintendo DS!" }, 8, 4)
    else
        g.print("Hello, Nintendo DS!", 8, 4)
    end

    g.setFont(body)
    g.setColor(0.7, 0.7, 0.7)
    g.print("align: " .. aligns[align] .. "   (A/B)", 8, 34)
    g.setColor(1, 1, 1)
    g.setScissor(8, 50, 240, 84)
    g.setColor(0.15, 0.15, 0.25)
    g.rectangle("fill", 8, 50, 240, 84)
    g.setColor(1, 1, 1)
    g.printf(paragraph, 12, 52 - scroll, 232, aligns[align])
    g.setScissor()

    g.push()
    g.translate(200, 160)
    g.rotate(math.sin(t) * 0.4)
    g.setColor(1, 0.8, 0.2)
    g.print("rotated", -20, -6)
    g.pop()

    g.setColor(1, 1, 1)
    g.draw(counter, 8, 142, 0, 2)
    g.setFont(small)
    g.setColor(0.6, 0.9, 0.6)
    g.print(string.format("fps %d   9 px default font   %d draws", love.timer.getFPS(),
        g.getStats().drawcalls), 8, 180)
end
