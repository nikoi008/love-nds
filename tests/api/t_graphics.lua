-- love.graphics state, transforms and the unsupported-function contract.
local T = require("tlib")
local g = love.graphics
local t = {}

function t.color_roundtrip()
    g.setColor(0.25, 0.5, 0.75, 0.5)
    local r, gg, b, a = g.getColor()
    T.near(r, 0.25, 1e-6, "r"); T.near(gg, 0.5, 1e-6, "g")
    T.near(b, 0.75, 1e-6, "b"); T.near(a, 0.5, 1e-6, "a")
    g.setColor({ 1, 0, 0 })
    local _, _, _, a2 = g.getColor()
    T.eq(a2, 1, "table colour alpha defaults to 1")
    g.setBackgroundColor(0.1, 0.2, 0.3)
    local br = g.getBackgroundColor()
    T.near(br, 0.1, 1e-6, "background r")
    g.setColor(1, 1, 1, 1)
end

function t.dimensions()
    T.eq(g.getWidth(), 256, "width")
    T.eq(g.getHeight(), 192, "height")
    local w, h = g.getDimensions()
    T.eq(w * 1000 + h, 256192, "dimensions")
end

function t.line_state()
    g.setLineWidth(3)
    T.eq(g.getLineWidth(), 3, "line width")
    g.setLineJoin("bevel")
    T.eq(g.getLineJoin(), "bevel", "line join")
    g.setLineStyle("rough")
    T.eq(g.getLineStyle(), "rough", "line style")
    g.setPointSize(4)
    T.eq(g.getPointSize(), 4, "point size")
    T.errors(function() g.setLineJoin("round") end, "round", "invalid join")
end

-- Points given as a table are read with negative stack indices; the fast
-- number reader once took those as absolute and read whatever sat below the
-- call (here the local `r`), so every point became (4, 4) and nothing drew.
function t.line_from_table_with_locals_on_the_stack()
    g.setLineJoin("miter")
    local pts, r = { 40, 40, 60, 50, 80, 70, 100, 80, 140, 90 }, 4
    g.setLineWidth(r)
    g.present()                                 -- getStats reports the last finished frame
    g.line(pts)
    g.present()
    T.eq(g.getStats().polygons, 4, "4 segments drawn")
    g.polygon("line", { 10, 10, 50, 10, 30, 40 })
    g.present()
    T.eq(g.getStats().polygons, 3, "polygon outline drawn")
    g.setLineWidth(1)
end

function t.push_all_restores_state()
    g.setColor(1, 0, 0, 1)
    g.setLineWidth(1)
    g.push("all")
    g.setColor(0, 1, 0, 1)
    g.setLineWidth(5)
    g.setScissor(10, 10, 20, 20)
    g.pop()
    local r, gg = g.getColor()
    T.eq(r, 1, "colour r restored"); T.eq(gg, 0, "colour g restored")
    T.eq(g.getLineWidth(), 1, "line width restored")
    T.eq(g.getScissor(), nil, "scissor restored")
    g.setColor(1, 1, 1, 1)
end

function t.push_transform_keeps_state()
    g.push()
    g.setLineWidth(7)
    g.pop()
    T.eq(g.getLineWidth(), 7, "push('transform') does not save state")
    g.setLineWidth(1)
end

function t.pop_without_push_errors()
    T.errors(function() g.pop() end, "minimum stack depth", "pop")
end

function t.push_overflow_errors()
    local n = 0
    local ok = pcall(function()
        for _ = 1, 100 do g.push(); n = n + 1 end
    end)
    for _ = 1, n do g.pop() end
    T.ok(not ok, "push overflow raised an error")
    T.ok(n >= 30, "at least 30 pushes allowed (got " .. n .. ")")
end

function t.transform_point()
    g.origin()
    g.push()
    g.translate(10, 20)
    g.scale(2)
    local x, y = g.transformPoint(1, 1)
    T.near(x, 12, 1e-3, "x"); T.near(y, 22, 1e-3, "y")
    local ix, iy = g.inverseTransformPoint(12, 22)
    T.near(ix, 1, 1e-3, "inverse x"); T.near(iy, 1, 1e-3, "inverse y")
    g.rotate(math.pi / 2)
    x, y = g.transformPoint(1, 0)
    T.near(x, 10, 2e-3, "rotated x"); T.near(y, 22, 2e-3, "rotated y (clockwise)")
    g.pop()
end

function t.scissor()
    g.setScissor(5, 6, 7, 8)
    local x, y, w, h = g.getScissor()
    T.eq(x + y + w + h, 26, "getScissor")
    g.intersectScissor(0, 0, 8, 8)
    x, y, w, h = g.getScissor()
    T.eq(x, 5, "intersect x"); T.eq(y, 6, "intersect y")
    T.eq(w, 3, "intersect w"); T.eq(h, 2, "intersect h")
    g.setScissor()
    T.eq(g.getScissor(), nil, "cleared")
    T.errors(function() g.setScissor(0, 0, -1, 5) end, ">= 0", "negative size")
end

function t.blend_modes()
    g.setBlendMode("replace")
    T.eq(g.getBlendMode(), "replace", "replace")
    g.setBlendMode("alpha")
    T.eq(g.getBlendMode(), "alpha", "alpha")
    T.errors(function() g.setBlendMode("multiply") end, "not supported on love-nds", "multiply")
end

function t.primitives_accept_lua_forms()
    g.rectangle("fill", 0, 0, 10, 10)
    g.rectangle("line", 0, 0, 10, 10, 3)
    g.circle("fill", 5, 5, 3)
    g.ellipse("line", 5, 5, 4, 2, 12)
    g.arc("fill", 5, 5, 4, 0, math.pi)
    g.arc("line", "open", 5, 5, 4, 0, math.pi)
    g.line(0, 0, 10, 10, 20, 0)
    g.line({ 0, 0, 5, 5 })
    g.polygon("fill", 0, 0, 10, 0, 5, 8)
    g.polygon("line", { 0, 0, 10, 0, 5, 8, 0, 0 })
    g.points(1, 1, 2, 2)
    g.points({ { 3, 3, 1, 0, 0, 1 }, { 4, 4 } })
    T.errors(function() g.rectangle("outline", 0, 0, 1, 1) end, "outline", "bad mode")
    T.errors(function() g.line(0, 0, 1) end, "even number", "odd coordinates")
    T.errors(function() g.polygon("fill", 0, 0, 1, 1) end, "at least 3", "two points")
end

function t.unsupported_functions_raise()
    T.errors(function() g.newShader("x") end, "love.graphics.newShader is not supported", "newShader")
    T.errors(function() g.setShader({}) end, "shaders are not supported", "setShader(x)")
    g.setShader()           -- the "no shader" form is fine
    g.setCanvas()
    T.eq(g.getCanvas(), nil, "getCanvas")
end

function t.wireframe_flag()
    g.setWireframe(true)
    T.eq(g.isWireframe(), true, "on")
    g.setWireframe(false)
    T.eq(g.isWireframe(), false, "off")
end

function t.default_filter_and_queries()
    g.setDefaultFilter("nearest", "nearest")
    local a, b = g.getDefaultFilter()
    T.eq(a .. b, "nearestnearest", "default filter")
    local img = g.newImage("gfx/pal4.png")
    T.eq((img:getFilter()), "nearest", "new images take the default")
    img:release()
    T.eq(g.getStackDepth(), 0, "stack depth")
    g.push(); T.eq(g.getStackDepth(), 1, "after push"); g.pop()
    T.eq(g.getTextureTypes()["2d"], true, "2d textures")
    T.eq(g.getCanvasFormats().rgba8, true, "canvases are rgba8 (normal)")
    g.flushBatch()
    T.errors(function() g.drawLayer() end, "not supported", "drawLayer")
end

function t.stats_shape()
    local s = g.getStats()
    for _, k in ipairs({ "drawcalls", "texturememory", "images", "fonts", "canvases",
                         "polygons", "vertices", "dropped", "texturefree", "texturelargest",
                         "palettefree", "palettelargest", "compactions", "compactedbytes" }) do
        T.eq(type(s[k]), "number", "stats." .. k)
    end
end

function t.texture_vram_stats()
    local s0 = g.getStats()
    T.eq(s0.texturelargest <= s0.texturefree, true, "largest <= free")
    local img = g.newImage("gfx/pal256.png")
    local s1 = g.getStats()
    T.eq(s0.texturefree - s1.texturefree, 64 * 64, "texels taken")
    T.eq(s0.palettefree - s1.palettefree, 200 * 2, "palette taken")
    img:release()
    local s2 = g.getStats()
    T.eq(s2.texturefree, s0.texturefree, "texels back")
    T.eq(s2.palettefree, s0.palettefree, "palette back")
end

function t.renderer_info()
    local name = g.getRendererInfo()
    T.eq(type(name), "string", "name")
    T.eq(g.getSystemLimits().texturesize, 1024, "texturesize")
end

function t.sprite_batch()
    local img = g.newImage("gfx/pal4.png")
    local q = g.newQuad(0, 0, 4, 4, img)
    local b = g.newSpriteBatch(img, 3)
    T.eq(b:type(), "SpriteBatch", "type")
    T.ok(b:typeOf("Drawable"), "typeOf Drawable")
    T.ok(b:typeOf("Object") and not b:typeOf("Image"), "typeOf")
    T.eq(b:getBufferSize(), 3, "buffer size")
    T.eq(b:getTexture(), img, "texture")
    T.eq(b:getCount(), 0, "empty")
    T.eq(b:add(10, 10), 1, "first id")
    T.eq(b:add(q, 20, 20, 0.5, 2), 2, "second id, with a quad")
    b:setColor(1, 0, 0, 0.5)
    T.eq(b:add(30, 30), 3, "third id")
    local cr, cg, cb, ca = b:getColor()
    T.eq(cr + cg + cb + ca, 1.5, "color")
    T.eq(b:getCount(), 3, "count")
    b:setColor()
    T.eq(select(4, b:getColor()), 1, "setColor() resets")
    b:set(1, q, 5, 5)
    g.origin()
    g.draw(b, 0, 0)
    g.draw(b, 50, 50, 0.3, 2, 2)
    T.eq(g.getColor(), 1, "draw restores the colour")
    b:clear()
    T.eq(b:getCount(), 0, "clear")
    T.errors(function() b:set(9, 0, 0) end, "Invalid sprite index", "set out of range")
    b:setBufferSize(10)
    T.eq(b:getBufferSize(), 10, "resize")
    T.errors(function() b:set(4, 1, 1) end, "Invalid sprite index", "set past the next index")
    b:release()
end

function t.sprite_batch_grows_and_ranges()
    local img = g.newImage("gfx/pal4.png")
    local b = g.newSpriteBatch(img, 2)
    for i = 1, 100 do T.eq(b:add(i, i), i, "id " .. i) end
    T.eq(b:getCount(), 100, "grew past the first size")
    T.ok(b:getBufferSize() >= 100, "buffer grew")
    b:set(101, 5, 5)
    T.eq(b:getCount(), 101, "set at the next index appends")
    b:setDrawRange(10, 5)
    g.draw(b)
    b:setDrawRange()
    g.draw(b)
    T.errors(function() b:setDrawRange(0, 1) end, "Invalid draw range", "bad range")
    T.errors(function() g.newSpriteBatch(img, 0) end, "Invalid SpriteBatch size", "bad size")
    T.errors(function() g.newSpriteBatch("gfx/pal4.png") end, "Texture", "needs an image")
    T.errors(function() b:add({}) end, "Transform", "Transform objects")
    T.errors(function() b:addLayer(1) end, "not supported", "array textures")
    T.eq(b:getCount(), 101, "a failed add changes nothing")
end

function t.sprite_batch_set_texture_and_shared_image()
    local a = g.newImage("gfx/pal4.png")
    local b = g.newImage("gfx/pal16.png")
    local sb = g.newSpriteBatch(a, 4)
    sb:add(0, 0)
    sb:setTexture(b)
    T.eq(sb:getTexture(), b, "setTexture")
    g.draw(sb)
    a = nil
    collectgarbage()
    g.draw(sb)
    b:release()
    T.errors(function() g.draw(sb) end, "released", "released texture")
end

return t
