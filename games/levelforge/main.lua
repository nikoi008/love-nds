-- Pixel Forge: a platformer and level maker for the Nintendo DS (love-nds).
--
--   top screen:    love.draw()           the game / the level overview
--   bottom screen: love.draw_screen_1()  menus, the editor, the status
--
-- Each screen of the game is a module (menu, pick, edit, play) with the same
-- callbacks; Game.go(name, ...) switches between them.
local Art = require("art")
local Snd = require("snd")

Game = {}
local screens = {}
local cur

function Game.go(name, ...)
    cur = screens[name]
    cur.enter = cur.enter or function() end
    cur.enter(...)
    love.nds.redrawBottom()
end

function love.load()
    love.graphics.setBackgroundColor(0.45, 0.7, 0.95)
    Art.load()
    Snd.load()
    for _, n in ipairs({ "menu", "pick", "edit", "play" }) do screens[n] = require(n) end
    love.nds.setDualInterval(0)
    Game.go("menu")
end

function love.update(dt) if cur.update then cur.update(dt) end end

function love.draw()
    love.graphics.setColor(1, 1, 1)
    cur.draw_top()
end

function love.draw_screen_1()
    love.graphics.setColor(1, 1, 1)
    cur.draw_bottom()
end

function love.keypressed(k) if cur.keypressed then cur.keypressed(k) end end
function love.mousepressed(x, y) if cur.mousepressed then cur.mousepressed(x, y) end end
function love.mousemoved(x, y) if cur.mousemoved then cur.mousemoved(x, y) end end
function love.mousereleased(x, y) if cur.mousereleased then cur.mousereleased(x, y) end end
