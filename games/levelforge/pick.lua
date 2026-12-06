-- Choosing a level. Modes: "play" (menu), "edit" (menu: new or existing),
-- "load" and "save" (from the editor).
local Level = require("level")
local Store = require("store")
local Snd = require("snd")
local UI = require("ui")

local Pick = {}
local mode, list, rows, to_save
local back = { x = 0, y = 176, w = 64, h = 16, label = "BACK" }

local TITLES = {
    play = "Choose a level to play",
    edit = "Choose a level to edit",
    load = "Load a level",
    save = "Save into a slot",
}

function Pick.enter(m, grid)
    mode, to_save = m, grid
    list = Store.list()
    rows = {}
    if mode == "edit" then rows[#rows + 1] = { new = true, label = "+ New empty level" } end
    for i = 1, Store.count() do
        local e = list[i]
        local ok = true
        if mode == "save" then ok = e.slot
        elseif mode == "play" then ok = e.used end
        if mode ~= "save" or e.slot then
            rows[#rows + 1] = { index = i, e = e, ok = ok }
        end
    end
end

local function leave()
    if mode == "load" or mode == "save" then Game.go("edit") else Game.go("menu") end
end

function Pick.keypressed(k)
    if k == "return" or k == "z" then Snd.play("click"); leave() end
end

function Pick.mousepressed(x, y)
    if UI.hit(back, x, y) then Snd.play("click"); leave() return end
    local r = rows[(y - 16) // 16 + 1]
    if not r or y < 16 then return end
    if r.new then
        Snd.play("click"); Game.go("edit", Level.empty(), nil)
        return
    end
    if not r.ok then Snd.play("error") return end
    local i = r.index
    if mode == "play" then
        Snd.play("click")
        Game.go("play", Store.load(i), { back = "menu", index = i, title = Store.name(i) })
    elseif mode == "edit" or mode == "load" then
        Snd.play("click")
        local slot = Store.is_slot(i) and (i - #Store.DEMOS) or nil
        Game.go("edit", Store.load(i), slot, mode == "load" and ("Loaded " .. Store.name(i)) or nil)
    elseif mode == "save" then
        local ok, err = Store.save(i, to_save)
        if ok then
            Snd.play("save")
            Game.go("edit", to_save, i - #Store.DEMOS, "Saved to " .. Store.name(i))
        else
            Snd.play("error")
            list[i].err = err
            Pick.message = "Save failed: " .. err
            love.nds.redrawBottom()
        end
    end
end

function Pick.draw_bottom()
    local g = love.graphics
    g.clear(0.12, 0.14, 0.24)
    UI.shadow(TITLES[mode], 8, 2)
    for n, r in ipairs(rows) do
        local y = 16 + (n - 1) * 16
        g.setColor(n % 2 == 0 and 0.2 or 0.17, 0.23, 0.38)
        g.rectangle("fill", 0, y, 256, 16)
        g.setColor(1, 1, 1)
        if r.new then
            g.print(r.label, 8, y + 2)
        else
            local e = r.e
            if r.ok then g.setColor(1, 1, 1) else g.setColor(0.5, 0.55, 0.65) end
            g.print(e.name, 8, y + 2)
            local info = e.used and ("%d gears, %d enemies"):format(e.coins, e.enemies) or "(empty)"
            if mode == "save" and e.used then info = "(will overwrite)" end
            g.print(info, 110, y + 2)
        end
        g.setColor(1, 1, 1)
    end
    if Pick.message then g.setColor(1, 0.5, 0.4); g.print(Pick.message, 72, 180); g.setColor(1, 1, 1) end
    UI.button(back)
end

function Pick.draw_top()
    local g = love.graphics
    g.setColor(0.08, 0.1, 0.2)
    g.rectangle("fill", 0, 0, 256, 192)
    g.setColor(1, 1, 1)
    UI.shadow("PIXEL FORGE", 90, 40)
    UI.shadow(TITLES[mode], 70, 80)
    UI.shadow("Tap a level on the touch screen", 40, 100)
    if mode == "save" then UI.shadow("Needs an SD card in the cart.", 48, 130) end
end

function Pick.update() end

return Pick
