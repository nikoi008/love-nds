-- love-nds banner: the README banner, drawn live by the DS.
--
-- Top screen: the banner (docs/images/banner.png is the 256x64 strip in the
-- middle of this screen, scaled 5x). Bottom screen: taglines typed out one
-- by one. Tap the touch screen to let hearts float up; A skips to the next
-- tagline.
local g = love.graphics
local big, small
local t = 0

local PINK = { 0.91, 0.29, 0.60 }
local BLUE = { 0.15, 0.67, 0.88 }
local GOLD = { 0.95, 0.80, 0.25 }

local taglines = {
    "this banner is being drawn by a DS right now",
    "written in Lua, drawn by the DS 3D engine",
    "no C compiler was harmed in the making of this ROM",
    "love.draw() up there, love.draw_screen_1() down here",
    "4 MB of RAM and a whole lot of love",
    "tap the screen to spread some love",
}
local line, typed, hold = 1, 0, 0
local hearts = {}

local stars = {}
for i = 1, 40 do
    stars[i] = { x = (i * 97) % 256, y = (i * 53 + i * i) % 192, p = i * 0.7 }
end

function love.load()
    big = g.newFont(32)
    small = g.newFont(12)
    g.setBackgroundColor(0.06, 0.06, 0.12)
end

local HEART = { ".XX.XX.", "XXXXXXX", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..." }
-- The heart as horizontal runs { column, row, length }: one rectangle per run
-- instead of one per pixel (this ROM is near the DS's frame budget).
local HEART_RUNS = {}
for r, row in ipairs(HEART) do
    for c0, run in row:gmatch("()(X+)") do HEART_RUNS[#HEART_RUNS + 1] = { c0 - 1, r - 1, #run } end
end
local function heart(x, y, s)        -- pixel heart, s = pixel size
    for _, h in ipairs(HEART_RUNS) do g.rectangle("fill", x + h[1] * s, y + h[2] * s, h[3] * s, s) end
end

-- A generic clamshell handheld, drawn from rectangles (44x56).
local function console(x, y)
    g.setColor(0.20, 0.21, 0.26); g.rectangle("fill", x, y, 44, 26, 3, 3)
    g.setColor(0.32, 0.34, 0.40); g.rectangle("fill", x + 1, y + 1, 42, 24, 3, 3)
    g.setColor(0.05, 0.05, 0.08); g.rectangle("fill", x + 8, y + 4, 28, 19)
    g.setColor(0.10, 0.12, 0.22); g.rectangle("fill", x + 9, y + 5, 26, 17)
    g.setColor(PINK); heart(x + 16, y + 8, 2)
    g.setColor(0.20, 0.22, 0.27)       -- speaker holes
    for i = 0, 1 do g.rectangle("fill", x + 3, y + 9 + i * 4, 2, 2); g.rectangle("fill", x + 39, y + 9 + i * 4, 2, 2) end
    g.setColor(0.16, 0.17, 0.21); g.rectangle("fill", x + 3, y + 26, 38, 4, 1, 1)   -- hinge
    g.setColor(0.20, 0.21, 0.26); g.rectangle("fill", x, y + 30, 44, 26, 3, 3)
    g.setColor(0.32, 0.34, 0.40); g.rectangle("fill", x + 1, y + 30, 42, 25, 3, 3)
    g.setColor(0.05, 0.05, 0.08); g.rectangle("fill", x + 12, y + 33, 20, 16)
    g.setColor(0.13, 0.28, 0.40); g.rectangle("fill", x + 13, y + 34, 18, 14)
    g.setColor(BLUE); g.rectangle("fill", x + 15, y + 44, 14, 2)
    g.setColor(0.10, 0.10, 0.13)       -- d-pad
    g.rectangle("fill", x + 3, y + 39, 7, 2); g.rectangle("fill", x + 5, y + 37, 3, 6)
    for _, b in ipairs({ { 38, 37, PINK }, { 41, 40, BLUE }, { 35, 40, GOLD }, { 38, 43, { 0.40, 0.85, 0.45 } } }) do
        g.setColor(b[3]); g.rectangle("fill", x + b[1] - 1, y + b[2] - 1, 2, 2)
    end
    g.setColor(0.42, 0.44, 0.50); g.rectangle("fill", x + 2, y + 31, 40, 1)
end

-- The sky: a banded gradient. The DS shows RGB555 colours, so neighbouring
-- 2-pixel bands often get the same colour: they are merged into one
-- rectangle each, at load. The stars twinkle from a table of 32 alphas
-- instead of a math.sin per star per frame.
local SKY = {}
do
    local function q(v) return math.floor(v * 255 + 0.5) // 8 end  -- 5-bit channel, as the DS gets it
    for i = 0, 95 do
        local k = math.abs(i - 47.5) / 47.5
        local r, gg, b = 0.12 - 0.06 * k, 0.08 - 0.02 * k, 0.21 - 0.08 * k
        local last = SKY[#SKY]
        if last and q(last[3]) == q(r) and q(last[4]) == q(gg) and q(last[5]) == q(b) then
            last[2] = last[2] + 2
        else
            SKY[#SKY + 1] = { i * 2, 2, r, gg, b }
        end
    end
end
local TWINKLE = {}
for i = 0, 31 do TWINKLE[i] = 0.3 + 0.6 * (0.5 + 0.5 * math.sin(i / 32 * 2 * math.pi)) end
local TWO_PI_32 = 32 / (2 * math.pi)

local function sky()
    for _, b in ipairs(SKY) do
        g.setColor(b[3], b[4], b[5])
        g.rectangle("fill", 0, b[1], 256, b[2])
    end
    local phase = t * 2
    for _, s in ipairs(stars) do
        g.setColor(1, 1, 1, TWINKLE[math.floor((phase + s.p) * TWO_PI_32) % 32])
        g.rectangle("fill", s.x, s.y, 1, 1)
    end
end

function love.update(dt)
    t = t + dt
    local text = taglines[line]
    if typed < #text then
        typed = math.min(#text, typed + dt * 28)
    else
        hold = hold + dt
        if hold > 2.5 then line, typed, hold = line % #taglines + 1, 0, 0 end
    end
    for i = #hearts, 1, -1 do
        local h = hearts[i]
        h.y = h.y - 30 * dt
        h.life = h.life - dt
        if h.life <= 0 then table.remove(hearts, i) end
    end
end

function love.mousepressed(x, y)
    local cols = { PINK, BLUE, GOLD }
    hearts[#hearts + 1] = { x = x - 7, y = y - 6, life = 2, c = cols[#hearts % 3 + 1] }
end

function love.keypressed(key)
    if key == "x" then line, typed, hold = line % #taglines + 1, 0, 0 end   -- A
end

-- Top screen: the banner, in the middle third.
function love.draw()
    sky()
    local oy = 64
    g.setColor(PINK); heart(229, oy + 22 + math.floor(math.sin(t * 3) * 2 + 0.5), 2)

    console(14, oy + 4)

    g.setFont(big)
    local tx, ty = 72, oy + 4
    g.setColor(0, 0, 0, 0.6); g.print("love-nds", tx + 2, ty + 2)
    g.setColor(1, 1, 1);      g.print("love", tx, ty)
    local w = big:getWidth("love")
    g.setColor(PINK);         g.print("-", tx + w, ty)
    g.setColor(BLUE);         g.print("nds", tx + w + big:getWidth("-"), ty)

    g.setFont(small)
    g.setColor(0.75, 0.78, 0.88)
    g.print("LÖVE 11 on the Nintendo DS", tx + 1, ty + 40)
end

-- Bottom screen: the taglines.
function love.draw_screen_1()
    sky()
    g.setFont(small)
    g.setColor(0.55, 0.58, 0.70)
    g.printf("this is running on love-nds", 0, 24, 256, "center")
    g.setColor(PINK); g.rectangle("fill", 88, 46, 80, 1)

    local text = taglines[line]:sub(1, math.floor(typed))
    if math.floor(t * 2) % 2 == 0 or typed < #taglines[line] then text = text .. "_" end
    g.setColor(1, 1, 1)
    g.printf(text, 24, 78, 208, "center")

    for _, h in ipairs(hearts) do
        g.setColor(h.c[1], h.c[2], h.c[3], math.min(1, h.life))
        heart(h.x, h.y, 2)
    end

    g.setColor(0.45, 0.48, 0.60)
    g.printf("tap to send hearts   A: next line", 0, 172, 256, "center")
end
