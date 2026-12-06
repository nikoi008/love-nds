-- love.sound (SoundData), love.audio.newSource(SoundData) and the
-- microphone (RecordingDevice, love.nds.getMicLevel). In the host build the
-- microphone is simulated: a 440 Hz sine at a quarter of full scale.
local T = require("tlib")
local t = {}

function t.sounddata_new_and_query()
    local sd = love.sound.newSoundData(1000, 8000, 16, 1)
    T.eq(sd:type(), "SoundData", "type")
    T.ok(sd:typeOf("Data") and sd:typeOf("Object"), "typeOf")
    T.eq(sd:getSampleCount(), 1000, "count")
    T.eq(sd:getSampleRate(), 8000, "rate")
    T.eq(sd:getBitDepth(), 16, "bits")
    T.eq(sd:getChannelCount(), 1, "channels")
    T.near(sd:getDuration(), 0.125, 1e-6, "duration")
    T.eq(sd:getSize(), 2000, "size in bytes")
    T.eq(sd:getSample(0), 0, "zeroed")
    T.eq(#sd:getString(), 2000, "getString length")
end

function t.sounddata_defaults()
    local sd = love.sound.newSoundData(10)
    T.eq(sd:getSampleRate(), 44100, "LÖVE's default rate")
    T.eq(sd:getBitDepth(), 16, "default bits")
end

function t.sounddata_samples()
    local sd = love.sound.newSoundData(100, 8000, 16)
    sd:setSample(5, 0.5)
    T.near(sd:getSample(5), 0.5, 1e-4, "16-bit round trip")
    sd:setSample(6, 1, -0.25)                   -- (i, channel, value)
    T.near(sd:getSample(6, 1), -0.25, 1e-4, "channel form")
    sd:setSample(7, 3)
    T.near(sd:getSample(7), 1, 1e-6, "clamped to 1")
    local b = love.sound.newSoundData(100, 8000, 8)
    b:setSample(0, -0.5)
    T.near(b:getSample(0), -0.5, 0.01, "8-bit round trip")
    T.eq(b:getSize(), 100, "8-bit size")
    T.eq(b:getString():byte(1), 128 - 63, "getString is unsigned for 8 bit, as in LÖVE")
    T.errors(function() sd:getSample(100) end, "out of bounds", "past the end")
    T.errors(function() sd:getSample(-1) end, "out of bounds", "negative")
    T.errors(function() sd:getSample(0, 2) end, "out of bounds", "second channel")
end

function t.sounddata_errors()
    T.errors(function() love.sound.newSoundData(10, 8000, 16, 2) end, "mono only", "stereo")
    T.errors(function() love.sound.newSoundData(10, 8000, 24) end, "Invalid bit depth", "24 bit")
    T.errors(function() love.sound.newSoundData(0) end, "Invalid sample count", "0 samples")
    T.errors(function() love.sound.newDecoder("snd/blip.wav") end, "not supported", "decoder")
end

function t.sounddata_clone_and_release()
    local sd = love.sound.newSoundData(10, 8000)
    sd:setSample(1, 0.75)
    local c = sd:clone()
    sd:setSample(1, 0)
    T.near(c:getSample(1), 0.75, 1e-4, "clone is a copy")
    T.ok(sd:release(), "release returns true")
    T.errors(function() sd:getSampleCount() end, "released", "use after release")
end

function t.sounddata_from_wav()
    local sd = love.sound.newSoundData("snd/blip.wav")
    T.eq(sd:getSampleCount(), 4410, "samples")
    T.near(sd:getDuration(), 0.2, 0.01, "duration")
    local nonzero = false
    for i = 0, 400 do if sd:getSample(i) ~= 0 then nonzero = true break end end
    T.ok(nonzero, "has sound")
end

function t.source_from_sounddata()
    local sd = love.sound.newSoundData(2205, 22050, 16)
    for i = 0, 2204 do sd:setSample(i, math.sin(i * 0.1) * 0.5) end
    local s = love.audio.newSource(sd)
    T.eq(s:getType(), "static", "static")
    T.near(s:getDuration(), 0.1, 0.001, "duration")
    T.ok(s:play(), "plays")
    s:stop()
    s:release()
    local b = love.audio.newSource(love.sound.newSoundData(800, 8000, 8))
    T.near(b:getDuration(), 0.1, 0.001, "8-bit source")
    b:release()
end

function t.recording_device()
    local devs = love.audio.getRecordingDevices()
    T.eq(#devs, 1, "one microphone")
    local d = devs[1]
    T.eq(d:type(), "RecordingDevice", "type")
    T.eq(d:getName(), "Nintendo DS microphone", "name")
    T.ok(rawequal(love.audio.getRecordingDevices()[1], d), "same object every call")
    T.ok(not d:isRecording(), "not recording yet")
    T.eq(d:getData(), nil, "no data when not recording")
    T.eq(d:getChannelCount(), 1, "mono")
    T.eq(love.nds.getMicLevel(), 0, "level 0 when not recording")
end

function t.recording_device_rejects()
    local d = love.audio.getRecordingDevices()[1]
    T.eq(d:start(1024, 8000, 16, 2), false, "stereo")
    T.eq(d:start(1024, 8000, 24), false, "24 bit")
    T.eq(d:start(1024, 100), false, "rate too low")
    T.eq(d:start(1024, 96000), false, "rate too high")
    T.ok(not d:isRecording(), "still stopped")
end

-- Runs after a few frames of love.run, while arm() has the microphone on.
local after = {}

function after.recording_delivers_samples()
    local d = love.audio.getRecordingDevices()[1]
    T.ok(d:isRecording(), "recording")
    T.eq(d:getSampleRate(), 8000, "rate")
    T.eq(d:getBitDepth(), 16, "bits")
    local n = d:getSampleCount()
    T.ok(n > 100, "samples arrived (" .. n .. ")")
    T.ok(n <= 4000, "at most the buffer size")
    local lvl = love.nds.getMicLevel()
    T.near(lvl, 0.25, 0.05, "getMicLevel of a quarter-scale sine")
    local sd = d:getData()
    T.eq(sd:type(), "SoundData", "getData returns SoundData")
    T.ok(sd:getSampleCount() >= n, "everything recorded so far")
    T.eq(sd:getSampleRate(), 8000, "SoundData rate")
    local peak = 0
    for i = 0, sd:getSampleCount() - 1 do peak = math.max(peak, math.abs(sd:getSample(i))) end
    T.near(peak, 0.25, 0.01, "sine amplitude")
    T.eq(d:getSampleCount(), 0, "getData took everything")
    local rest = d:stop()
    T.ok(rest == nil or rest:type() == "SoundData", "stop returns the rest or nil")
    T.ok(not d:isRecording(), "stopped")
    T.eq(love.nds.getMicLevel(), 0, "level 0 after stop")
    T.ok(love.audio.newSource(sd):getDuration() > 0, "a recording can be played")
end

-- (Tests run in name order: this one restarts the microphone, so it sorts last.)
function after.restart_in_8bit()
    local d = love.audio.getRecordingDevices()[1]
    T.ok(d:start(2048, 11025, 8), "8-bit start")
    T.eq(d:getBitDepth(), 8, "bits")
    d:stop()
end

t.after_frame = after

-- Called by main.lua after all suites ran.
function t.arm()
    local d = love.audio.getRecordingDevices()[1]
    assert(d:start(4000, 8000), "microphone start failed")
end

return t
