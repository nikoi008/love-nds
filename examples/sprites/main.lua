-- love-nds example: sprites. PNG images are converted to DS textures by
-- lovends; quads pick animation frames out of sprite sheets.
--
-- D-pad walks, A adds 20 spinning coins, B removes them, X toggles the
-- scissor window, Y rotates the whole scene. The bottom screen shows how
-- much of the DS's per-frame budget the scene uses.

local g = love.graphics
local hero, coin, tiles
local heroQuads, coinQuads, tileQuads = {}, {}, {}
local player = { x = 120, y = 120, frame = 1, t = 0, dir = 1 }
local coins = {}
local scissor = false
local spin = false
local angle = 0

local function addCoins(n)
    for _ = 1, n do
        coins[#coins + 1] = {
            x = love.math.random(8, 240), y = love.math.random(8, 170),
            vx = love.math.random(-40, 40), vy = love.math.random(-40, 40),
            t = love.math.random() * 8,
        }
    end
end

function love.load()
    hero = g.newImage("gfx/hero.png")
    coin = g.newImage("gfx/coin.png")
    tiles = g.newImage("gfx/tiles.png")
    for i = 0, 3 do heroQuads[i + 1] = g.newQuad(i * 16, 0, 16, 16, hero) end
    for i = 0, 7 do coinQuads[i + 1] = g.newQuad(i * 12, 0, 12, 12, coin) end
    for i = 0, 1 do tileQuads[i + 1] = g.newQuad(i * 16, 0, 16, 16, tiles) end
    love.math.setRandomSeed(7)
    addCoins(20)
end

function love.keypressed(key)
    if key == "x" then addCoins(20) end                       -- A
    if key == "z" then for _ = 1, 20 do coins[#coins] = nil end end  -- B
    if key == "s" then scissor = not scissor end              -- X
    if key == "a" then spin = not spin end                    -- Y
end

function love.update(dt)
    local kd = love.keyboard.isDown
    local dx, dy = 0, 0
    if kd("left") then dx = -1 end
    if kd("right") then dx = 1 end
    if kd("up") then dy = -1 end
    if kd("down") then dy = 1 end
    player.x = math.max(0, math.min(240, player.x + dx * 70 * dt))
    player.y = math.max(0, math.min(176, player.y + dy * 70 * dt))
    if dx ~= 0 then player.dir = dx end
    if dx ~= 0 or dy ~= 0 then
        player.t = player.t + dt
        player.frame = math.floor(player.t * 8) % 4 + 1
    end
    for _, c in ipairs(coins) do
        c.x, c.y, c.t = c.x + c.vx * dt, c.y + c.vy * dt, c.t + dt * 10
        if c.x < 0 or c.x > 244 then c.vx = -c.vx end
        if c.y < 0 or c.y > 180 then c.vy = -c.vy end
    end
    if spin then angle = angle + dt * 0.5 end
end

function love.draw()
    if scissor then g.setScissor(32, 24, 192, 144) end
    g.push()
    if spin then
        g.translate(128, 96)
        g.rotate(angle)
        g.translate(-128, -96)
    end
    -- Background: 16 x 12 tiles.
    for ty = 0, 11 do
        for tx = 0, 15 do
            local q = tileQuads[((tx + ty) % 7 == 0) and 2 or 1]
            g.draw(tiles, q, tx * 16, ty * 16)
        end
    end
    for _, c in ipairs(coins) do
        g.draw(coin, coinQuads[math.floor(c.t) % 8 + 1], c.x, c.y)
    end
    -- The hero is drawn at 2x, flipped with a negative x scale.
    g.draw(hero, heroQuads[player.frame], player.x + 8, player.y + 8, 0,
           2 * player.dir, 2, 8, 8)
    g.pop()
    g.setScissor()

    local s = g.getStats()
    local used = love.nds.getMemory()
    love.nds.console(string.format(
        "\x1b[0;0Hsprites example\n\n" ..
        "fps %-3d  cpu %5d us    \n" ..
        "coins %-4d draw calls %-5d \n" ..
        "polygons %4d / 2048       \n" ..
        "vertices %4d / 6144       \n" ..
        "dropped  %4d              \n" ..
        "texture memory %6d B   \n" ..
        "lua heap %5d KB           \n\n" ..
        "D-pad walk   A +20 coins\nB -20 coins  X scissor\nY rotate scene\n",
        love.timer.getFPS(), love.nds.getCPU(), #coins, s.drawcalls,
        s.polygons, s.vertices, s.dropped, s.texturememory, used // 1024))
end
