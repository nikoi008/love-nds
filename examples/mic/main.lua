-- love-nds example: the microphone.
--
--   hold A  record (up to 5 seconds)
--   B       play the recording back
--   X       play it back at double speed, Y at half speed
--
-- The level bar is love.nds.getMicLevel() (a love-nds extension: loudness of
-- the last 1/60 s). Recording uses LÖVE's RecordingDevice: the device records
-- all the time, and the samples since A was pressed become a SoundData,
-- which love.audio.newSource() can play.

local RATE = 8000
local KEEP = 5 * RATE               -- the device keeps the newest 5 seconds

local dev
local level, peak = 0, 0
local recording = false
local rec_time = 0
local sound, source
local wave = {}                     -- 256 peaks of the recording, for drawing
local status = ""

local function make_wave(sd)
    wave = {}
    local n = sd:getSampleCount()
    local step = math.max(1, n // 256)
    for x = 0, 255 do
        local m = 0
        local first = x * step
        for i = first, math.min(first + step, n) - 1, 4 do
            local v = math.abs(sd:getSample(i))
            if v > m then m = v end
        end
        wave[x + 1] = m
    end
end

function love.load()
    love.graphics.setBackgroundColor(0.07, 0.08, 0.12)
    dev = love.audio.getRecordingDevices()[1]
    if dev == nil then
        status = "no microphone (audio driver not running)"
        return
    end
    if not dev:start(KEEP, RATE) then
        status = "could not start the microphone"
        dev = nil
        return
    end
    status = "hold A to record"
end

local function play(pitch)
    if source then
        source:stop()
        source:setPitch(pitch)
        source:play()
        status = ("playing at %gx"):format(pitch)
    end
end

function love.keypressed(key)
    if dev == nil then return end
    if key == "x" then                          -- A: start a recording
        dev:getData()                           -- drop what came before
        recording, rec_time = true, 0
        status = "recording..."
    elseif key == "z" then play(1)              -- B
    elseif key == "s" then play(2)              -- X
    elseif key == "a" then play(0.5)            -- Y
    end
end

function love.keyreleased(key)
    if key == "x" and recording then
        recording = false
        local sd = dev:getData()
        if sd then
            sound = sd
            if source then source:release() end
            source = love.audio.newSource(sound)
            make_wave(sound)
            status = ("recorded %.1f s: B to play"):format(sound:getDuration())
        else
            status = "nothing recorded"
        end
    end
end

function love.update(dt)
    level = love.nds.getMicLevel()
    peak = math.max(level, peak - dt * 0.5)
    if recording then rec_time = math.min(rec_time + dt, KEEP / RATE) end
end

function love.draw()
    local g = love.graphics
    g.setColor(1, 1, 1)
    g.print("Microphone", 8, 6)
    if dev then
        g.print(("%s, %d Hz, %d bit"):format(love.nds.isDSi() and "DSi mode" or "DS mode",
            dev:getSampleRate(), dev:getBitDepth()), 8, 22)
        g.print(("buffered: %d samples"):format(dev:getSampleCount()), 8, 38)
    end

    -- level meter
    g.setColor(0.2, 0.2, 0.3)
    g.rectangle("fill", 8, 60, 240, 16)
    local w = math.floor(240 * math.min(1, level * 2))
    g.setColor(level > 0.4 and 1 or 0.3, level > 0.4 and 0.35 or 0.9, 0.35)
    g.rectangle("fill", 8, 60, w, 16)
    g.setColor(1, 1, 1)
    g.rectangle("fill", 8 + math.floor(240 * math.min(1, peak * 2)), 60, 2, 16)
    g.print(("level %.2f"):format(level), 8, 80)

    -- recording
    if recording then
        g.setColor(1, 0.25, 0.25)
        g.circle("fill", 236, 14, 6)
        g.print(("%.1f s"):format(rec_time), 180, 6)
    end

    -- waveform of the last recording
    g.setColor(0.15, 0.15, 0.22)
    g.rectangle("fill", 0, 104, 256, 56)
    if #wave > 0 then
        g.setColor(0.4, 0.8, 1)
        for x = 1, 256 do
            local h = math.floor(wave[x] * 27)
            if h > 0 then g.rectangle("fill", x - 1, 132 - h, 1, h * 2) end
        end
    end

    g.setColor(1, 1, 1)
    g.print(status, 8, 164)
    g.setColor(0.6, 0.6, 0.7)
    g.print("A rec  B play  X fast  Y slow", 8, 178)
end
