# Getting started

This guide takes you from a fresh download to a ROM running in melonDS or
on a DS. For the full list of functions, see the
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
[Contributing](contributing.md#rebuilding-the-runtime).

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

## Next steps

* [Tutorial: your first game](tutorial.md)
* [Examples](examples.md)
* [Troubleshooting](troubleshooting.md)
