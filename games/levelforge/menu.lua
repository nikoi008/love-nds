-- Title screen.
local Art = require("art")
local Snd = require("snd")
local UI = require("ui")

local Menu = {}
local big
local t = 0
local buttons = {
    { x = 48, y = 20, w = 160, h = 36, label = "PLAY LEVELS", act = "play" },
    { x = 48, y = 66, w = 160, h = 36, label = "MAKE A LEVEL", act = "edit" },
    { x = 48, y = 112, w = 160, h = 36, label = "MUSIC: ON", act = "music" },
}

function Menu.enter()
    Menu.small = Menu.small or love.graphics.getFont()
    big = big or love.graphics.newFont(24)
    buttons[3].label = Snd.music_on and "MUSIC: ON" or "MUSIC: OFF"
    t = 0
end

function Menu.update(dt) t = t + 1 end

function Menu.mousepressed(x, y)
    for _, b in ipairs(buttons) do
        if UI.hit(b, x, y) then
            Snd.play("click")
            if b.act == "music" then
                Snd.set_music(not Snd.music_on)
                b.label = Snd.music_on and "MUSIC: ON" or "MUSIC: OFF"
                love.nds.redrawBottom()
            else
                Game.go("pick", b.act)
            end
            return
        end
    end
end

function Menu.keypressed(k)
    if k == "x" or k == "return" then Game.go("pick", "play") end
end

function Menu.draw_bottom()
    love.graphics.clear(0.12, 0.14, 0.24)
    for _, b in ipairs(buttons) do UI.button(b) end
    love.graphics.print("A: play   touch: pick", 66, 168)
end

function Menu.draw_top()
    local g = love.graphics
    Art.draw_bg(t, 0)
    -- a floor with the hero running from a crawler
    local x = (t * 2) % 320 - 32
    for i = 0, 16 do g.draw(Art.tiles, Art.tq[i % 3 == 0 and 1 or 0], i * 16, 160) end
    for i = 0, 16 do g.draw(Art.tiles, Art.tq[1], i * 16, 176) end
    g.draw(Art.chars, Art.cq[1 + (t // 6) % 2], x, 144)
    g.draw(Art.chars, Art.cq[5 + (t // 10) % 2], x - 40, 148)
    g.setFont(big)
    g.setColor(0, 0, 0, 0.6)
    g.print("PIXEL FORGE", 52, 42)
    g.setColor(1, 0.85, 0.25)
    g.print("PIXEL FORGE", 50, 40)
    g.setColor(1, 1, 1)
    g.setFont(Menu.small)
end

return Menu
