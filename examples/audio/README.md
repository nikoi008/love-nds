# Audio example

Sound effects (`sfx/*.wav`, played by the DS sound hardware) and a streamed
music track (`music/theme.wv`, WavPack decoded on the ARM7).

* The buttons play effects with different pitch, volume and pan, and
  start, pause, seek and stop the music.
* The bottom screen shows `love.nds.audioStats()`. `underruns` and
  `starved` should stay at 0.
* `make_assets.py` regenerates the placeholder sounds (needs ffmpeg for the
  `.wv`). The game is packaged as usual: `build.bat examples\audio`.

This example needs a runtime built with audio support (`install.bat`).
lovends warns if the runtime is older. See [docs/08-audio.md](../../docs/08-audio.md).
