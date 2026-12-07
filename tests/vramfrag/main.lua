-- love-nds test: texture VRAM fragmentation and automatic compaction.
--
-- Phase 1 (texel memory, 256 KB in banks A+B): fills texture memory with
-- images of different sizes and formats (tests/vramfrag/gfx, made by
-- make_images.py), releases every other one, then loads a 256x256 image
-- (64 KB). No hole is that large, but the free space in total is: without
-- compaction the load fails.
--
-- Phase 2 (palette memory, 64 KB in bank E): the same with 8x8 images that
-- have 128-byte palettes, then one image with a 512-byte palette.
--
-- Every live image is drawn every frame in a fixed cell, so a texture that
-- was moved wrongly shows wrong pixels at once: the picture right before and
-- right after the compaction must be the same, apart from the new image
-- (bottom right). The bottom lines show free / largest free block /
-- compactions and PASS or FAIL.
--
--   build.bat tests\vramfrag        -> out\vramfrag.nds

local g = love.graphics

local frame = 0
local phase, step = 1, "fill"
local imgs = {}             -- [cell] = Image (nil once released)
local extra                 -- the image that needs the compaction
local results = {}          -- lines of text
local verdict = { "?", "?" }

local function kb(n) return string.format("%.1fK", n / 1024) end

local function stats_line()
    local s = g.getStats()
    return string.format("tex free %s big %s | pal free %s big %s | moves %d",
        kb(s.texturefree), kb(s.texturelargest), kb(s.palettefree),
        kb(s.palettelargest), s.compactions)
end

local function log(fmt, ...)
    local line = string.format(fmt, ...)
    print("[vramfrag] " .. line)
    results[#results + 1] = line
    while #results > 4 do table.remove(results, 1) end
end

-- Load images until texture memory is full (or `max` images).
local function fill(names, max)
    local n = 0
    while n < max do
        local path = names[n % #names + 1]
        local ok, img = pcall(g.newImage, path)
        if not ok then break end
        n = n + 1
        imgs[n] = img
    end
    return n
end

local function release_odd()
    for i = 1, #imgs, 2 do      -- cells 1, 3, 5, ... (every other one)
        if imgs[i] then imgs[i]:release(); imgs[i] = false end
    end
end

local function release_all()
    for i = 1, #imgs do
        if imgs[i] then imgs[i]:release() end
    end
    imgs = {}
    if extra then extra:release(); extra = nil end
end

-- Load `path` where it only fits after a compaction; check the stats.
local function needs_compaction(path, bytes, free_key, largest_key, ph)
    local s0 = g.getStats()
    log("P%d before: %s free, %s largest, need %s", ph, kb(s0[free_key]),
        kb(s0[largest_key]), kb(bytes))
    if s0[largest_key] >= bytes or s0[free_key] < bytes then
        verdict[ph] = "SETUP?"  -- the memory was not fragmented as planned
        log("P%d SETUP: not fragmented as planned", ph)
    end
    local ok, img = pcall(g.newImage, path)
    local s1 = g.getStats()
    if ok then
        extra = img
        if verdict[ph] == "?" then
            verdict[ph] = s1.compactions > s0.compactions and "PASS" or "FAIL (no compaction)"
        end
        log("P%d after: loaded, %d compaction(s), %s moved", ph,
            s1.compactions - s0.compactions, kb(s1.compactedbytes - s0.compactedbytes))
    else
        verdict[ph] = "FAIL"
        log("P%d FAIL: %s", ph, tostring(img))
    end
end

local function a_names()
    local t = {}
    for i = 0, 20 do t[#t + 1] = string.format("gfx/a%02d.png", i) end
    return t
end

local function p_names()
    local t = {}
    -- 15 of the 16 files: an odd cycle, so the cells next to each other
    -- (32 per row) hold different images.
    for i = 0, 14 do t[#t + 1] = string.format("gfx/p%02d.png", i) end
    return t
end

function love.load()
    -- The default font's atlas takes texture memory when it is first used:
    -- let it do so before the test fills the memory.
    g.print("x", -100, -100)
    local n = fill(a_names(), 72)
    log("P1: %d images loaded", n)
    release_odd()
end

function love.update()
    frame = frame + 1
    if frame == 40 then
        needs_compaction("gfx/big.png", 256 * 256, "texturefree", "texturelargest", 1)
    elseif frame == 100 then
        release_all()
        phase = 2
        local n = fill(p_names(), 600)
        log("P2: %d images loaded", n)
        release_odd()
    elseif frame == 140 then
        needs_compaction("gfx/pal_big.png", 512, "palettefree", "palettelargest", 2)
    elseif frame == 160 then
        local all = (verdict[1] == "PASS" and verdict[2] == "PASS") and "PASS" or "FAIL"
        print("[vramfrag] RESULT " .. all .. " (phase 1 " .. verdict[1] .. ", phase 2 " ..
              verdict[2] .. ") " .. stats_line())
    end
end

function love.draw()
    g.setColor(1, 1, 1)
    if phase == 1 then
        -- 12 x 6 cells of 20 px; each image scaled to fit 18 px.
        for i, img in ipairs(imgs) do
            if img then
                local c, r = (i - 1) % 12, (i - 1) // 12
                local w, h = img:getDimensions()
                local s = 18 / math.max(w, h)
                g.draw(img, c * 20 + 1, r * 20 + 1, 0, s, s)
            end
        end
        if extra then g.draw(extra, 192, 124, 0, 0.25, 0.25) end
    else
        -- 32 x 16 cells of 8 px, the images at their size.
        for i, img in ipairs(imgs) do
            if img then
                local c, r = (i - 1) % 32, (i - 1) // 32
                g.draw(img, c * 8, r * 8)
            end
        end
        if extra then g.draw(extra, 208, 140, 0, 3, 3) end
    end
    local y = 124
    if phase == 2 then y = 130 end
    g.print("VRAM frag P" .. phase .. "  1:" .. verdict[1] .. " 2:" .. verdict[2], 0, y)
    for i, line in ipairs(results) do
        g.print(line:sub(1, 30), 0, y + i * 12)
    end
end
