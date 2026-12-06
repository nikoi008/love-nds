function love.conf(t)
    t.window.title = "love-nds input"
    -- Remap one button to show conf.lua key maps: Y also acts as "space".
    t.nds.keymap = { y = "space" }
end
