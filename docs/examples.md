# Examples guide

Every folder here is a normal LÖVE game. Build one with
`build.bat examples\<name>` (Windows) or
`python3 tools/lovends/lovends.py build examples/<name> -o out/<name>.nds`,
or run `build.bat` with no arguments to build them all into `out\`.

The DS buttons arrive as keys: A = `x`, B = `z`, X = `s`, Y = `a`,
L = `q`, R = `w`, START = `return`, SELECT = `escape`. The controls below use
the DS button names.

Suggested order if you are new: **hello → input → primitives → sprites →
text → breakout**, then the feature examples you need.

---

## Pixel Forge (`games/levelforge`)

An original platformer with a level editor, and the largest example. It uses
both screens, the touch screen, SpriteBatch, sound effects, streamed music
and SD card saves.

* **Menu** (touch screen): PLAY LEVELS, MAKE A LEVEL, and MUSIC ON/OFF.
* **Play**: D-pad moves, B runs, A jumps, START goes back, SELECT restarts
  the level. Stomp crawlers and flutters, avoid spikes and spikers, collect
  gears and reach the flag.
* **Make a level**: on the touch screen, pick a tool and tap or drag to
  place it. The hand tool, the D-pad, or L / R scroll. **PLAY** tests the
  level, **SAVE** writes it to the SD card, **LOAD** reads one back. The top
  screen shows the whole 64×16 level.
* **Saves** go to `/love/data/pixelforge/levels/slotN.lvl`. Levels are plain
  text (`PIXELFORGE 1` and 16 lines of 64 characters; the characters are
  defined in `level.lua`), so you can also edit them on the PC.

What to look at in the code:

* `conf.lua` sets `t.identity = "pixelforge"` (the save folder),
  `t.nds.dualscreen = true` and `t.nds.dualinterval = 0`. The bottom screen
  is only redrawn when something changes (`love.nds.redrawBottom()`), so the
  game on the top screen runs at a full 60 fps.
* `main.lua` switches between scenes (`menu.lua`, `pick.lua`, `play.lua`,
  `edit.lua`), each a table of LÖVE callbacks.
* `sim.lua` holds the game rules with no drawing, so they can be tested
  without a DS: `lua tests/sim_test.lua` has a bot finish the demo levels.
* `make_assets.py` generates all the art, sound and music, and
  `make_levels.py` the three demo levels. `lovends.json` leaves these
  scripts and the tests out of the ROM.

---

## Breakout (`examples/breakout`)

<img src="img/host/breakout_60.png" width="256" alt="Breakout">

A small complete game in plain LÖVE code, played on the touch screen. The
D-pad or the stylus moves the paddle, A or a tap serves, START pauses.

## Hello (`examples/hello`)

<img src="img/host/hello_179.png" width="256" alt="Hello">

The smallest program. D-pad moves a square, A changes its colour, B pauses
the spinner, the stylus drags a dot. START raises a test error so you can see
the error screen. It also loads `util.lua` with `require`.

## Input (`examples/input`)

<img src="img/host/input_179.png" width="256" alt="Input">

A drawing of the DS that lights up each button, the LÖVE key it is mapped
to, every input event as it arrives, and the stylus trail. SELECT swaps the
screens, START toggles key repeat. `conf.lua` remaps Y to `space` with
`t.nds.keymap`.

## Primitives (`examples/primitives`)

<img src="img/host/primitives_179.png" width="256" alt="Primitives">

Every `love.graphics` shape on two pages: rectangles (also rounded),
circles, ellipses, arcs, polygons, lines and points, line joins, transforms
and translucency. A / B change page, X toggles wireframe, Y thick lines.

## Sprites (`examples/sprites`)

<img src="img/host/sprites_179.png" width="256" alt="Sprites">

Images, quads and sprite-sheet animation. D-pad walks, A adds 20 spinning
coins, B removes them, X toggles a scissor window, Y rotates the whole
scene. The bottom screen shows how much of the per-frame hardware budget the
scene uses.

## Text (`examples/text`)

<img src="img/host/text_60.png" width="256" alt="Text">

A TrueType font (Caladea), the built-in font at several sizes, an image font
and a Text object. A / B change the `printf` alignment, X toggles the
colour-cycling title, the D-pad scrolls the wrapped paragraph. Font sizes
written as numbers in the code are packaged automatically.

## SpriteBatch (`examples/spritebatch`)

A 16×12 tiled floor drawn from one SpriteBatch (one draw call), with a few
rotating, coloured sprites on top. `conf.lua` turns the profiler on
(`t.nds = { profiler = true }`), so you can see how cheap the batch is.

## Canvas (`examples/canvas`)

Two uses of `love.graphics.newCanvas`:

* a 128×48 canvas redrawn every frame and shown at twice the size, for a
  chunky low-resolution look (A switches it off and on);
* a tile map drawn into a canvas once and then only copied, which is much
  cheaper than drawing the tiles every frame. Touch the bottom half to draw
  marks on it: a canvas keeps what was drawn into it.

All canvases together must fit 128 KB, and canvases cannot be used together
with dual-screen mode.

## Dual screen (`examples/dualscreen`)

`love.draw()` draws the top screen and `love.draw_screen_1()` the bottom
(touch) screen. A switches dual-screen mode off and on. B cycles how often
the bottom screen is redrawn: every 2nd frame (30 fps each), every 3rd (top
40 / bottom 20), every 4th (45 / 15), or only when touched (top 60 fps). Hold
L + R and press SELECT to see the profiler, which reports the real frame
rate of each screen.

## Banner (`examples/banner`)

<img src="images/banner.png" width="512" alt="The love-nds banner">

The banner at the top of the README, drawn live by the DS: the console icon
and pixel hearts are plain rectangles, the title is the built-in font at
32 px. The bottom screen types out taglines one by one. Tap it to send
hearts floating up, and press A for the next line. The README image is the
256 x 64 strip in the middle of the top screen, scaled up 5x.

## Audio (`examples/audio`)

<img src="img/host/audio_110.png" width="256" alt="Audio">

Sound effects and streamed music:

* A blip, B laser (random pitch), X boom, L plays 20 blips at once (only 14
  effect voices exist, so the oldest are replaced).
* Y pauses and resumes the music, START restarts it, up / down change its
  volume, left / right pan the blip.
* The bottom screen shows `love.nds.audioStats()`: `underruns` and
  `starved` should stay at 0.

`make_assets.py` regenerates the sounds (needs ffmpeg for the music). See
[08-audio.md](08-audio.md).

## Microphone (`examples/mic`)

<img src="img/host/mic_260.png" width="256" alt="Microphone">

Records with LÖVE's `RecordingDevice` and plays the recording back:

* The bar is `love.nds.getMicLevel()`, the loudness of the last 1/60 s.
* Hold A to record (up to 5 s), B plays it back, X at double speed, Y at
  half speed. The middle shows the recording's waveform (here the host
  build's simulated microphone, a steady tone).
* Works in DS mode and DSi mode. In melonDS, white noise or WAV mic input
  is only fed while the "Mic" hotkey is held.

See [08-audio.md](08-audio.md#88-recording).

## Camera draw (`examples/camera-draw`, DSi only)

<img src="img/host/camera-draw_110.png" width="256" alt="Camera draw">

Take a photo with the DSi camera, then draw on it with the stylus (the
picture above is the host build's simulated camera, a test pattern):

* The live picture fills the touch screen; tap it or press A to take the
  photo, L / R pick the inner / outer camera.
* Then the stylus draws. X changes the colour, Y the brush size, L turns the
  eraser on and off (it removes whole strokes), SELECT clears the drawing, B
  goes back to the camera. The top screen shows the controls.
* Uses `love.nds.camera` ([05-api.md](05-api.md#lovendscamera-dsi-cameras)).
  The ROM is DSi-only: on a DS it shows the "needs DSi mode" screen.

## Save (`examples/save`)

A launch counter and a tap counter saved to the SD card with
`love.filesystem.write`. Tap the screen to count, SELECT deletes the save.
`conf.lua` sets `t.identity = "save-example"`, so the file is
`/love/data/save-example/save.txt`. In melonDS, enable DLDI and an SD image
first (see [Getting started](getting-started.md#saving-in-melonds-sd-card)).

---

## Tests that double as examples

`tests/api` is the API test suite (run by `tools/test.sh`), and
`tests/error` and `tests/errhandler` show the built-in error screen and a
custom `love.errorhandler`. `tests/inlinec` shows [inline C](inline-c.md):
C functions written in `main.lua` and called every frame, timed against the
same code in Lua (building it needs BlocksDS).
