# 5. Supported API (LÖVE 11.5) and differences

Legend: **✓** as in LÖVE · **~** supported with a documented difference ·
**✗** exists and raises `love.x.y is not supported on love-nds` (or a
more specific message).

No LÖVE 11 function is missing: names that cannot work raise an error that
names them, and whole modules love-nds does not have (`love.physics`,
`love.thread`, …) raise on first use. Nothing fails silently. Approximations
print a one-time warning.

Everything below is exercised by the API test suite (`tests/api`) and the
examples, which have also been run in melonDS. Real DS hardware has not been
tested yet ([verification log](verification.md)).

**Contents:** [conf.lua options](#conflua-options) ·
[Callbacks](#callbacks) · [love.graphics](#lovegraphics) ·
[Canvas](#canvas) · [love.keyboard](#lovekeyboard) ·
[love.mouse and love.touch](#lovemouse-and-lovetouch) ·
[love.event, love.timer](#loveevent-lovetimer) · [love.math](#lovemath) ·
[SpriteBatch](#spritebatch) · [love.filesystem](#lovefilesystem) ·
[love.system, love.window](#lovesystem-lovewindow) ·
[love.nds](#lovends-ds-extension) · [Dual-screen mode](#dual-screen-mode) ·
[Profiler](#profiler) · [Performance notes](#performance-notes) ·
[love.audio](#loveaudio-and-source) · [love.sound](#lovesound-and-sounddata) ·
[Modules not available](#modules-not-available) · [Lua](#lua)

## conf.lua options

love-nds reads `conf.lua` like LÖVE. These standard fields are used:

| Field | Effect on the DS |
|---|---|
| `t.identity` | name of the save folder: `/love/data/<identity>/` on the SD card |
| `t.window.title` | window title; also the save folder name when `t.identity` is not set (the ROM title comes from `lovends.json`, then this) |
| `t.window.vsync` | `1` (default) 60 fps, `2` 30 fps |
| `t.modules.<name> = false` | leave out an optional module, as in LÖVE |

The other LÖVE fields are accepted and ignored. DS settings live in
`t.nds`, which does not exist in desktop LÖVE, so wrap them in `if t.nds then
... end` when the game should also run on the PC:

| Field | Default | Meaning |
|---|---|---|
| `t.nds.screen` | `"top"` | where `love.graphics` draws in single-screen mode: `"top"` or `"bottom"` (the touch screen). The other screen shows the text console |
| `t.nds.keymap` | `{}` | change which LÖVE key a DS button sends, e.g. `{ a = "space", l = "lshift", select = "" }` (`""` unmaps). Buttons: `a b x y l r start select up down left right` |
| `t.nds.dualscreen` | `false` | draw on both screens: `love.draw()` top, `love.draw_screen_1()` bottom. See [Dual-screen mode](#dual-screen-mode) |
| `t.nds.dualinterval` | `2` | in dual-screen mode, draw the bottom screen once every *n* frames (`2`, `3`, `4`, ...), or `0` for only when `love.nds.redrawBottom()` is called |
| `t.nds.profiler` | `false` | `true` starts the [profiler](#profiler); `"lua"` also turns on Lua sampling |
| `t.nds.sleep` | `true` | `false` keeps the game running when the lid is closed (`love.focus` is then called) |

```lua
function love.conf(t)
    t.identity = "mygame"             -- saves go to /love/data/mygame/
    t.window.title = "My Game"
    if t.nds then
        t.nds.dualscreen = true
        t.nds.dualinterval = 0        -- bottom screen redrawn on request only
        t.nds.keymap = { a = "space" }
    end
end
```

## Callbacks

* **✓** `load`, `update`, `draw`, `run`, `keypressed`, `keyreleased`,
  `mousepressed`, `mousereleased`, `mousemoved`, `touchpressed`,
  `touchmoved`, `touchreleased`, `quit`, custom events via `love.handlers`
* **✓** `errorhandler` (and `errhand`): called with the message while the
  failing stack is still visible to `debug.traceback`. The loop it returns
  runs; if it fails, the built-in error screen is shown
* **~** `focus`: `focus(false)` when the game sees the lid closed and
  `focus(true)` when it opens again. By default libnds puts the DS to sleep
  as soon as the lid closes, so a game may only see this with
  `t.nds.sleep = false` or `love.nds.setSleepOnLid(false)`
* never called: `textinput`, `wheelmoved`, `resize`, `filedropped`,
  `directorydropped`, `joystick*`, `gamepad*`, `lowmemory`, `displayrotated`

## love.graphics

**Drawing**
* **✓** `rectangle` (including rounded corners), `circle`, `ellipse`, `arc`
  (`pie`, `open`, `closed`), `line`, `points` (including per-point
  colours), `clear`
* **~** `polygon("fill")`: a fan from the first vertex, as LÖVE (convex and
  star-shaped polygons); use `love.math.triangulate` for others
* **✓** `draw(image, [quad,] x, y, r, sx, sy, ox, oy, kx, ky)`, `draw(text, …)`
* **✗** `draw` with a Transform object, `drawInstanced`, `drawLayer`

**Images and quads**
* **✓** `newImage(filename [, settings])`, `newQuad(x, y, w, h, sw, sh | image)`
* **~** `newImage` takes file names only, converted by lovends; ImageData
  and FileData arguments raise an error
* **✓** Image: `getWidth`, `getHeight`, `getDimensions`, `getPixel*`,
  `getDPIScale`, `getWrap`, `setWrap`, `getFormat`, `getTextureType`,
  `getMipmapCount`, `getLayerCount`, `getDepth`, `isCompressed`, `release`,
  `type`, `typeOf`
* **~** `setFilter`/`getFilter`, `setDefaultFilter`/`getDefaultFilter`:
  the DS samples nearest only. `"linear"` is stored and reported, and warns
  once
* **~** `setWrap("repeat" | "mirroredrepeat")`: only for power-of-two
  images; `"clampzero"` raises an error
* **✗** `replacePixels`, `generateMipmaps`, `setDepthSampleMode`
* **✓** Quad: `getViewport`, `setViewport`, `getTextureDimensions`,
  `getLayer`, `setLayer(1)`, `release`

**Fonts and text**
* **✓** `newFont([file,] [size])`, `setNewFont`, `setFont`, `getFont`,
  `newImageFont(file, glyphs [, extraspacing])`, `print`, `printf`
  (`left` `center` `right` `justify`), coloured text, `newText`
* **~** fonts are atlases rendered by lovends at the sizes used in the code
  or listed in `lovends.json`; other sizes use the nearest packaged one
  (warning). There is no kerning. BMFont (`.fnt`) and Rasterizer
  arguments raise an error
* **✓** Font: `getHeight`, `getAscent`, `getDescent`, `getBaseline`,
  `getLineHeight`, `setLineHeight`, `getWidth`, `getWrap`, `hasGlyphs`,
  `getKerning` (always 0), `getDPIScale`, `setFilter`, `getFilter`,
  `release`
* **✗** Font: `setFallbacks`
* **✓** Text: `set`, `setf`, `add`, `addf`, `clear`, `getWidth`,
  `getHeight`, `getDimensions`, `getFont`, `setFont`, `release`
* **~** limits: 2048 characters and 256 lines per `print`/`printf` call

**State**
* **✓** `setColor`, `getColor`, `setBackgroundColor`, `getBackgroundColor`,
  `setLineWidth`, `getLineWidth`, `setLineJoin` (`miter` `bevel` `none`),
  `getLineJoin`, `setPointSize`, `getPointSize`, `setScissor`,
  `getScissor`, `intersectScissor`, `setWireframe`, `isWireframe`, `reset`
* **~** `setLineStyle("smooth")` is accepted, but lines are always drawn
  rough
* **~** `setBlendMode`: `"alpha"` and `"replace"`. `"add"` is drawn as
  alpha (warning). Others raise an error. Alpha mode is always
  `"alphamultiply"`
* **~** `setColorMask`: only the all-true form
* **~** colours are quantised to RGB555 and 5-bit alpha

**Transforms**
* **✓** `push` (`"transform"` and `"all"`), `pop`, `origin`, `translate`,
  `rotate`, `scale`, `shear`, `transformPoint`, `inverseTransformPoint`,
  `getStackDepth`
* **~** stack depth 31 (LÖVE: 64)
* **✗** `applyTransform`, `replaceTransform` (no Transform objects yet)

**Information**
* **✓** `getWidth` (256), `getHeight` (192), `getDimensions`, `getPixel*`,
  `getDPIScale` (1), `isActive`, `isGammaCorrect` (false),
  `getRendererInfo`, `getSystemLimits`, `getSupported`, `getTextureTypes`,
  `getImageFormats`, `getCanvasFormats`, `getStencilTest`,
  `getDepthMode`, `getFrontFaceWinding`, `getMeshCullMode`, `flushBatch`
  (no-op), `discard` (no-op), `present`
* **~** `getStats`: LÖVE's fields plus `polygons`, `vertices`, `dropped`
  (hardware budget of the last frame) and texture memory: `texturefree`,
  `texturelargest` (bytes free in the 256 KB of texels, and the largest
  free block), `palettefree`, `palettelargest` (the same for the 64 KB of
  palettes), `compactions`, `compactedbytes` (automatic compactions so far,
  see [04-memory.md](04-memory.md#431-texture-memory-fragmentation-and-compaction))

**Not available** (✗): `newShader`, `validateShader`,
`newMesh`, `newParticleSystem`,
`newVideo`, `newArrayImage`, `newCubeImage`, `newVolumeImage`, `stencil`,
`setDepthMode`, `setMeshCullMode`, `setFrontFaceWinding`,
`captureScreenshot`.

* `setShader()` and `setStencilTest()` without arguments are accepted,
  because they mean "none". `getShader()` returns nil.

### Canvas

`love.graphics.newCanvas([width, height])` makes a picture you can draw into
with any `love.graphics` function and then draw like an image. Typical uses:
render at a low resolution and scale up, draw something expensive once (a
tile map) and then copy it, or build a minimap.

```lua
local c = love.graphics.newCanvas(128, 96)
c:renderTo(function()                       -- or love.graphics.setCanvas(c) ... setCanvas()
    love.graphics.clear(0.1, 0.1, 0.2, 1)
    love.graphics.circle("fill", 40, 40, 10)
end)
love.graphics.draw(c, 0, 0, 0, 2, 2)        -- shown at twice the size
```

* **✓** `newCanvas(w, h)` (default: the screen size), `setCanvas(canvas)`,
  `setCanvas({canvas})`, `setCanvas()`, `getCanvas()`, `Canvas:renderTo(f, ...)`
  (restores the previous canvas, also after an error), `clear` (to
  transparent black unless a colour is given; respects the scissor),
  drawing a canvas to the screen, into another canvas, with a Quad, in a
  SpriteBatch. Transform, scissor, colour, alpha, `print`, shapes, images:
  everything that draws, draws into a canvas.
* **✓** `getWidth`, `getHeight`, `getDimensions`, `getFormat` (`"normal"`),
  `getFilter` (`"nearest"`), `release`, `typeOf`, and the love-nds extra
  `Canvas:getPixel(x, y)` (r, g, b, a in 0..1).
* **How it works.** The 3D engine can only draw to the screen, so the CPU
  draws into a bitmap in RAM with an integer software rasteriser (the same
  rules as the 3D engine: pixel centres, colour modulation, alpha blending).
  At the end of every frame in which a canvas changed, it is copied to
  texture memory, and the 3D engine draws it from there. The result: a canvas
  drawn into is ready to be drawn in the same frame, and it keeps its content
  from frame to frame. It costs CPU time in proportion to the pixels drawn
  into it (a few cycles to a few tens per pixel) and one copy of the changed
  rows per frame: draw into big canvases only when something changed.
* **Limits.**
  * All canvases together have to fit **128 KB** of texture memory: a
    256×192 canvas takes 96 KB, a 128×96 one 24 KB. `newCanvas` raises an
    error when there is no room. Sizes go up to 1024 and up to 24 canvases.
  * Each pixel has 5 bits per colour and **one bit of alpha**: drawing a
    half-transparent colour onto a transparent canvas gives either nothing
    or a solid pixel. Partly transparent pixels only blend over opaque ones.
  * No `newImageData`, multisampling, formats, mipmaps, wrap modes other than
    clamp, or multiple render targets (`setCanvas({a, b})` is an error).
  * Canvases and dual-screen mode both need VRAM banks C and D, so they
    exclude each other.
  * A canvas still set at the end of the frame is reset to the screen (with
    a warning).
  * Drawing into a canvas uses no hardware polygons: it is not counted
    against the 2048 polygons of a frame.

## love.keyboard

* **✓** `isDown` (invalid key names raise "Invalid key constant", as in
  LÖVE), `isScancodeDown`, `getKeyFromScancode`, `getScancodeFromKey`,
  `setKeyRepeat`, `hasKeyRepeat`, `hasScreenKeyboard` (false),
  `isModifierActive` (false)
* **~** `setTextInput`/`hasTextInput`: the flag is kept, but there is no
  text entry, so `textinput` is never called
* **Default key map:**

  | DS | LÖVE key |
  |---|---|
  | D-pad | `up` `down` `left` `right` |
  | A / B | `x` / `z` |
  | X / Y | `s` / `a` |
  | L / R | `q` / `w` |
  | START | `return` |
  | SELECT | `escape` |

  It can be changed with `t.nds.keymap = { a = "space", … }` in conf.lua
  or `love.nds.map(button, key)`. Scancodes have the same names as keys.

## love.mouse and love.touch

* **~** love.mouse is the stylus, as button 1. These work: `getPosition`,
  `getX`, `getY`, `isDown`, `setPosition`, `setX`, `setY` (until the next
  touch), `setVisible`/`isVisible` (flag only), `setGrabbed` (no-op),
  `isCursorSupported` (false)
* **✗** `setRelativeMode(true)`, `newCursor`, `setCursor`, `getCursor`,
  `getSystemCursor`
* **✓** love.touch: `getTouches`, `getPosition`, `getPressure` (1). One
  touch, with a light-userdata id
* Coordinates are bottom-screen pixels. Put the game on the touch screen
  (`t.nds.screen = "bottom"`) so that they match what is drawn

## love.event, love.timer

* **✓** event: `pump`, `poll`, `push` (up to 6 arguments; 64 queued
  events), `quit` (also `quit("restart")`), `clear`, `wait`
* **✓** timer: `step`, `getDelta` (clamped to 0.25 s), `getTime`,
  `getFPS`, `getAverageDelta`
* **~** `timer.sleep` waits whole frames (1/60 s steps)

## love.math

* **✓** `random`, `randomNormal`, `setRandomSeed`, `getRandomSeed`,
  `setRandomState`, `getRandomState`, `newRandomGenerator` (the same
  algorithm and default seed as LÖVE, so seeded integer sequences match),
  `noise` (1–3 D), `colorFromBytes`, `colorToBytes`, `gammaToLinear`,
  `linearToGamma`, `isConvex`, `triangulate`
* **✗** `noise` with 4 arguments, `newBezierCurve`, `newTransform`,
  `compress`, `decompress`

### SpriteBatch

`newSpriteBatch(image [, maxsprites])` works and is the fast way to draw many
sprites: the batch is built in C, so `love.graphics.draw(batch)` costs a few
integer multiplications per sprite and no Lua at all (one `draw` call per
sprite costs a Lua call, argument parsing and matrix set-up each time).

* **✓** `add([quad,] x, y, r, sx, sy, ox, oy, kx, ky)` (returns the id),
  `set(id, [quad,] ...)`, `clear`, `flush` (no-op), `setColor`/`getColor`
  (applies to sprites added afterwards; `setColor()` resets it),
  `getCount`, `getBufferSize`/`setBufferSize`, `getTexture`/`setTexture`,
  `setDrawRange`, `release`
* **✓** the buffer grows by itself when `maxsprites` is exceeded (as in
  LÖVE), up to 8192 sprites
* **✓** drawn in order, later sprites on top; per-sprite colour and alpha
  multiply the current colour
* **~** `set` accepts the id of a sprite already added, or the next one
* **✗** array textures (`addLayer`, `setLayer`), `attachAttribute`,
  Transform objects

## love.filesystem

Saving in short:

```lua
-- conf.lua: t.identity = "mygame"
love.filesystem.write("save.txt", "level=3")          -- /love/data/mygame/save.txt
local data = love.filesystem.read("save.txt")         -- nil if there is no save yet
local ok, err = love.filesystem.write("x.txt", "...") -- false, message without an SD card
```

In melonDS, saving needs an emulated SD card
([Getting started](getting-started.md#saving-in-melonds-sd-card)).

* **✓** `read`, `lines`, `load`, `getInfo`, `exists`, `isFile`,
  `isDirectory`, `getSize`, `getDirectoryItems` (sorted), `newFile` (read
  mode), `getRequirePath`, `setRequirePath`, `setIdentity`, `getIdentity`,
  `isFused` (true)
* **✓** `require` searches the game files with LÖVE's path (`?.lua`,
  `?/init.lua`)
* **~** paths are relative to the game. `..` is rejected, as in LÖVE
* **✓** `write`, `append`, `remove`, `createDirectory`, `getSaveDirectory`
  and File objects in `"w"`/`"a"` mode save to the SD card (or flashcart):
  `/love/data/<identity>/`. The identity is `t.identity` from `conf.lua`,
  else `t.window.title`, else `lovends`. Missing folders are created. Reads
  (`read`, `getInfo`, `lines`, `getDirectoryItems`, ...) look in the save
  folder first, then in the game files, as in LÖVE. Without an SD card, the
  write functions return `false, message`.
* **~** `mount`/`unmount` return false; the save/source directory queries
  return fixed values
* **✗** `newFileData`; writing FileData (only strings can be written); `remove` only works inside the save folder, never on game files

## love.system, love.window

* **✓** system: `getOS` (`"NDS"`), `getProcessorCount` (1),
  `getPowerInfo`, `setClipboardText`/`getClipboardText` (local to the
  game), `openURL` (false), `vibrate` (no-op), `hasBackgroundMusic`
* **✓** window: `getMode` (256×192), `setMode`/`updateMode` (same size
  only, otherwise an error), `setTitle`/`getTitle`,
  `setVSync`/`getVSync` (1 = 60 fps, 2 = 30 fps), `getDPIScale`,
  `getDisplayName`, `getDisplayCount`, `getDisplayOrientation`,
  `getDesktopDimensions`, `getFullscreen` (true), `getFullscreenModes`,
  `getSafeArea`, `hasFocus` (lid open), `toPixels`/`fromPixels`, plus the
  desktop no-ops (`minimize`, `requestAttention`, …)
* **✗** `showMessageBox`, `close`, `getIcon`

## love.nds (DS extension)

| Function | |
|---|---|
| `isDown(button, …)` | physical buttons: `a b x y l r start select up down left right touch lid` |
| `map(button, key)`, `getKey(button)` | change and query the key map (`""` unmaps) |
| `setMainScreen("top" \| "bottom")`, `getMainScreen()` | which LCD shows love.graphics (single-screen mode) |
| `setDualScreen(on)`, `isDualScreen()` | draw on both screens, see below. Off by default |
| `setDualInterval(n)`, `getDualInterval()`, `redrawBottom()` | how often the bottom screen is drawn in dual-screen mode, see below |
| `getDrawScreen()` | 0 (top) or 1 (bottom): the screen being drawn, inside `love.draw` / `love.draw_screen_1` |
| `getMemory()` | Lua heap used, peak, cap (bytes). The cap is 2 MB, about 12 MB in DSi mode ([04-memory.md](04-memory.md#44-dsi-mode-16-mb)) |
| `getCPU()` | µs spent in the last frame's update + draw |
| `console(text)` | write to the bottom-screen console (ANSI cursor codes work) |
| `isDSi()` | running in DSi mode |
| `audioStats()` | table: `available`, `voices`, `music` (state), `underruns`, `starved`, `samplesPlayed`, `ringFree` |
| `camera` | the DSi cameras: a table of functions, see [love.nds.camera](#lovendscamera-dsi-cameras) |
| `getMicLevel()` | 0..1: loudness of the last 1/60 s of microphone input while a RecordingDevice records (RMS, a full-scale sine is 1); 0 otherwise. See [08-audio.md](08-audio.md#88-recording) |
| `setProfiler(on [, console [, sampling]])` | start/stop the profiler. It measures, it changes nothing. With `console` (default true) it writes a report to the console screen every second; `sampling` adds the Lua instruction sampling (slows the game); see below |
| `isProfiling()`, `setProfilerSampling(on)`, `isProfilerSampling()` | profiler state |
| `getProfile()`, `getProfileText()` | the last 60-frame report as a table (microseconds; `nil` until one is ready) or as text |
| `setSleepOnLid(bool)` | whether closing the lid sleeps (default true; libnds `enableSleep`/`disableSleep`) |

### Dual-screen mode

By default the bottom screen is the text console (`love.nds.console`, error
messages, the profiler) and `love.draw` fills the screen chosen with
`setMainScreen`. Switch dual-screen mode on and both screens show
`love.graphics` output:

```lua
function love.conf(t)
    t.nds.dualscreen = true             -- or love.nds.setDualScreen(true) at run time
end

function love.draw()          -- the top screen
end

function love.draw_screen_1() -- the bottom (touch) screen; stylus coordinates match it
end
```

The DS has one 3D engine and it can only feed one screen at a time, so the
two screens take turns: one frame draws the top screen, the next draws the
bottom one. Each screen is redrawn at 30 fps (at 60 Hz), `love.update` still
runs every frame, and both screens always show a picture. How it works: the
3D engine shows the frame it just drew live on its own screen and also
captures it to VRAM (display capture); the sub engine shows the capture of
the previous frame on the other screen. The capture costs about 96 KB of VRAM
(banks C and D, which nothing else uses) and one 96 KB DMA copy per frame
inside vblank.

* **Choosing the rates.** The 3D engine makes 60 frames a second and every
  frame goes to one screen, so the two screens share them.
  `love.nds.setDualInterval(n)` says how many frames make one cycle: the
  bottom screen is drawn once per cycle, the top screen in all the others.
  `2` (default) alternates: 30 fps each. `3`: top 40 fps, bottom 20. `4`: top
  45, bottom 15. `0`: the bottom screen is drawn only when you call
  `love.nds.redrawBottom()` (on a touch, a score change, ...), so the top
  screen runs at a full 60 fps. A screen that is not redrawn keeps its
  picture. `t.nds.dualinterval = n` in `conf.lua` sets it at start-up.
* `love.draw_screen_1` is optional (the bottom screen stays empty without it).
  One function can draw both screens by checking `love.nds.getDrawScreen()`.
* The console is gone while it is on: `love.nds.console` text is dropped.
  The profiler draws its report on the bottom screen instead (top screen if
  the interval is 0), including the number of frames per second each screen
  really gets. Switching it off again brings the console back
  (cleared). Error messages switch it off by themselves.
* `setMainScreen` is remembered and applies again when it is switched off.
* Each screen only changes every second frame, so game code that animates in
  `love.draw` must use `dt` from `love.update`, not count draw calls.

### love.nds.camera (DSi cameras)

A love-nds extension: LÖVE has no camera API. The DSi's two cameras work in
DSi mode only, so a game that needs them is built DSi-only (`"dsi_only":
true` in `lovends.json`, [getting-started.md](getting-started.md)).

| Function | |
|---|---|
| `camera.isAvailable()` | true in DSi mode |
| `camera.open([which])` | `"outer"` (default, facing away) or `"inner"` (facing the player). Returns a 256×192 Canvas that shows the live picture, or `nil` and a message |
| `camera.select(which)` | switch cameras while open; returns true on success |
| `camera.stop()`, `camera.start()` | freeze / resume the picture. While stopped the canvas is the game's: draw on it with `setCanvas` |
| `camera.isOpen()`, `camera.isRunning()`, `camera.getCamera()` | state; `getCamera()` is `"inner"`, `"outer"` or nil |
| `camera.getCanvas()` | the canvas from `open` (nil when closed) |
| `camera.getFrameCount()` | frames received since `open` |
| `camera.close()` | power the camera off. The canvas stays a normal canvas |

```lua
local cam = love.nds.camera
local photo = assert(cam.open("inner"))   -- a Canvas
function love.keypressed(k) if k == "x" then cam.stop() end end   -- A: take the photo
function love.draw() love.graphics.draw(photo) end
```

* Each new frame (the camera delivers about 15–30 per second) is copied
  into the canvas before the frame is shown; `love.graphics.draw(canvas)`
  costs what drawing any canvas costs.
* The canvas takes 96 KB of the 128 KB canvas memory
  ([04-memory.md](04-memory.md#43-vram-656-kb)), so `open` fails with the
  usual "Out of canvas memory" error if larger canvases exist, and
  dual-screen mode can't be used with it. Draw on the touch screen with
  `love.nds.setMainScreen("bottom")` instead.
* There is no way to read the pixels from Lua yet (love.image is not
  available), so photos cannot be saved to a file.
* How it works: libnds' camera driver (`cameraInit`/`cameraSelect` through
  the ARM7, which runs `installCameraFIFO` in DSi mode) and
  `cameraStartTransfer` with NDMA channel 1 into a main-RAM buffer; a finished
  frame is copied into the canvas with the alpha bit set. The host test
  build has a simulated camera (colour bars and a moving square;
  `LNDS_HOST_CAMERA=none` makes it unavailable).
* Example: `examples/camera-draw` (take a photo, draw on it).

### Profiler

Turn it on with `t.nds = { profiler = true }` in `conf.lua`, with
`love.nds.setProfiler(true)`, or on the DS by holding **L + R and pressing
SELECT** (again to turn it off). **L + R + START** writes the last report to
`profile.txt` in the save folder (needs an SD card). While L and R are held,
SELECT, START and Y do not send key events to the game, so these hotkeys
never quit or restart it. The console screen
shows, once a second, averaged over 60 frames (worst frame in brackets):

* `frame`: time between frame starts (16.7 ms is 60 fps, 33.3 ms is 30 fps)
  and `slow`, the number of frames that missed their vblank
* `upd`, `draw`, `sub`: time in `love.update`, in `love.draw`, and handing
  the geometry to the 3D hardware (`love.graphics.present`)
* `idle`: waiting for vblank. Little or none left means the game is at its limit
* polygons (of 2048), vertices (of 6144), draw calls, calls dropped
* Lua heap used and cap
* **api**: the `love.graphics`, `love.math` (`m.`), `love.audio` (`a.`) and
  `love.filesystem` (`f.`) functions that took the most time, with the time
  per frame and the calls per frame. This is where the `draw` time goes. A
  function that calls another (a Text object drawn through `print`) is
  counted in both. The functions are wrapped while the profiler is on, which
  costs a few microseconds per call; code that saved a function in a local
  variable before the profiler was switched on is not seen

Lua sampling is a separate switch, because it slows the game down a lot (Lua
5.4 runs every instruction through a check while a hook is installed, about
twice as slow): `love.nds.setProfiler(true, true, true)`, `t.nds = {
profiler = "lua" }`, or **L + R + Y** while the profiler is on. It adds the
Lua functions that run the most instructions (by VM instruction count, not
time: time inside C functions is in the api list).

While it is on it owns the console screen: `love.nds.console` text is
overwritten at the next report. The report is written a few lines per frame,
in the idle time before vblank (writing it in one go cost about 4 ms and made
one frame a second slow).

`getProfile()` returns the last report as a table (microseconds per frame:
`frame`, `update`, `draw`, `submit`, `idle` with `avg` and `max`, `polygons`,
`vertices`, `draws`, `dropped`, `luaUsed`, `luaPeak`, `slowFrames`, `api` and,
with sampling, `hot`). `getProfileText()` returns the same as text.

### Performance notes

What costs time on the DS, from the profiler and the code (see
[06](06-build-and-roadmap.md)):

* Every call from Lua into a C function costs far more than the work in it
  for small functions. Draw sprites with a SpriteBatch, not one `draw` per
  sprite, whenever a lot of them move together.
* Lua numbers are 32-bit floats and the ARM9 has no FPU: every `+ - * /` on
  a float is a library call (tens of cycles). Integer arithmetic (`//`,
  `%`, `+`, `*` on integers) is plain instructions. Keep per-frame maths in
  integers where you can (tile coordinates, counters, fixed-point
  positions), and avoid `math.sin`/`cos`/`sqrt` per object per frame.
* `love.math.random` is integer-only; `love.math.noise` and `randomNormal`
  are float and expensive.
* Creating tables, closures and strings every frame costs allocation and
  garbage collection time: reuse tables.

## love.audio and Source

Design, formats and limits: [08-audio.md](08-audio.md).

* **✓** `newSource(file [, "static" | "stream"])`, `newSource(soundData)`,
  `play`, `stop`, `pause`, `setVolume`/`getVolume` (master),
  `getActiveSourceCount`, `getRecordingDevices`
* **✓** RecordingDevice (the microphone, DS and DSi mode): `start(samplecount,
  samplerate, bitdepth, channels)` (mono, 8 or 16 bit, 4000–32768 Hz;
  `false` otherwise), `stop`, `getData`, `getSampleCount`, `getSampleRate`,
  `getBitDepth`, `getChannelCount`, `isRecording`, `getName`.
  [08-audio.md](08-audio.md#88-recording)
* **✓** Source: `play`, `pause`, `stop`, `rewind`, `seek`, `tell`, `clone`,
  `release`, `isPlaying`, `isPaused`, `isStopped`, `setVolume`/`getVolume`,
  `setPitch`/`getPitch`, `setPan`/`getPan` (a DS extension), `setLooping`/
  `isLooping`, `getType`, `getChannelCount`, `getDuration`,
  `setPosition`/`getPosition` (accepted, no effect)
* **~** `newSource` finds `<name>.wv`, `<name>.wav`, then `<name>`, because
  lovends converts audio at packaging time. 14 effects play at once (the
  oldest is replaced); only one `"stream"` Source plays at a time;
  streamed sources can only `seek(0)`
* **✗** Source effects, filters, 3D attenuation/cones/velocity, `queue`;
  `love.audio` `newQueueableSource`, effects, listener position/orientation,
  doppler, distance models, `getSourceCount`
* `love.nds.audioStats()` reports the driver: `underruns` above 0 means the
  decoder could not keep up, `starved` above 0 means the card was read too
  slowly

## love.sound and SoundData

* **✓** `newSoundData(samples [, rate = 44100, bits = 16, channels = 1])`,
  `newSoundData(file)` (WAV files: lovends writes `<name>.wav` for other
  formats, and that is found too)
* **✓** SoundData: `getSampleCount`, `getSampleRate`, `getBitDepth`,
  `getChannelCount`, `getDuration`, `getSize`, `getSample(i [, channel])`,
  `setSample(i [, channel], value)` (−1..1, 0-based index), `getString`,
  `clone`, `release`; `typeOf("Data")`
* **~** Mono only (`channels` other than 1 raises an error); 8 or 16 bit.
  The samples live in the userdata, so they count against the Lua heap.
* **✗** `newDecoder`, `Decoder`, `SoundData:getPointer`/`getFFIPointer`

## Modules not available

* `love.data`, `love.font`, `love.image`, `love.physics`, `love.thread` and
  `love.video` raise an error naming the function.
* `love.joystick` reports no joysticks: `getJoysticks()` returns `{}` and
  `getJoystickCount()` returns 0.
* `t.modules.x = false` in conf.lua removes optional modules, as in LÖVE.

## Lua

The runtime is Lua 5.4 with `LUA_32BITS`: 32-bit integers and 32-bit
floats, which is what the CPU can afford. LÖVE code is written for LuaJIT
(5.1), so:

* **Shims:** `unpack`, `loadstring`, `table.getn`, `table.maxn`,
  `math.pow`, `math.mod`, `math.atan2`, `math.log10`, `math.ldexp`,
  `math.frexp`, `math.cosh`/`sinh`/`tanh`, `string.gfind`,
  `setfenv`/`getfenv` (functions), and LuaJIT's `bit` library (exact
  32-bit wrap-around).
* **Printing like LuaJIT:** `tostring(10/2)` is `"5"`, not `"5.0"`, and
  `string.format("%d", 3.7)` gives `"3"` instead of an error (two small
  Lua patches, `runtime/source/lua/LOVE-NDS-PATCHES.md`).
* **Numbers:** single precision, about 7 significant digits. Integers are
  exact up to ±2³¹. `love.timer.getTime()` counts from boot, so it stays
  precise for hours.
* **Not available:** `ffi`, `jit`, C modules, and the implicit `arg` table
  of Lua 5.1 vararg functions (use `...`).
* **5.4 differences that can matter:**
  * `/` always gives a float.
  * `math.floor` and `//` give integers.
  * Integer overflow wraps at 32 bits.
  * `setfenv`/`getfenv` only accept functions and stack levels.
