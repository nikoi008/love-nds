<p align="center">
<img src="docs/images/banner.png" width="1280" alt="love-nds: LÖVE 11 on the Nintendo DS">
</p>

# love-nds

**Write Nintendo DS games with the LÖVE 11 API.** love-nds turns a normal
LÖVE game folder into a `.nds` ROM that runs on a DS, DSi, 3DS or in melonDS.
You don't need a C compiler (unless you want to
[mix in C](docs/inline-c.md) for speed).

<p>
<img src="docs/img/host/primitives_179.png" width="384" alt="The primitives example">
<img src="docs/img/host/sprites_179.png" width="384" alt="The sprites example">
</p>

## Features

* The familiar LÖVE API: `love.graphics`, `love.audio`, `love.filesystem`,
  input, timers and more
* SpriteBatch, Canvas, and drawing on both screens
* Sound effects and streamed music
* Saving to the SD card
* An on-device profiler (L + R + SELECT)

## Requirements

* Python 3.8+ with Pillow
* ffmpeg (only for music)
* [melonDS](https://melonds.kuribo64.net/), or a DS/DSi/3DS that runs homebrew

## Quick start (Windows)

1. Install [Python 3](https://www.python.org/downloads/) and tick "Add
   python.exe to PATH".
2. Double-click `install.bat`. It sets everything up and builds the
   examples into `out\`.
3. Drag your game folder onto `build.bat`, then open `out\<game>.nds` in
   melonDS.

On Linux or macOS, run `python3 tools/lovends/lovends.py build mygame -o mygame.nds`.

## Documentation

| | |
|---|---|
| [Getting started](docs/getting-started.md) | install, build, run in melonDS and on hardware, SD card saves |
| [Tutorial: your first game](docs/tutorial.md) | write, build and run a small game step by step |
| [Examples](docs/examples.md) | what each example shows, including the Pixel Forge game |
| [API reference](docs/05-api.md) | every supported function, `conf.lua` options, `love.nds`, profiler |
| [Audio](docs/08-audio.md) | sound formats and limits |
| [Inline C](docs/inline-c.md) | write fast C functions inside your `.lua` files (needs BlocksDS) |
| [Packaging and `lovends.json`](docs/06-build-and-roadmap.md) | how game files are converted, ROM options |
| [Troubleshooting](docs/troubleshooting.md) | common errors and fixes |
| [Contributing](docs/contributing.md) | repository layout, rebuilding the runtime, tests, design docs |

## AI DISCLOSURE  

This project was basically all made by Claude as a fun idea that would've taken me too long to make otherwise. It works amazingly though and it is a nice tool if you want to make DS homebrew without learning C

## License

See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
