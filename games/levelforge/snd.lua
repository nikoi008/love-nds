-- Sound effects (static sources, restarted on each play) and the looping music.
local Snd = {}

local NAMES = { "jump", "coin", "stomp", "hurt", "spring", "win", "place", "erase", "click", "save", "error" }
local src = {}
local music
Snd.music_on = true

function Snd.load()
    for _, n in ipairs(NAMES) do
        src[n] = love.audio.newSource("sfx/" .. n .. ".wav", "static")
    end
    music = love.audio.newSource("music/theme.wv", "stream")
    music:setLooping(true)
    music:setVolume(0.6)
    music:play()
end

function Snd.play(n)
    local s = src[n]
    if s then s:stop(); s:play() end
end

function Snd.set_music(on)
    Snd.music_on = on
    if not music then return end
    if on then music:play() else music:pause() end
end

return Snd
