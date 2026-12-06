# Troubleshooting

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
  [Getting started](getting-started.md#saving-in-melonds-sd-card)).
