-- love.keyboard / love.mouse / love.touch / love.nds input (no buttons held).
local T = require("tlib")
local t = {}

function t.keyboard_names()
    T.eq(love.keyboard.isDown("x"), false, "x not held")
    T.eq(love.keyboard.isDown("up", "f1", "space"), false, "valid but unmapped keys")
    T.errors(function() love.keyboard.isDown("lefft") end, "Invalid key constant: lefft", "typo")
    T.eq(love.keyboard.getScancodeFromKey("return"), "return", "scancode")
    T.eq(love.keyboard.isScancodeDown("whatever"), false, "scancodes are not validated")
end

function t.key_repeat_and_text_input()
    love.keyboard.setKeyRepeat(true)
    T.eq(love.keyboard.hasKeyRepeat(), true, "repeat on")
    love.keyboard.setKeyRepeat(false)
    T.eq(love.keyboard.hasKeyRepeat(), false, "repeat off")
    love.keyboard.setTextInput(true)
    T.eq(love.keyboard.hasTextInput(), true, "text input flag")
    love.keyboard.setTextInput(false)
    T.eq(love.keyboard.hasScreenKeyboard(), false, "no screen keyboard")
end

function t.default_keymap()
    T.eq(love.nds.getKey("a"), "x", "A -> x")
    T.eq(love.nds.getKey("b"), "z", "B -> z")
    T.eq(love.nds.getKey("start"), "return", "START -> return")
    T.eq(love.nds.getKey("select"), "escape", "SELECT -> escape")
end

function t.remap()
    love.nds.map("a", "space")
    T.eq(love.nds.getKey("a"), "space", "remapped")
    love.nds.map("a", "")
    T.eq(love.nds.getKey("a"), nil, "unmapped")
    love.nds.map("a", "x")
    T.errors(function() love.nds.map("a", "spacebar") end, "invalid", "bad key")
    T.errors(function() love.nds.map("q", "x") end, "invalid", "bad button")
end

function t.physical_buttons()
    T.eq(love.nds.isDown("a", "start"), false, "not held")
    T.errors(function() love.nds.isDown("turbo") end, "unknown button", "bad name")
end

function t.mouse()
    local x, y = love.mouse.getPosition()
    T.eq(math.type(x), "integer", "x is an integer")
    T.eq(love.mouse.isDown(1), false, "not touching")
    love.mouse.setPosition(10, 20)
    T.eq(love.mouse.getX(), 10, "setPosition x")
    T.eq(love.mouse.getY(), 20, "setPosition y")
    love.mouse.setVisible(false)
    T.eq(love.mouse.isVisible(), false, "visibility flag")
    love.mouse.setVisible(true)
    T.eq(love.mouse.isCursorSupported(), false, "no cursors")
    T.errors(function() love.mouse.newCursor("x") end, "not supported", "newCursor")
    T.errors(function() love.mouse.setRelativeMode(true) end, "absolute", "relative mode")
end

function t.touch_without_contact()
    T.eq(#love.touch.getTouches(), 0, "no touches")
    T.errors(function() love.touch.getPosition(nil) end, "Invalid active touch ID", "bad id")
end

return t
