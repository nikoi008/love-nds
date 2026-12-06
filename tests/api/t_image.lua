-- love.graphics images and quads (fixtures in gfx/, converted by lovends).
local T = require("tlib")
local g = love.graphics
local t = {}

function t.load_and_query()
    local img = g.newImage("gfx/pal4.png")
    T.eq(img:getWidth(), 20, "width is the original width, not the padded one")
    T.eq(img:getHeight(), 10, "height")
    local w, h = img:getDimensions()
    T.eq(w * 100 + h, 2010, "dimensions")
    T.eq(img:type(), "Image", "type")
    T.ok(img:typeOf("Texture") and img:typeOf("Drawable") and img:typeOf("Object"), "typeOf")
    T.eq(img:getTextureType(), "2d", "texture type")
    T.eq(img:getMipmapCount(), 1, "no mipmaps")
    img:release()
end

function t.every_texture_format_loads()
    for _, name in ipairs({ "pal4", "pal16", "pal256", "soft", "photo", "imagefont" }) do
        local img = g.newImage("gfx/" .. name .. ".png")
        T.ok(img:getWidth() > 0, name)
        img:release()
    end
end

function t.missing_file()
    T.errors(function() g.newImage("gfx/nothere.png") end, "Does not exist", "missing")
    T.errors(function() g.newImage(42) end, "file names", "ImageData not supported")
end

function t.release_frees_vram()
    local before = g.getStats()
    local img = g.newImage("gfx/pal256.png")
    T.eq(img:release(), true, "release returns true")
    T.eq(img:release(), false, "second release returns false")
    T.errors(function() img:getWidth() end, "released", "use after release")
    local s = g.getStats()
    T.eq(s.images, before.images, "image count back")
end

function t.texture_memory_accounting()
    local m0 = g.getStats().texturememory
    local img = g.newImage("gfx/pal256.png")
    local m1 = g.getStats().texturememory
    -- 64x64 at 8 bpp + 200 palette entries.
    T.eq(m1 - m0, 64 * 64 + 200 * 2, "PAL256 bytes")
    img:release()
    T.eq(g.getStats().texturememory, m0, "freed")
end

function t.filter_and_wrap()
    local img = g.newImage("gfx/pal16.png")
    img:setFilter("linear", "nearest")
    local mn, mg = img:getFilter()
    T.eq(mn, "linear", "min filter kept"); T.eq(mg, "nearest", "mag filter")
    img:setWrap("repeat", "mirroredrepeat")
    local ws, wt = img:getWrap()
    T.eq(ws, "repeat", "wrap s"); T.eq(wt, "mirroredrepeat", "wrap t")
    T.errors(function() img:setWrap("clampzero") end, "clampzero", "clampzero")
    local npot = g.newImage("gfx/pal4.png")
    T.errors(function() npot:setWrap("repeat") end, "power-of-two", "repeat needs pow2")
    img:release(); npot:release()
end

function t.quads()
    local img = g.newImage("gfx/pal16.png")
    local q = g.newQuad(8, 0, 16, 16, img)
    local x, y, w, h = q:getViewport()
    T.eq(x + y + w + h, 40, "viewport")
    local sw, sh = q:getTextureDimensions()
    T.eq(sw * 100 + sh, 3232, "reference size from the image")
    q:setViewport(0, 0, 4, 4, 64, 64)
    sw = q:getTextureDimensions()
    T.eq(sw, 64, "reference size changed")
    T.eq(q:type(), "Quad", "type")
    T.errors(function() g.newQuad(0, 0, 1, 1, 0, 0) end, "> 0", "zero reference size")
    img:release()
end

function t.draw_forms()
    local img = g.newImage("gfx/soft.png")
    local q = g.newQuad(0, 0, 12, 12, img)
    g.draw(img)
    g.draw(img, 10, 20)
    g.draw(img, 10, 20, math.pi / 4, 2, 1.5, 12, 12, 0.1, 0)
    g.draw(img, q, 30, 40, 0, 2)
    T.errors(function() g.draw({}) end, "cannot draw a table", "not drawable")
    T.errors(function() g.draw(img, {}) end, "Transform objects", "Transform")
    img:release()
end

return t
