function love.conf(t)
    t.identity = "pixelforge"       -- saved levels go to /love/data/pixelforge/ on the SD card
    t.window.title = "Pixel Forge"
    t.nds.dualscreen = true         -- top: the game / overview, bottom: the touch screen
    t.nds.dualinterval = 0          -- the bottom screen is only redrawn when something changes
end
