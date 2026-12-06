# love-nds

**Write Nintendo DS games with the LÖVE 11 API.**

love-nds turns an ordinary LÖVE game folder (Lua code, PNG images, TrueType
fonts, WAV/OGG sounds) into a standalone `.nds` ROM that runs on a Nintendo
DS, a DSi, a 3DS (in DS mode) or an emulator such as melonDS. Lua 5.4 runs on
the DS itself; images, fonts and sounds are converted on your PC into formats
the DS hardware can use directly. You do not need a C compiler to make games.

<p>
<img src="docs/img/host/primitives_179.png" width="384" alt="The primitives example">
<img src="docs/img/host/sprites_179.png" width="384" alt="The sprites example">
</p>

## Features

* **The LÖVE 11 API you already know**: `love.load`, `love.update`,
  `love.draw`, `love.graphics`, `love.keyboard`, `love.mouse`, `love.touch`,
  `love.audio`, `love.filesystem`, `love.timer`, `love.math` and more. The
  same `main.lua` usually runs in desktop LÖVE too.
* **Graphics** on the DS 3D engine: shapes, images, quads, sprite sheets,
  TrueType and image fonts, `printf`, transforms, scissor, translucency.
* **SpriteBatch** built in C: thousands of sprites in one draw call.
* **Canvas**: draw into an off-screen picture and reuse it (low-resolution
  rendering, cached tile maps, minimaps).
* **Both screens**: `love.draw()` on the top screen and
  `love.draw_screen_1()` on the touch screen, with adjustable frame rates.
* **Audio**: sound effects on the DS sound hardware and streamed music
  decoded on the second CPU. WAV, OGG, MP3 and FLAC are converted for you.
* **Saving** to the SD card with `love.filesystem.write`, in
  `/love/data/<game name>/`.
* **Input**: the DS buttons arrive as keyboard keys (and can be remapped),
  the stylus as the mouse and as touches.
* **An on-device profiler** (hold L + R and press SELECT) that shows where
  each frame's time goes.
* **Clear errors**: LÖVE functions the DS can't support raise a "not
  supported on love-nds" error instead of failing silently, and errors are
  shown on screen with a traceback.

## Requirements

To build games:

* **Python 3.8 or newer** with **Pillow 9.1 or newer** (with FreeType).
* **ffmpeg**, only if your game has music or OGG/MP3/FLAC sounds
  (WAV sound effects work without it).
* Windows, Linux or macOS.

To play the ROMs: [melonDS](https://melonds.kuribo64.net/) (recommended),
or a DS/DSi/3DS that can run homebrew (a flashcart, or TWiLight Menu++ on a
DSi/3DS).

To rebuild the runtime itself (only if you change the C code in
`runtime/`): [BlocksDS](https://blocksds.skylyrac.net/docs/setup/). A
prebuilt runtime is included, so most people never need it.

## Quick start

**Windows**

1. Install [Python 3](https://www.python.org/downloads/) and tick
   "Add python.exe to PATH" in the installer.
2. Double-click **`install.bat`**. It installs Pillow, offers to install
   ffmpeg, rebuilds the runtime if BlocksDS is installed (otherwise it uses
   the prebuilt one) and builds every example into `out\`.
3. Drag your game folder onto **`build.bat`**. You get `out\<game>.nds`,
   which opens in melonDS straight away if melonDS is found (on `PATH`, in
   your Downloads folder, or in the `MELONDS` environment variable).

**Linux / macOS**

```sh
python3 -m pip install --user pillow
python3 tools/lovends/lovends.py build examples/breakout -o out/breakout.nds
```

Then open `out/breakout.nds` in melonDS.

The full walkthrough, including how to set up an SD card in melonDS for
saving and how to run ROMs on real hardware, is in
[docs/getting-started.md](docs/getting-started.md).

## Your first game

A love-nds game is an ordinary LÖVE 11 folder:

```
mygame/
  main.lua        love.load / love.update / love.draw, as usual
  conf.lua        optional: title, which screen, key map, dual screen ...
  *.png ...       images: PNG, JPEG, BMP, GIF, WebP, TGA
  *.ttf ...       fonts: TrueType / OpenType
  *.wav *.ogg ... sounds and music
  lovends.json    optional: ROM title, icon, font sizes, files to leave out
```

```lua
-- main.lua
local x = 128

function love.update(dt)
    if love.keyboard.isDown("left")  then x = x - 100 * dt end
    if love.keyboard.isDown("right") then x = x + 100 * dt end
end

function love.draw()
    love.graphics.print("Hello, DS!", 90, 40)
    love.graphics.circle("fill", x, 110, 12)
end
```

Build it with `build.bat mygame` (or `lovends.py build mygame`) and run it.

Things to know about the DS:

* Each screen is **256×192** pixels. The stylus acts as mouse button 1 and
  as a touch, in bottom-screen coordinates.
* The buttons arrive as keyboard keys:

  | DS | LÖVE key | | DS | LÖVE key |
  |---|---|---|---|---|
  | D-pad | `up` `down` `left` `right` | | L / R | `q` / `w` |
  | A / B | `x` / `z` | | START | `return` |
  | X / Y | `s` / `a` | | SELECT | `escape` |

* DS settings go in `conf.lua` under `t.nds` (desktop LÖVE ignores them):

  ```lua
  function love.conf(t)
      t.window.title = "My Game"       -- also the save folder name
      if t.nds then
          t.nds.screen = "bottom"       -- draw on the touch screen
          t.nds.keymap = { a = "space" }
      end
  end
  ```

* The hardware is small, so keep an eye on the limits: 2048 polygons per
  frame (a sprite is one), 256 KB of texture memory, about 2 MB of Lua heap,
  and a 67 MHz CPU without floating point. The profiler (L + R + SELECT)
  tells you when you are near them.

## Examples

Every example builds with `build.bat` (all of them when run without
arguments). [docs/examples.md](docs/examples.md) describes each one and its
controls.

| Folder | What it shows |
|---|---|
| [`games/levelforge`](games/levelforge) | **Pixel Forge**: a platformer with a touch-screen level editor, saved levels, both screens, music |
| [`examples/breakout`](examples/breakout) | a small complete game played on the touch screen |
| [`examples/hello`](examples/hello) | the smallest program: drawing, input, `require`, error screen |
| [`examples/input`](examples/input) | buttons, key map, stylus events, screen swap |
| [`examples/primitives`](examples/primitives) | every shape, line joins, transforms, translucency |
| [`examples/sprites`](examples/sprites) | images, quads, sprite sheets, scissor, rotation |
| [`examples/text`](examples/text) | TrueType fonts, image fonts, `printf` alignment, Text objects |
| [`examples/spritebatch`](examples/spritebatch) | a tiled floor from one SpriteBatch, with the profiler on |
| [`examples/canvas`](examples/canvas) | a low-resolution canvas scaled up and a cached tile-map canvas |
| [`examples/dualscreen`](examples/dualscreen) | both screens drawn, with switchable refresh rates |
| [`examples/audio`](examples/audio) | sound effects, streamed music, pitch, volume, pan, pause |
| [`examples/save`](examples/save) | a launch and tap counter saved to the SD card |

## Documentation

**Using love-nds**

* [Getting started](docs/getting-started.md): install, build, run in
  melonDS and on hardware, SD card saves, the profiler, troubleshooting
* [API reference](docs/05-api.md): every supported function, `conf.lua`
  options, `love.nds`, and the differences from LÖVE
* [Examples guide](docs/examples.md)
* [Audio](docs/08-audio.md): formats, limits and how sound works
* [Packaging and `lovends.json`](docs/06-build-and-roadmap.md)

**How it works** (for contributors)

* [Feasibility](docs/01-feasibility.md): toolchain, Lua choice, measurements
* [Architecture](docs/02-architecture.md)
* [Graphics backend](docs/03-graphics.md)
* [Memory budget](docs/04-memory.md)
* [Asset formats](docs/07-formats.md)
* [Verification log](docs/verification.md)

## Repository layout

| Path | |
|---|---|
| `install.bat`, `build.bat` | one-click setup and game building (Windows) |
| `tools/lovends/` | the packager (Python + Pillow) and the prebuilt runtime ROM |
| `runtime/` | the DS runtime: C + Lua 5.4, built with BlocksDS (`runtime/build.sh`) |
| `runtime/host/` | a headless PC build of the same runtime, used by the tests |
| `examples/`, `games/` | example programs and the Pixel Forge game |
| `tests/` | API, audio and conversion tests |
| `tools/test.sh` | runs every test that needs no DS (gcc, libpng, Python) |
| `tools/verify.ps1` | Windows: real build, packaging and melonDS screenshots |
| `docs/` | user guides and design documents |

## Status

All examples and Pixel Forge have been run and tested in melonDS. Running on
real DS hardware has not been checked yet; reports are welcome.

## License

See [LICENSE](LICENSE). Bundled third-party code and fonts keep their own
licences, listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
