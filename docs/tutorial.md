# Tutorial: your first game

This tutorial builds a tiny game: a ball you move with the D-pad, coins to
catch, and a score. It assumes you've followed
[Getting started](getting-started.md) once, so `build.bat` (or `lovends.py`)
works.

## 1. Make the folder

```
catch/
  main.lua
  conf.lua
```

A love-nds game is an ordinary LÖVE 11 folder. Later you can add images
(PNG, JPEG, BMP, GIF, WebP, TGA), fonts (TTF, OTF), sounds (WAV, OGG, MP3,
FLAC) and an optional `lovends.json` for ROM settings.

## 2. conf.lua

```lua
function love.conf(t)
    t.window.title = "Catch"          -- ROM title and save folder name
    if t.nds then                     -- desktop LÖVE has no t.nds
        t.nds.screen = "top"          -- or "bottom" for the touch screen
    end
end
```

All `t.nds` options are in the
[API reference](05-api.md#conflua-options).

## 3. main.lua

```lua
local player = { x = 128, y = 150 }
local coin = { x = 64, y = 0 }
local score = 0

function love.update(dt)
    if love.keyboard.isDown("left")  then player.x = player.x - 120 * dt end
    if love.keyboard.isDown("right") then player.x = player.x + 120 * dt end

    coin.y = coin.y + 60 * dt
    if math.abs(coin.x - player.x) < 14 and math.abs(coin.y - player.y) < 14 then
        score = score + 1
        coin.x, coin.y = love.math.random(16, 240), 0
    elseif coin.y > 192 then
        coin.x, coin.y = love.math.random(16, 240), 0
    end
end

function love.draw()
    love.graphics.print("Score: " .. score, 8, 8)
    love.graphics.setColor(1, 0.85, 0.2)
    love.graphics.circle("fill", coin.x, coin.y, 6)
    love.graphics.setColor(1, 1, 1)
    love.graphics.circle("fill", player.x, player.y, 10)
end

function love.keypressed(key)
    if key == "escape" then love.event.quit("restart") end   -- SELECT restarts
end
```

## 4. Build and run

```bat
build.bat catch
```

or on any system:

```sh
python3 tools/lovends/lovends.py build catch -o out/catch.nds
```

Open `out/catch.nds` in melonDS. The D-pad moves the ball.

## How the DS differs from a PC

* **Screens:** each is 256×192 pixels. By default your game is on the top
  screen and the bottom one is a text console. Use `t.nds.screen = "bottom"`
  for touch games, or `t.nds.dualscreen = true` to draw on both (see the
  [dualscreen example](examples.md#dual-screen-examplesdualscreen)).
* **Buttons are keys:**

  | DS | LÖVE key | | DS | LÖVE key |
  |---|---|---|---|---|
  | D-pad | `up` `down` `left` `right` | | L / R | `q` / `w` |
  | A / B | `x` / `z` | | START | `return` |
  | X / Y | `s` / `a` | | SELECT | `escape` |

  Change them with `t.nds.keymap`, e.g. `{ a = "space" }`.
* **Stylus:** mouse button 1 and a touch, in bottom-screen coordinates.
* **Limits:** 2048 polygons per frame (a sprite is one), 256 KB of texture
  memory, about 2 MB of Lua memory, and a 67 MHz CPU without floating point.

## Next steps

* **Add a sprite:** put `ball.png` in the folder and
  `img = love.graphics.newImage("ball.png")`. It's converted when you build.
* **Add a font:** `love.graphics.newFont("myfont.ttf", 16)`. Write sizes as
  numbers so they get packaged.
* **Add sound:** `love.audio.newSource("coin.wav", "static"):play()`.
* **Save the best score:** set `t.identity = "catch"` and use
  `love.filesystem.write("best.txt", tostring(best))`. See the
  [save example](examples.md#save-examplessave).

## Tips for speed

* Draw many sprites with a SpriteBatch instead of one `draw` each.
* Use integers for per-frame maths where you can: every float operation is
  a library call on the DS.
* Reuse tables instead of making new ones every frame.
* Hold **L + R and press SELECT** to open the profiler and see where each
  frame's time goes ([details](05-api.md#profiler)).

## Testing on the PC

Most love-nds games also run in desktop LÖVE 11.5 with a 256×192 window,
which is the quickest way to try changes. Check for the DS parts first
(`if love.nds then ... end`) so the same code runs in both.
