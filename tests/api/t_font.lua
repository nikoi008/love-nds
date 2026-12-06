-- love.graphics fonts, print/printf layout and Text objects.
local T = require("tlib")
local g = love.graphics
local t = {}

function t.default_font_metrics()
    local f = g.getFont()
    T.eq(f:type(), "Font", "type")
    -- LÖVE's default (Vera Sans 12) has the same metrics.
    T.eq(f:getHeight(), 14, "height")
    T.eq(f:getAscent(), 12, "ascent")
    T.eq(f:getDescent(), -3, "descent is negative, as in LÖVE")
    T.eq(f:getBaseline(), 12, "baseline")
    T.eq(f:getLineHeight(), 1, "line height")
    T.eq(g.getFont(), f, "getFont returns the same object")
end

function t.widths_add_up()
    local f = g.getFont()
    T.eq(f:getWidth(""), 0, "empty")
    T.eq(f:getWidth("ab"), f:getWidth("a") + f:getWidth("b"), "no kerning")
    T.eq(f:getWidth("a\nbbb"), f:getWidth("bbb"), "widest line")
    T.eq(f:getWidth("\t"), 4 * f:getWidth(" "), "tab is four spaces")
    T.eq(f:getWidth("a\rb"), f:getWidth("ab"), "carriage returns are ignored")
    T.eq(f:getWidth(12), f:getWidth("12"), "numbers are converted")
    T.ok(f:getWidth("W") > f:getWidth("i"), "proportional")
end

function t.wrap_like_love()
    local f = g.getFont()
    local limit = f:getWidth("hello world")
    local w, lines = f:getWrap("hello world foo", limit)
    T.eq(#lines, 2, "two lines")
    T.eq(lines[1], "hello world ", "the trailing space stays on the line (LÖVE)")
    T.eq(lines[2], "foo", "second line")
    T.eq(w, limit, "max width excludes the trailing space")
    local _, l2 = f:getWrap("a\n\nb", 100)
    T.eq(#l2, 3, "explicit newlines, including an empty line")
    local _, l3 = f:getWrap("aaaaaaaaaa", f:getWidth("aaaa"))
    T.eq(table.concat(l3, "|"), "aaaa|aaaa|aa", "words longer than the limit are split")
    T.errors(function() f:getWrap("x", -1) end, "cannot be negative", "negative limit")
end

function t.has_glyphs_and_utf8()
    local f = g.getFont()
    T.ok(f:hasGlyphs("Hello, World!"), "ASCII")
    T.ok(f:hasGlyphs(65, 66), "codepoints")
    T.ok(not f:hasGlyphs("\u{4E2D}"), "CJK is not in the default font")
    T.errors(function() f:getWidth("bad \xff utf8") end, "UTF-8", "invalid UTF-8")
end

function t.packaged_sizes()
    local f16 = g.newFont(16)
    T.eq(f16:getHeight(), 19, "default font at 16 px (packaged because the code asks for it)")
    local cal = g.newFont("fonts/Caladea-Regular.ttf", 20)
    T.ok(cal:getHeight() >= 20 and cal:getHeight() <= 28, "TrueType file at 20 px: " .. cal:getHeight())
    local cal12 = g.newFont("fonts/Caladea-Regular.ttf")
    T.ok(cal12:getHeight() < cal:getHeight(), "default size is 12")
    -- lovends renders the sizes written as literals in the code. A computed
    -- size that was not packaged falls back to the nearest one (warning).
    local size = 13
    local f13 = g.newFont(size)
    T.eq(f13:getHeight(), 14, "nearest packaged size (12)")
    f16:release(); cal:release(); cal12:release(); f13:release()
end

function t.font_errors()
    T.errors(function() g.newFont("fonts/missing.ttf", 12) end, "Does not exist", "missing font")
    T.errors(function() g.newFont("fonts/x.fnt") end, "BMFont", "BMFont")
    T.errors(function() g.newFont(-3) end, "Invalid font size", "bad size")
    local f = g.newFont(16)
    f:release()
    T.errors(function() f:getHeight() end, "released", "use after release")
end

function t.set_font_and_set_new_font()
    local old = g.getFont()
    local f = g.setNewFont(16)
    T.eq(g.getFont(), f, "setNewFont sets the font")
    g.setFont(old)
    T.eq(g.getFont(), old, "setFont")
    g.push("all")
    g.setFont(f)
    g.pop()
    T.eq(g.getFont(), old, "push('all') restores the font")
end

function t.line_height()
    local f = g.newFont(16)
    f:setLineHeight(1.5)
    T.eq(f:getLineHeight(), 1.5, "set")
    f:release()
end

function t.image_font()
    local f = g.newImageFont("gfx/imagefont.png", " AB", 1)
    T.eq(f:getHeight(), 7, "height = image height")
    T.eq(f:getWidth(" "), 4, "space: 3 px + 1 extra spacing")
    T.eq(f:getWidth("A"), 6, "A: 5 px + 1")
    T.eq(f:getWidth("AB"), 11, "A + B")
    T.ok(f:hasGlyphs(" AB"), "glyphs")
    T.ok(not f:hasGlyphs("C"), "no C")
    T.eq(f:getBaseline(), 0, "image fonts have no baseline")
    f:release()
end

function t.print_forms()
    local f = g.getFont()
    g.print("plain")
    g.print("with transform", 10, 20, 0.3, 2, 2, 5, 5, 0.1, 0)
    g.print(42, 0, 0)
    g.print({ { 1, 0, 0 }, "red ", { 0, 1, 0, 0.5 }, "green" }, 0, 30)
    g.print("explicit font", f, 0, 50)
    g.printf("wrapped text that is long enough to wrap twice", 0, 60, 80, "center")
    g.printf("justified text over two lines here", f, 0, 100, 90, "justify")
    g.printf("right", 0, 140, 256, "right")
    T.errors(function() g.printf("x", 0, 0, 10, "middle") end, "middle", "bad align")
    T.errors(function() g.print(nil) end, "string expected", "nil text")
    T.errors(function() g.print({ "no colour", "x" }) end, "colour table", "bad coloredtext")
end

function t.text_objects()
    local f = g.getFont()
    local txt = g.newText(f, "hello")
    T.eq(txt:type(), "Text", "type")
    T.eq(txt:getWidth(), f:getWidth("hello"), "width")
    T.eq(txt:getHeight(), f:getHeight(), "height")
    local i = txt:add("second", 0, 20)
    T.eq(i, 2, "add returns the index")
    T.eq(txt:getWidth(1), f:getWidth("hello"), "width of item 1")
    txt:setf("wrapped words here", 40, "left")
    local _, lines = f:getWrap("wrapped words here", 40)
    T.eq(txt:getHeight(), #lines * f:getHeight(), "wrapped height")
    g.draw(txt, 10, 10)
    g.draw(txt, 10, 10, 0.5, 2)
    txt:clear()
    T.eq(txt:getWidth(), 0, "cleared")
end

return t
