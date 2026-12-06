-- love.audio and Source (effects; the music stream is covered by tests/audio).
local T = require("tlib")
local a = love.audio
local t = {}

function t.master_volume()
    T.eq(a.getVolume(), 1, "default")
    a.setVolume(0.5)
    T.eq(a.getVolume(), 0.5, "set")
    a.setVolume(7)
    T.eq(a.getVolume(), 1, "clamped to 1")
    a.setVolume(-1)
    T.eq(a.getVolume(), 0, "clamped to 0")
    a.setVolume(1)
end

function t.load_and_query()
    local s = a.newSource("snd/blip.wav", "static")
    T.eq(s:type(), "Source", "type")
    T.ok(s:typeOf("Object"), "typeOf")
    T.eq(s:getType(), "static", "getType")
    T.eq(s:getChannelCount(), 1, "mono")
    T.near(s:getDuration(), 0.2, 0.01, "duration")
    T.eq(s:getDuration("samples"), 4410, "samples")
    T.ok(s:isStopped() and not s:isPlaying() and not s:isPaused(), "initial state")
    s:release()
end

function t.default_type_is_stream_but_wav_still_loads()
    local s = a.newSource("snd/blip.wav")             -- LÖVE's default type is "stream"
    T.eq(s:getType(), "static", "WAV effects are always loaded into RAM")
    s:release()
end

function t.play_stop_pause_state()
    local s = a.newSource("snd/blip.wav", "static")
    T.ok(s:play(), "play returns true")
    T.ok(s:isPlaying(), "playing")
    T.eq(a.getActiveSourceCount(), 1, "one active source")
    s:pause()
    T.ok(s:isPaused() and not s:isPlaying(), "paused")
    s:play()
    T.ok(s:isPlaying(), "resumed")
    s:stop()
    T.ok(s:isStopped(), "stopped")
    T.eq(a.getActiveSourceCount(), 0, "none active")
    s:release()
end

function t.parameters()
    local s = a.newSource("snd/blip.wav", "static")
    s:setVolume(0.25); T.eq(s:getVolume(), 0.25, "volume")
    s:setVolume(9);    T.eq(s:getVolume(), 1, "volume clamped")
    s:setPitch(1.5);   T.eq(s:getPitch(), 1.5, "pitch")
    s:setPan(-1);      T.eq(s:getPan(), -1, "pan")
    s:setPan(5);       T.eq(s:getPan(), 1, "pan clamped")
    s:setLooping(true); T.ok(s:isLooping(), "looping")
    s:setPosition(0.5, 2, 3)
    local x, y, z = s:getPosition()
    T.eq(x * 100 + y * 10 + z, 0.5 * 100 + 23, "position is stored")
    T.errors(function() s:setPitch(0) end, "greater than 0", "pitch 0")
    s:release()
end

function t.seek_tell_rewind()
    local s = a.newSource("snd/blip.wav", "static")
    s:seek(0.1)
    T.near(s:tell(), 0.1, 0.01, "tell after seek")
    s:rewind()
    T.near(s:tell(), 0, 0.001, "rewound")
    T.eq(s:tell("samples"), 0, "samples")
    T.errors(function() s:seek(-1) end, "Invalid seek", "negative")
    s:release()
end

function t.clone_shares_the_sample()
    local s = a.newSource("snd/blip.wav", "static")
    s:setVolume(0.3)
    local c = s:clone()
    T.eq(c:getVolume(), 0.3, "settings copied")
    s:release()                                      -- the clone keeps the data alive
    T.ok(c:play(), "clone plays after the original is released")
    c:release()
end

function t.release_and_misuse()
    local s = a.newSource("snd/blip.wav", "static")
    T.eq(s:release(), true, "first release")
    T.eq(s:release(), false, "second release")
    T.errors(function() s:play() end, "released", "use after release")
end

function t.global_play_stop_pause()
    local s1, s2 = a.newSource("snd/blip.wav", "static"), a.newSource("snd/blip.wav", "static")
    T.ok(a.play(s1, s2), "play several")
    T.eq(a.getActiveSourceCount(), 2, "two active")
    local paused = a.pause()
    T.eq(#paused, 2, "pause() returns the sources it paused")
    a.play(paused)
    T.ok(s1:isPlaying() and s2:isPlaying(), "play(table)")
    a.stop()
    T.eq(a.getActiveSourceCount(), 0, "stop() silences everything")
    s1:release(); s2:release()
end

function t.errors_are_clear()
    T.errors(function() a.newSource("snd/none.wav", "static") end, "Does not exist", "missing file")
    T.errors(function() a.newSource("snd/blip.wav", "bogus") end, "Invalid source type", "bad type")
    T.errors(function() a.newSource(42) end, "file names", "SoundData")
    T.errors(function() a.newSource("main.lua", "static") end, "only WAV and WavPack", "not audio")
end

function t.unsupported_things_say_so()
    local s = a.newSource("snd/blip.wav", "static")
    T.errors(function() s:setEffect("x") end, "not supported on love-nds", "effects")
    T.errors(function() s:setFilter({}) end, "not supported on love-nds", "filters")
    T.errors(function() a.setPosition(1, 2, 3) end, "not supported on love-nds", "listener position")
    T.errors(function() a.newQueueableSource(22050, 16, 1) end, "not supported on love-nds", "queues")
    T.eq(a.isEffectsSupported(), false, "effects flag")
    s:release()
end

function t.driver_stats()
    local st = love.nds.audioStats()
    T.eq(st.available, true, "the sound driver answered")
    T.eq(type(st.voices), "number", "voices")
    T.eq(st.music, "stopped", "music state")
end

return t
