-- love.graphics Canvas: a bitmap the CPU draws into, drawn like an Image.
local T = require("tlib")
local g = love.graphics
local t = {}

-- Pixels have 5 bits per colour channel and one bit of alpha.
local function px(c, x, y)
    local r, gr, b, a = c:getPixel(x, y)
    return r, gr, b, a
end

local function is_color(c, x, y, r, gr, b, a, what)
    local pr, pg, pb, pa = px(c, x, y)
    T.near(pr, r, 0.04, what .. " red")
    T.near(pg, gr, 0.04, what .. " green")
    T.near(pb, b, 0.04, what .. " blue")
    T.eq(pa, a, what .. " alpha")
end

function t.create_and_query()
    local c = g.newCanvas(64, 48)
    T.eq(c:type(), "Canvas", "type")
    T.ok(c:typeOf("Texture") and c:typeOf("Drawable") and c:typeOf("Object"), "typeOf")
    T.ok(not c:typeOf("Image"), "not an Image")
    T.eq(c:getWidth(), 64, "width"); T.eq(c:getHeight(), 48, "height")
    local w, h = c:getDimensions()
    T.eq(w, 64, "dimensions"); T.eq(h, 48, "dimensions")
    T.eq(c:getFormat(), "normal", "format")
    T.eq(c:getMSAA(), 0, "msaa")
    T.eq(c:getFilter(), "nearest", "filter")
    T.eq(g.getStats().canvases, 1, "counted")
    c:release()
    T.eq(g.getStats().canvases, 0, "released")
    T.errors(function() c:getWidth() end, "released", "use after release")
end

function t.default_size_is_the_screen()
    local c = g.newCanvas()
    T.eq(c:getWidth(), 256, "width"); T.eq(c:getHeight(), 192, "height")
    c:release()
end

function t.invalid_sizes()
    T.errors(function() g.newCanvas(0, 10) end, "Invalid canvas size", "zero")
    T.errors(function() g.newCanvas(2000, 10) end, "Invalid canvas size", "too big")
end

function t.memory_is_shared_and_limited()
    local a = g.newCanvas(256, 192)                     -- 96 KB of the 128 KB
    T.errors(function() g.newCanvas(256, 192) end, "Out of canvas memory", "second full-size canvas")
    local b = g.newCanvas(128, 128)                     -- 32 KB: fits
    b:release()
    a:release()
    local c = g.newCanvas(256, 192)                     -- the memory is back
    c:release()
end

function t.target_roundtrip()
    local a, b = g.newCanvas(32, 32), g.newCanvas(32, 32)
    T.eq(g.getCanvas(), nil, "no canvas at first")
    g.setCanvas(a)
    T.eq(g.getCanvas(), a, "a is the target")
    g.setCanvas(b)
    T.eq(g.getCanvas(), b, "b")
    g.setCanvas({ a })
    T.eq(g.getCanvas(), a, "table form")
    g.setCanvas()
    T.eq(g.getCanvas(), nil, "back to the screen")
    T.errors(function() g.setCanvas({ a, b }) end, "multiple render targets", "MRT")
    a:release(); b:release()
end

function t.render_to_restores()
    local a, b = g.newCanvas(32, 32), g.newCanvas(32, 32)
    g.setCanvas(a)
    local seen
    b:renderTo(function(x, y) seen = { g.getCanvas() == b, x, y } end, 1, 2)
    T.ok(seen[1], "inside the function the canvas is the target")
    T.eq(seen[2], 1, "arguments"); T.eq(seen[3], 2, "arguments")
    T.eq(g.getCanvas(), a, "the previous target is back")
    T.errors(function() b:renderTo(function() error("boom") end) end, "boom", "errors are passed on")
    T.eq(g.getCanvas(), a, "and the target is restored after an error")
    g.setCanvas()
    a:release(); b:release()
end

function t.clear_and_fill()
    local c = g.newCanvas(32, 32)
    g.setCanvas(c)
    g.clear(0, 0, 0, 0)
    g.setColor(1, 1, 1, 1)
    g.setCanvas()
    is_color(c, 5, 5, 0, 0, 0, 0, "cleared to transparent")

    c:renderTo(function()
        g.clear(0, 0, 1, 1)
        g.setColor(1, 0, 0, 1)
        g.rectangle("fill", 8, 8, 8, 8)
    end)
    g.setColor(1, 1, 1, 1)
    is_color(c, 2, 2, 0, 0, 1, 1, "clear colour")
    is_color(c, 10, 10, 1, 0, 0, 1, "rectangle")
    is_color(c, 16, 16, 0, 0, 1, 1, "outside the rectangle (the corner is exclusive)")
    c:release()
end

function t.blending()
    local c = g.newCanvas(16, 16)
    c:renderTo(function()
        g.clear(0, 0, 0, 1)
        g.setColor(1, 1, 1, 0.5)
        g.rectangle("fill", 0, 0, 8, 8)
    end)
    g.setColor(1, 1, 1, 1)
    local r = px(c, 2, 2)
    T.ok(r > 0.4 and r < 0.6, "half transparent white over black is grey: " .. tostring(r))
    c:release()
end

function t.scissor_applies_to_the_canvas()
    local c = g.newCanvas(32, 32)
    c:renderTo(function()
        g.clear(0, 0, 0, 1)
        g.setScissor(8, 8, 8, 8)
        g.setColor(1, 1, 1, 1)
        g.rectangle("fill", 0, 0, 32, 32)
        g.setScissor()
    end)
    is_color(c, 2, 2, 0, 0, 0, 1, "outside the scissor")
    is_color(c, 10, 10, 1, 1, 1, 1, "inside the scissor")
    c:release()
end

function t.transform_applies_to_the_canvas()
    local c = g.newCanvas(32, 32)
    c:renderTo(function()
        g.clear(0, 0, 0, 1)
        g.push()
        g.translate(16, 16)
        g.scale(2, 2)
        g.setColor(0, 1, 0, 1)
        g.rectangle("fill", 0, 0, 4, 4)         -- becomes 8x8 at (16, 16)
        g.pop()
    end)
    g.setColor(1, 1, 1, 1)
    is_color(c, 20, 20, 0, 1, 0, 1, "scaled and moved")
    is_color(c, 26, 26, 0, 0, 0, 1, "beyond it")
    c:release()
end

function t.draw_images_and_canvases_into_a_canvas()
    local img = g.newImage("gfx/pal16.png")
    local a, b = g.newCanvas(64, 64), g.newCanvas(64, 64)
    a:renderTo(function()
        g.clear(0, 0, 0, 1)
        g.setColor(1, 1, 1, 1)
        g.draw(img, 0, 0)
    end)
    b:renderTo(function()
        g.clear(0, 0, 0, 1)
        g.draw(a, 8, 8)                         -- a canvas drawn into another canvas
        g.draw(a, g.newQuad(0, 0, 16, 16, a), 40, 40)
    end)
    local _, _, _, alpha = px(b, 12, 12)
    T.eq(alpha, 1, "opaque")
    a:release(); b:release()
end

function t.cannot_draw_a_canvas_onto_itself()
    local c = g.newCanvas(16, 16)
    g.setCanvas(c)
    T.errors(function() g.draw(c, 0, 0) end, "itself", "self draw")
    g.setCanvas()
    c:release()
end

function t.drawn_to_the_screen_and_in_a_batch()
    local c = g.newCanvas(16, 16)
    c:renderTo(function() g.clear(1, 0, 0, 1) end)
    g.origin()
    g.draw(c, 10, 10)
    g.draw(c, 30, 10, 0.5, 2, 2)
    local q = g.newQuad(0, 0, 8, 8, c)
    g.draw(c, q, 60, 10)
    local sb = g.newSpriteBatch(c, 4)
    sb:add(0, 0); sb:add(q, 20, 20)
    g.draw(sb, 100, 100)
    c:release()
end

function t.canvas_drawing_uses_no_hardware_budget()
    local before = g.getStats().polygons
    local c = g.newCanvas(32, 32)
    c:renderTo(function()
        for i = 1, 50 do g.rectangle("fill", i % 20, i % 20, 8, 8) end
    end)
    T.eq(g.getStats().polygons, before, "drawing into a canvas does not count as polygons")
    c:release()
end

function t.target_is_reset_by_present()
    local c = g.newCanvas(16, 16)
    g.setCanvas(c)
    g.present()
    T.eq(g.getCanvas(), nil, "a canvas left set at the end of the frame is dropped")
    c:release()
end

return t
