# Getting started

This guide takes you from a fresh download to your own game running in
melonDS or on a DS. For the full list of functions, see the
[API reference](05-api.md).

## 1. Install the tools

You need **Python 3.8+** with **Pillow** (with FreeType support, which the
normal Pillow wheels have). **ffmpeg** is optional: it is only needed for
music and for sounds that are not WAV.

**Windows:** install [Python](https://www.python.org/downloads/) with
"Add python.exe to PATH" ticked, then double-click `install.bat`. It:

1. installs Pillow if it is missing,
2. offers to install ffmpeg with winget,
3. rebuilds the runtime if BlocksDS is installed in `C:\msys64` (set
   `MSYS2_ROOT` for another location); otherwise it uses the prebuilt runtime
   in `tools\lovends\runtime\love-nds.nds`,
4. builds every example into `out\`.

**Linux / macOS:**

```sh
python3 -m pip install --user pillow
# optional, for music: install ffmpeg with your package manager
```

You only need BlocksDS if you change the C runtime in `runtime/`; see
[Rebuilding the runtime](#rebuilding-the-runtime) below.

## 2. Build a game

**Windows:** drag a game folder (one with a `main.lua`) onto `build.bat`,
or run it from a terminal:

```bat
build.bat examples\breakout
build.bat path\to\mygame another\game
build.bat                     :: builds everything in examples\ and games\
```

ROMs are written to `out\<folder name>.nds`. When you build a single game
and melonDS is found (the `MELONDS` environment variable, `PATH`, or a
`melonDS*` folder in Downloads), it starts with the new ROM.

**Any system:** call the packager directly:

```sh
python3 tools/lovends/lovends.py build mygame -o out/mygame.nds
```

Other packager commands:

| Command | What it does |
|---|---|
| `lovends.py build GAME [-o out.nds]` | package a game folder into a ROM |
| `lovends.py stage GAME OUT_DIR` | convert the files only (used by the PC test build) |
| `lovends.py info ROM.nds` | list the files and banner of a ROM |

`build` also takes `--title`, `--author`, `--icon`, `--runtime` (use another
runtime ROM), `--strip-originals` and `--truecolor`. The packager prints a
report of every converted image and font, with warnings for anything that
was approximated or does not fit.

### What the packager does with your files

| You put in | The ROM gets |
|---|---|
| `.lua`, text, JSON, other files | copied as they are |
| PNG, JPEG, BMP, GIF, WebP, TGA | converted to a DS texture (the original is kept too, so `love.filesystem.read` still works) |
| TTF, OTF | pre-rendered at every size your code uses in `newFont(file, size)` |
| WAV | sound effects, converted to mono DS-friendly WAV |
| OGG, MP3, FLAC, M4A, Opus | converted with ffmpeg: short sounds to WAV, music to WavPack |

Font sizes, the ROM title and icon, image options and files to leave out can
be set in an optional `lovends.json`; see
[06-build-and-roadmap.md](06-build-and-roadmap.md#lovendsjson-all-keys-optional).

## 3. Run it in melonDS

1. Download [melonDS](https://melonds.kuribo64.net/) and open the `.nds`
   file with **File → Open ROM** (or drag it onto the window).
2. The top screen shows your game. The bottom screen is the text console
   (or your game, if you use the touch screen or dual-screen mode). Click on
   the bottom screen to use the stylus.

### Saving in melonDS (SD card)

Games save to an SD card. melonDS emulates one for homebrew through DLDI:

1. Open **Config → Emu settings → DLDI**.
2. Tick **Enable DLDI (for homebrew)**.
3. Choose an **SD card image** file (melonDS creates it if it does not
   exist), and optionally tick **Sync SD to folder** and pick a folder on
   your PC. With sync on, the files your game writes appear in that folder,
   for example `<folder>/love/data/save-example/save.txt`.
4. Restart the game.

Without an SD card, `love.filesystem.write` returns `false` and an error
message instead of crashing, so a game can keep running without saving.

## 4. Run it on a DS, DSi or 3DS

love-nds ROMs are ordinary homebrew. Copy the `.nds` file to your SD card and
start it from:

* a **DS flashcart** (R4-style cards and similar). The card's menu patches
  the ROM for SD access (DLDI) on start-up.
* **TWiLight Menu++** on a DSi or 3DS (DS mode).

Saves go to `/love/data/<game name>/` on the same SD card.

Running on real hardware has not been tested by the project yet. If you
try it, please report what works and what doesn't.

## 5. Your own game

Start from an empty folder with a `main.lua`, or copy one of the
[examples](examples.md). Useful first settings in `conf.lua`:

```lua
function love.conf(t)
    t.window.title = "My Game"        -- ROM title and save folder name
    if t.nds then                     -- desktop LÖVE has no t.nds
        t.nds.screen = "bottom"       -- play on the touch screen
        -- t.nds.dualscreen = true    -- or use both screens
        -- t.nds.profiler = true      -- show the profiler from the start
    end
end
```

Every `t.nds` option is listed in the
[API reference](05-api.md#conflua-options).

Tips for the DS:

* Draw many sprites with a **SpriteBatch** instead of one `draw` each.
* Keep per-frame maths in integers where you can: the CPU has no floating
  point unit, so every float operation is a library call.
* Reuse tables instead of creating new ones every frame.
* Fonts are pre-rendered: use sizes written as numbers in `newFont`, or list
  the sizes in `lovends.json`.

### Testing on the PC

Because love-nds follows the LÖVE 11 API, most games also run in desktop LÖVE
11.5 with a 256×192 window, which is the fastest way to iterate. Check
`t.nds` and `love.nds` before using them (`if love.nds then ... end`) so the
same code runs in both.

## 6. Find out where the time goes: the profiler

On the DS (or in melonDS), hold **L + R and press SELECT** to switch the
profiler on or off. Once a second, it shows on the console screen:

* the frame time and how many frames missed 60 fps,
* the time spent in `love.update`, `love.draw` and sending graphics to the
  hardware, and the idle time left,
* polygons and vertices used (of 2048 and 6144), draw calls, Lua memory,
* the `love.*` functions that took the most time.

More controls while it is on:

* **L + R + Y**: also count which Lua functions run the most instructions
  (this slows the game down).
* **L + R + START**: write the last report to `profile.txt` in the game's
  save folder (needs an SD card).

You can also turn it on with `t.nds.profiler = true` in `conf.lua` or
`love.nds.setProfiler(true)`. See the
[API reference](05-api.md#profiler) for details.

## 7. Troubleshooting

* **"not supported on love-nds"**: the function exists in LÖVE but not on
  the DS. The [API reference](05-api.md) lists the alternatives.
* **An error screen with a traceback**: a Lua error in your game, the same
  as LÖVE's blue screen. Press START to restart.
* **Text looks blurry or the wrong size**: the font size used at run time
  was not packaged. Write sizes as numbers in `newFont`, or add them to
  `"fonts"` in `lovends.json`.
* **"texture memory" warnings from the packager**: all images together use
  more than 256 KB of texture memory. Use smaller or fewer-colour images.
* **No music**: install ffmpeg and build again; music needs to be converted
  to WavPack.
* **Saving does not work in melonDS**: enable DLDI and an SD image (see
  above).

## Rebuilding the runtime

Only needed if you change the C code in `runtime/`.

1. Install [BlocksDS](https://blocksds.skylyrac.net/docs/setup/) (on
   Windows through MSYS2 and Wonderful, into `C:\msys64`).
2. Run `install.bat`, or from an MSYS2 shell: `bash runtime/build.sh`.
3. The result is `runtime/runtime.nds`. The packager uses whichever is newer:
   that file or the prebuilt `tools/lovends/runtime/love-nds.nds`. Copy it
   over the prebuilt one before you publish a release.

Tests that need no DS: `bash tools/test.sh` (gcc, libpng and Python). It
builds a PC version of the runtime and runs the API, audio and converter tests
and every example.
