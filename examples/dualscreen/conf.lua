function love.conf(t)
    t.window.title = "Dual screen"
    t.nds.dualscreen = true     -- love.draw = top screen, love.draw_screen_1 = bottom (touch) screen
end
