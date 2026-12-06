-- love.system / love.window / love.nds
local T = require("tlib")
local t = {}

function t.system()
    T.eq(love.system.getOS(), "NDS", "getOS")
    T.eq(love.system.getProcessorCount(), 1, "cpus")
    local state, pct = love.system.getPowerInfo()
    T.eq(type(state), "string", "power state")
    T.ok(pct == nil or (pct >= 0 and pct <= 100), "percent")
    love.system.setClipboardText("copied")
    T.eq(love.system.getClipboardText(), "copied", "clipboard is local")
    T.eq(love.system.openURL("https://love2d.org"), false, "openURL fails softly")
end

function t.window()
    local w, h, flags = love.window.getMode()
    T.eq(w, 256, "w"); T.eq(h, 192, "h")
    T.eq(flags.vsync, 1, "vsync")
    T.ok(love.window.setMode(256, 192), "same size is fine")
    T.errors(function() love.window.setMode(800, 600) end, "256x192", "other sizes")
    love.window.setTitle("Test")
    T.eq(love.window.getTitle(), "Test", "title")
    love.window.setVSync(2)
    T.eq(love.window.getVSync(), 2, "30 fps mode")
    love.window.setVSync(1)
    T.eq(love.window.getDPIScale(), 1, "dpi")
    T.errors(function() love.window.showMessageBox("a", "b") end, "not supported", "message box")
end

function t.nds_extension()
    local used, peak, cap = love.nds.getMemory()
    T.ok(used > 0 and peak >= used and cap >= peak, "memory counters")
    T.eq(type(love.nds.isDSi()), "boolean", "isDSi")
    T.eq(love.nds.getMainScreen(), "top", "main screen")
end

function t.missing_modules_raise_clear_errors()
    T.errors(function() return love.physics.newWorld end, "love.physics.newWorld is not supported", "physics")
    T.errors(function() return love.thread.newThread end, "not supported", "thread")
    T.eq(require("love.audio"), love.audio, "require('love.audio')")
    T.eq(type(love.audio.newSource), "function", "love.audio is real")
    T.eq(type(love.sound.newSoundData), "function", "love.sound is real")
    T.errors(function() love.sound.newDecoder("x") end, "love.sound.newDecoder is not supported", "decoder")
end

function t.joystick_reports_none()
    T.eq(#love.joystick.getJoysticks(), 0, "no joysticks")
    T.eq(love.joystick.getJoystickCount(), 0, "count")
    T.errors(function() return love.joystick.getGamepadMapping end, "not supported", "others")
end

function t.conf_defaults()
    T.eq(type(love._conf), "table", "love._conf")
    T.eq(love._conf.window.width, 256, "conf width")
end

function t.dual_screen_api()
    local nds = love.nds
    T.eq(nds.isDualScreen(), false, "off by default (the bottom screen is the console)")
    nds.setDualScreen(true)
    T.eq(nds.isDualScreen(), true, "on")
    nds.setMainScreen("bottom")                 -- remembered, applied when dual mode ends
    nds.setDualScreen(false)
    T.eq(nds.isDualScreen(), false, "off again")
    T.eq(nds.getMainScreen(), "bottom", "main screen kept")
    nds.setMainScreen("top")
    T.eq(nds.getDrawScreen(), 0, "single-screen draws screen 0")
end

function t.dual_screen_interval()
    local nds = love.nds
    T.eq(nds.getDualInterval(), 2, "default: the screens alternate")
    nds.setDualInterval(3)
    T.eq(nds.getDualInterval(), 3, "set")
    nds.setDualInterval(0)
    T.eq(nds.getDualInterval(), 0, "0: the bottom screen only on request")
    nds.redrawBottom()
    T.errors(function() nds.setDualInterval(1) end, "0 or a whole number", "1 is not a cycle")
    T.errors(function() nds.setDualInterval(2.5) end, "whole number", "fractions")
    nds.setDualInterval(2)
end

function t.profiler_api()
    local nds = love.nds
    T.eq(nds.isProfiling(), false, "off by default")
    nds.setProfiler(true, false)
    T.eq(nds.isProfiling(), true, "on")
    nds.setProfiler(false)
    T.eq(nds.isProfiling(), false, "off again")
    T.eq(type(nds.getProfileText), "function", "text report")
end

return t
