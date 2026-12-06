# Microphone example

Records from the DS microphone with LÖVE's `RecordingDevice` and plays the
recording back from a `SoundData`.

* The bar shows `love.nds.getMicLevel()`, the loudness of the last 1/60 s
  (a love-nds extension, handy for blowing or shouting games).
* Hold A to record (up to 5 seconds), B plays it back, X at double speed,
  Y at half speed. The waveform of the recording is drawn in the middle.
* Works in DS mode (12-bit microphone) and DSi mode (16-bit).

In melonDS, pick the microphone input in the emulator's settings (an
external microphone, white noise, or a WAV file). White noise and WAV input
are only fed while the "Mic" hotkey is held. See
[docs/08-audio.md](../../docs/08-audio.md#88-recording).
