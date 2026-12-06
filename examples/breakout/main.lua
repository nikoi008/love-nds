-- Breakout for love-nds: a complete little game in plain LÖVE code.
--
-- D-pad or stylus moves the paddle, A (or a tap) serves, START pauses.
-- It runs on the touch screen (conf.lua); the top screen shows the
-- console.

local g = love.graphics
local W, H = g.getDimensions()

local COLS, ROWS = 10, 6
local BRICK_W, BRICK_H = 24, 9
local colours = {
    { 0.95, 0.3, 0.3 }, { 0.95, 0.6, 0.2 }, { 0.95, 0.9, 0.3 },
    { 0.4, 0.85, 0.35 }, { 0.3, 0.6, 0.95 }, { 0.7, 0.4, 0.95 },
}

local paddle = { x = W / 2, y = H - 14, w = 40, h = 6, speed = 180 }
local ball = { x = 0, y = 0, r = 3, vx = 0, vy = 0 }
local bricks, left
local score, best, lives, level = 0, 0, 3, 1
local state = "serve"       -- serve, play, paused, over, won
local bigFont, font
local flash = 0

local function newLevel()
    bricks, left = {}, 0
    for row = 1, ROWS do
        for col = 1, COLS do
            bricks[#bricks + 1] = {
                x = 8 + (col - 1) * (BRICK_W + 0), y = 20 + (row - 1) * (BRICK_H + 2),
                row = row, alive = true,
            }
            left = left + 1
        end
    end
end

local function serve()
    state = "serve"
    ball.vx, ball.vy = 0, 0
end

local function launch()
    local speed = 110 + level * 15
    local a = (love.math.random() - 0.5) * 1.2 - math.pi / 2
    ball.vx, ball.vy = math.cos(a) * speed, math.sin(a) * speed
    state = "play"
end

function love.load()
    bigFont = g.newFont(24)
    font = g.getFont()
    g.setBackgroundColor(0.06, 0.06, 0.1)
    newLevel()
    serve()
end

function love.keypressed(key)
    if key == "x" and (state == "serve") then launch()
    elseif key == "x" and (state == "over" or state == "won") then
        if state == "over" then score, lives, level = 0, 3, 1 else level = level + 1 end
        newLevel()
        serve()
    elseif key == "return" then
        if state == "play" then state = "paused" elseif state == "paused" then state = "play" end
    end
end

function love.touchpressed()
    if state == "serve" then launch() end
end

local function clamp(v, lo, hi) return math.max(lo, math.min(hi, v)) end

local function hitBricks()
    for _, b in ipairs(bricks) do
        if b.alive and ball.x + ball.r > b.x and ball.x - ball.r < b.x + BRICK_W and
           ball.y + ball.r > b.y and ball.y - ball.r < b.y + BRICK_H then
            b.alive = false
            left = left - 1
            score = score + (ROWS - b.row + 1) * 10
            best = math.max(best, score)
            flash = 0.08
            -- Bounce on the side the ball came from.
            local ox = math.min(ball.x + ball.r - b.x, b.x + BRICK_W - (ball.x - ball.r))
            local oy = math.min(ball.y + ball.r - b.y, b.y + BRICK_H - (ball.y - ball.r))
            if ox < oy then ball.vx = -ball.vx else ball.vy = -ball.vy end
            return
        end
    end
end

function love.update(dt)
    flash = math.max(0, flash - dt)
    if state == "paused" then return end

    local kd = love.keyboard.isDown
    if kd("left") then paddle.x = paddle.x - paddle.speed * dt end
    if kd("right") then paddle.x = paddle.x + paddle.speed * dt end
    if love.mouse.isDown(1) then paddle.x = love.mouse.getX() end
    paddle.x = clamp(paddle.x, paddle.w / 2, W - paddle.w / 2)

    if state == "serve" then
        ball.x, ball.y = paddle.x, paddle.y - ball.r - 1
        return
    end
    if state ~= "play" then return end

    ball.x = ball.x + ball.vx * dt
    ball.y = ball.y + ball.vy * dt
    if ball.x < ball.r then ball.x, ball.vx = ball.r, math.abs(ball.vx) end
    if ball.x > W - ball.r then ball.x, ball.vx = W - ball.r, -math.abs(ball.vx) end
    if ball.y < ball.r then ball.y, ball.vy = ball.r, math.abs(ball.vy) end

    -- Paddle: the hit position steers the ball.
    if ball.vy > 0 and ball.y + ball.r >= paddle.y and ball.y < paddle.y + paddle.h and
       math.abs(ball.x - paddle.x) <= paddle.w / 2 + ball.r then
        local speed = math.sqrt(ball.vx ^ 2 + ball.vy ^ 2) * 1.02
        local off = (ball.x - paddle.x) / (paddle.w / 2)
        local a = -math.pi / 2 + off * 1.0
        ball.vx, ball.vy = math.cos(a) * speed, math.sin(a) * speed
        ball.y = paddle.y - ball.r
    end

    hitBricks()
    if left == 0 then state = "won" end
    if ball.y > H + 8 then
        lives = lives - 1
        if lives == 0 then state = "over" else serve() end
    end
end

function love.draw()
    for _, b in ipairs(bricks) do
        if b.alive then
            local c = colours[b.row]
            g.setColor(c[1], c[2], c[3])
            g.rectangle("fill", b.x + 1, b.y, BRICK_W - 2, BRICK_H)
        end
    end
    g.setColor(1, 1, 1)
    g.rectangle("fill", paddle.x - paddle.w / 2, paddle.y, paddle.w, paddle.h, 3)
    g.setColor(1, 1, 0.8)
    g.circle("fill", ball.x, ball.y, ball.r)

    g.setColor(0.8, 0.8, 0.8)
    g.print("SCORE " .. score, 6, 4)
    g.printf("LIVES " .. lives, 0, 4, W - 6, "right")
    g.printf("LEVEL " .. level, 0, 4, W, "center")

    local msg = ({ serve = "A or tap to serve", paused = "paused",
                   over = "game over - A to restart", won = "level clear - A for the next" })[state]
    if msg then
        g.setFont(bigFont)
        g.setColor(1, 1, 1, 0.9)
        local title = (state == "over") and "GAME OVER" or (state == "won") and "WELL DONE" or "BREAKOUT"
        g.printf(title, 0, 96, W, "center")
        g.setFont(font)
        g.printf(msg, 0, 126, W, "center")
    end
    if flash > 0 then
        g.setColor(1, 1, 1, 0.15)
        g.rectangle("fill", 0, 0, W, H)
    end

    love.nds.console(string.format("\x1b[0;0HBreakout (love-nds)\n\nscore %-6d best %-6d\nlives %d  level %d  bricks %-3d\n\n" ..
        "fps %-3d  cpu %5d us\n\nD-pad / stylus: paddle\nA / tap: serve\nSTART: pause\n",
        score, best, lives, level, left, love.timer.getFPS(), love.nds.getCPU()))
end
