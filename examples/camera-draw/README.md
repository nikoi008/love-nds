# Camera draw (DSi only)

Take a photo with the DSi camera, then draw on it with the stylus.

* Camera view: the live picture fills the touch screen. Tap it or press A
  to take the photo; L and R pick the inner and the outer camera.
* Drawing: the stylus draws; X changes the colour, Y the brush size, L turns
  the eraser on and off (it removes whole strokes), SELECT clears the
  drawing, B goes back to the camera.
* The top screen shows the controls.

It uses `love.nds.camera`, a love-nds extension (see
[docs/05-api.md](../../docs/05-api.md#lovendscamera-dsi-cameras)). The
cameras only work in DSi mode, so `lovends.json` makes this a DSi-only ROM:
on a DS or a DS-mode flashcart it shows the "This game needs DSi mode"
screen. Start it from the SD card of a DSi or 3DS (TWiLight Menu++ with DSi
mode on).
