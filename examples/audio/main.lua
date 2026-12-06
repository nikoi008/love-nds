-- love-nds example: audio.
--
--   A  blip          B  laser (random pitch)       X  boom
--   Y  music pause / resume
--   up / down   music volume        left / right   pan the blip
--   L  spam 20 blips (only 14 effect voices exist: the oldest are replaced)
--   START  restart the music
--
-- Effects are small WAV files held in RAM and mixed by the DS sound
-- hardware. The music is a WavPack stream that the ARM7 decodes while this
-- code runs on the ARM9. lovends converts both formats when it packages the
-- game (boom.wav is stereo 44 kHz here: it becomes mono 22 kHz).

local blip, laser, boom, music
local pan = 0
local log = {}
local hits = 0

local function note(s)
    table.insert(log, 1, s)
    log[7] = nil
end

function love.load()
    blip = love.audio.newSource("sfx/blip.wav", "static")
    laser = love.audio.newSource("sfx/laser.wav", "static")
    boom = love.audio.newSource("sfx/boom.wav", "static")
    music = love.audio.newSource("music/theme.wv", "stream")
    music:setLooping(true)
    music:setVolume(0.7)
    music:play()
    note(("music: %s, %d ch, %.1f s"):format(music:getType(), music:getChannelCount(), music:getDuration()))
    love.graphics.setBackgroundColor(0.08, 0.08, 0.14)
end

function love.keypressed(key)
    if key == "x" then                        -- A
        blip:setPan(pan)
        blip:stop()
        blip:play()
        hits = hits + 1
        note("blip, pan " .. pan)
    elseif key == "z" then                    -- B
        laser:setPitch(0.7 + love.math.random() * 0.8)
        laser:stop()
        laser:play()
        note(("laser, pitch %.2f"):format(laser:getPitch()))
    elseif key == "s" then                    -- X
        boom:play()
        note("boom (stereo file, mono on the DS)")
    elseif key == "a" then                    -- Y
        if music:isPlaying() then music:pause(); note("music paused")
        else music:play(); note("music resumed") end
    elseif key == "q" then                    -- L
        for _ = 1, 20 do
            local c = blip:clone()
            c:setPitch(0.5 + love.math.random() * 1.5)
            c:play()
        end
        note("20 blips; active: " .. love.audio.getActiveSourceCount())
    elseif key == "return" then               -- START
        music:stop()
        music:play()
        note("music restarted")
    elseif key == "up" then
        music:setVolume(math.min(1, music:getVolume() + 0.1))
    elseif key == "down" then
        music:setVolume(math.max(0, music:getVolume() - 0.1))
    elseif key == "left" then
        pan = math.max(-1, pan - 0.5)
    elseif key == "right" then
        pan = math.min(1, pan + 0.5)
    end
end

function love.draw()
    local g = love.graphics
    local t = music:tell()
    g.setColor(0.2, 0.9, 0.6)
    g.print("music " .. (music:isPlaying() and "playing" or "paused"), 8, 6)
    g.setColor(1, 1, 1)
    g.print(("%4.1f / %.1f s"):format(t, music:getDuration()), 8, 22)
    -- progress bar and volume
    g.setColor(0.25, 0.25, 0.35)
    g.rectangle("fill", 8, 42, 240, 8)
    g.setColor(0.2, 0.9, 0.6)
    g.rectangle("fill", 8, 42, 240 * (t / music:getDuration()), 8)
    g.setColor(0.25, 0.25, 0.35)
    g.rectangle("fill", 8, 58, 240, 6)
    g.setColor(1, 0.8, 0.3)
    g.rectangle("fill", 8, 58, 240 * music:getVolume(), 6)
    g.setColor(0.7, 0.7, 0.7)
    g.print("volume (up/down)", 8, 68)
    g.print(("blip pan %.1f (left/right)"):format(pan), 8, 84)

    local s = love.nds.audioStats()
    g.setColor(0.6, 0.8, 1)
    g.print(("voices %d  active sources %d"):format(s.voices, love.audio.getActiveSourceCount()), 8, 108)
    g.print(("decoder: %s  underruns %d  starved %d"):format(s.music, s.underruns, s.starved), 8, 124)
    g.setColor(1, 1, 1)
    g.print(log[1] or "", 8, 144)
    g.setColor(0.55, 0.55, 0.6)
    g.print("A blip  B laser  X boom  Y pause", 8, 162)
    g.print("L spam  START restart music", 8, 176)

    local function line(l) return ((l or "") .. string.rep(" ", 31)):sub(1, 31) end
    love.nds.console(string.format("\27[0;0Haudio example\n\nfps %-3d cpu %5d us   \nmusic %-8s ring free %5d \n" ..
        "played %8d samples\nunderruns %-4d starved %-4d\n\n%s\n%s\n%s\n%s\n%s\n",
        love.timer.getFPS(), love.nds.getCPU(), s.music, s.ringFree, s.samplesPlayed, s.underruns, s.starved,
        line(log[1]), line(log[2]), line(log[3]), line(log[4]), line(log[5])))
end
