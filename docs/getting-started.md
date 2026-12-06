# Getting started

This guide takes you from a fresh download to a ROM running in melonDS or
on a DS. For the full list of functions, see the
[API reference](05-api.md).

## 1. Install the tools

Pick the path that matches your PC.

### A. Starting from scratch (no BlocksDS)

This is all you need to make games. A prebuilt runtime is included.

**Windows**

1. Install [Python 3](https://www.python.org/downloads/) and tick
   "Add python.exe to PATH" in the installer.
2. Download love-nds (Code → Download ZIP on GitHub, or `git clone`) and
   unzip it.
3. Double-click `install.bat`. It installs Pillow, offers to install ffmpeg
   (only needed for music and non-WAV sounds), and builds every example
   into `out\` using the prebuilt runtime
   `tools\lovends\runtime\love-nds.nds`.
4. Open one of the ROMs in `out\` with melonDS to check it works.

**Linux / macOS**

```sh
python3 -m pip install --user pillow
# optional, for music: install ffmpeg with your package manager
python3 tools/lovends/lovends.py build examples/hello -o out/hello.nds
```

### B. You already have BlocksDS

With BlocksDS you can also rebuild the runtime from its C source, for
example after changing `runtime/`. Games don't need it.

**Windows (BlocksDS in MSYS2)**

1. Install Python as in path A.
2. If MSYS2 is not in `C:\msys64`, set the `MSYS2_ROOT` environment
   variable to its folder first.
3. Double-click `install.bat`. It finds BlocksDS
   (`<MSYS2>\opt\wonderful\thirdparty\blocksds\core`), builds
   `runtime\runtime.nds` from source, then builds the examples with it.

**Linux, or an MSYS2 shell** (BlocksDS installed through Wonderful in
`/opt/wonderful`, the default; `runtime/env.sh` sets the paths)

```sh
bash runtime/build.sh        # builds runtime/runtime.nds
python3 tools/lovends/lovends.py build examples/hello -o out/hello.nds
```

`lovends.py` always uses the newer of `runtime/runtime.nds` and the prebuilt
`tools/lovends/runtime/love-nds.nds`, so your own build is picked up
automatically. More in [Contributing](contributing.md#rebuilding-the-runtime).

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
runtime ROM), `--strip-originals`, `--truecolor` and `--dsi-only` (a ROM
that uses the DSi's extra memory and refuses to start in DS mode, see
[04-memory.md](04-memory.md#44-dsi-mode-16-mb)). The packager prints a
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
* **TWiLight Menu++** on a DSi or 3DS (DS mode, or DSi mode for the extra
  memory; games built with `--dsi-only` need DSi mode).

Saves go to `/love/data/<game name>/` on the same SD card.

Running on real hardware has not been tested by the project yet. If you
try it, please report what works and what doesn't.

## Next steps

* [Tutorial: your first game](tutorial.md)
* [Examples](examples.md)
* [Troubleshooting](troubleshooting.md)
