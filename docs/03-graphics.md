# 3. Graphics backend

## 3.1 Choosing the hardware path

| Path | Strengths | Weaknesses | Verdict |
|---|---|---|---|
| **3D engine as a 2D renderer (orthographic, as libnds gl2d)** | Arbitrary rotate/scale per draw; vertex colour tint (setColor); 32 alpha levels; paletted textures; hardware clipping; no per-pixel CPU cost | One screen at 60 fps; 2048 polygons / 6144 vertices per frame; power-of-two textures in VRAM A–D | **Used for love.graphics** |
| OAM sprites | Free compositing, 128 per screen | Fixed sizes, 32 affine matrices, awkward for immediate mode | Later: sub-screen and SpriteBatch-like retained use |
| Tiled BG | Huge maps at no CPU cost | Retained mode; doesn't fit `draw()` | Later extension (`love.nds.tilemap`) |
| Bitmap BG + software rasteriser | Any shape | Every pixel costs CPU | Not used for the main screen |

`love.graphics` drives the geometry engine directly with FIFO commands.
The hardware rasterises, blends, modulates by colour and orders the
pixels. The CPU only builds vertices in 16.16 fixed point, so drawing
needs no floating point, apart from converting Lua arguments.

## 3.2 Mapping LÖVE operations

| LÖVE | DS implementation |
|---|---|
| `clear(r,g,b)` | Sets the rear-plane colour register when nothing has been drawn yet this frame (free). After draws, an opaque full-screen quad covers them, which matches LÖVE's semantics |
| `setColor(r,g,b,a)` | Vertex colour (RGB555) and polygon alpha (5 bits). Alpha 0 skips the draw |
| `rectangle` | One quad. `"line"` is a closed polyline. Rounded corners (`rx, ry, segments`) are an arc per corner, as in LÖVE |
| `circle`, `ellipse`, `arc` | Fans and rings. Segment count is LÖVE's `sqrt(r·20)` from the on-screen radius, minimum 8, automatic maximum 48 (explicit maximum 64). Arc types `pie`, `open`, `closed` |
| `line`, `polygon("line")` | **Thin** lines (≤ 1 px on screen) are degenerate triangles, which the DS draws as exact 1-pixel line segments (as gl2d does). **Thick** lines are one quad per segment, with `miter` (limited to 4× the half width, then bevel-like), `bevel` (two filler triangles per joint) or `none` joins |
| `polygon("fill")` | Triangle fan from vertex 0. Correct for convex shapes and shapes star-shaped around vertex 0, as LÖVE's own fill |
| `points` | Screen-space squares of `pointSize`. Per-point colours are supported |
| `draw(image, [quad,] x, y, r, sx, sy, ox, oy, kx, ky)` | One textured quad. The local transform is LÖVE's `setTransformation`, computed on the CPU |
| `print`, `printf` | One textured quad per glyph from the font atlas, batched into one draw call per colour run (at most 128 glyphs per call). Layout follows LÖVE 11 (§3.5) |
| `push`/`pop`/`translate`/`rotate`/`scale`/`shear`/`origin` | CPU-side 2×3 matrix stack in 16.16 fixed point, depth 31 (LÖVE: 64). `push("all")` also saves colour, line state, blend mode, scissor and font |
| `setScissor` | **In hardware.** The viewport and the projection are both pointed at the scissor rectangle, so the geometry engine clips every polygon to it exactly, whatever the transform. This works per draw call |
| `setBlendMode` | `alpha`: hardware. `replace`: alpha forced to 1. `add`: drawn as alpha, with a one-time warning. Others raise an error |
| `setWireframe` | Hardware wireframe (polygon alpha 0) |
| Draw order | Each draw call gets a depth one step closer than the previous one, so later draws are on top. This also holds between opaque and translucent draws, although the DS renders all opaque polygons first |
| `newCanvas`, `setCanvas` | A software canvas, §3.8 |
| shaders, meshes, stencils | Raise "not supported" (§3.6) |

### Translucency rules

* The DS does not blend a translucent pixel over a translucent pixel with
  the same polygon ID. r3d gives each draw call a new ID (1–62, then the
  sequence repeats).
* So a translucent draw blends over everything drawn before it, but the
  overlapping parts of one draw call are not blended twice. A translucent
  rectangle outline therefore has no darker corners, which is better than
  LÖVE's behaviour.
* Inside one draw call the first polygon wins where opaque polygons
  overlap. Within text this only matters where glyph bitmaps overlap, for
  example in italic fonts.

## 3.3 Textures and VRAM

All images are converted at packaging time to DTEX textures
([07-formats.md](07-formats.md)). The format is chosen per image:

| Content | Format | bpp |
|---|---|---|
| ≤ 3 colours + transparency, or ≤ 4 opaque | PAL4 | 2 |
| ≤ 15 + transparency, or ≤ 16 opaque | PAL16 | 4 |
| ≤ 255 + transparency, or ≤ 256 opaque (more: quantised, or DIRECT with `--truecolor`) | PAL256 | 8 |
| Smooth alpha, ≤ 8 colours | A5I3 | 8 |
| Smooth alpha, more colours (≤ 32 after quantising) | A3I5 | 8 |

* Images are padded to power-of-two textures, from 8 to 1024 texels per
  side. `getWidth()` returns the original size, and texture coordinates
  address the image area.
* Textures live in VRAM banks A and B (256 KB) and palettes in bank E
  (64 KB), allocated by libnds.
* `getStats().texturememory` counts texels plus palette bytes. lovends
  prints each image's cost and warns when a project's images add up to
  more than 256 KB.
* Sampling is always nearest. `setFilter("linear")` is stored but warns
  once.
* `setWrap("repeat" | "mirroredrepeat")` uses the hardware repeat and flip
  bits. It needs an image that fills its power-of-two texture.

## 3.4 Per-frame limits

| Resource | Limit | When exceeded |
|---|---|---|
| Polygons | 2048 | the whole draw call is dropped and counted in `getStats().dropped` |
| Vertices | 5632 of the hardware's 6144 | same; 512 vertices are kept as a margin for polygons the screen edges clip into more vertices |
| Draw calls | 4095 (one depth step each) | same |
| Matrix stack | 31 pushes | `push` raises an error |
| Points per `line`/`polygon`/`points` call | 512 | error |
| Text per `print` call | 2048 characters, 256 lines | error |

What the budget buys:

* A quad is 1 polygon and 4 vertices, so about 1400 sprites per frame fit.
* A screen full of 12 px text is about 500 glyphs.
* A circle is 4 to 24 polygons.

## 3.5 Text

* Fonts are DFNT atlases rendered on the PC: one white A5I3 texture per
  font and size, tinted with the vertex colour.
* The 12 px default font (DejaVu Sans, Vera-compatible metrics: height 14,
  ascent 12, descent 3) is built into the runtime. It costs 16 KB of VRAM
  once it is used.
* Other sizes and TrueType/OpenType files are rendered by lovends. It
  finds them as literal arguments in the code (`newFont(16)`,
  `newFont("a.ttf", 20)`) and in `lovends.json`. A size that was not
  packaged falls back to the nearest one, with a warning.
* Characters: ASCII, plus every non-ASCII character that appears in the
  game's Lua strings and text files (comments excluded), plus U+FFFD as
  the fallback for missing characters.
* `newImageFont` reads glyph boundaries from the top row of the image at
  load time, using the colour of the top-left pixel as the separator, as
  LÖVE's ImageRasterizer does. Separator pixels are made transparent.
* Layout follows LÖVE 11's `Font::generateVertices` and `Font::getWrap`:
  * `\n` breaks lines and `\r` is ignored.
  * `\t` is four spaces wide.
  * Wrapping breaks after the last space, which stays on the line but does
    not count towards its width.
  * A single character wider than the limit is dropped.
  * Alignment can be `left`, `center`, `right` or `justify`.
  * Coloured text (`{color, string, ...}`) is supported.
  * There is no kerning.

## 3.6 Not supported, and why

| Feature | Reason |
|---|---|
| Shaders | Fixed-function hardware |
| Stencil, depth modes, meshes, 3D textures, mipmaps | No hardware support, or not useful at 256×192 |
| Blend modes other than alpha | The 3D engine only alpha-blends (the 2D layers could add, for the whole screen) |
| Linear filtering | The hardware samples nearest only |

## 3.7 Second screen

| Role | Status |
|---|---|
| Bottom-screen console (default) | done: `print()`, `love.nds.console()`, error screen |
| Game on the touch screen | done: `t.nds.screen = "bottom"` or `love.nds.setMainScreen("bottom")` swaps the LCDs, so stylus coordinates match what is drawn |
| Both screens as 3D screens | done: dual-screen mode (`love.draw_screen_1`), see docs/05-api.md |
| Screen off | planned |

## 3.8 Canvas

Display capture cannot give an in-frame Canvas: the 3D engine renders a frame
after the geometry is swapped at vblank, so a texture it has just drawn would
only exist a frame later (and the screen would flash the canvas contents). A
canvas is therefore drawn by the CPU.

* **Drawing.** While a canvas is the target, the renderer's hardware calls
  (`r3d_hw_*`) are forwarded to `gfx/cv.arm.c`, which rasterises into an
  RGB555 + 1-bit-alpha bitmap in RAM: flat and textured polygons, the six
  texture formats, colour modulation, alpha blending, scissor, thin lines.
  All geometry (shapes, sprites, glyphs, SpriteBatch) comes from the same code
  as for the screen, so nothing else changes. Fixed point only; built in ARM
  mode.
* **Texture copy.** The 3D engine reads textures all through the frame it is
  displaying and the CPU cannot write a bank mapped as texture memory, so the
  canvas bitmaps live in texture slot 2, backed by VRAM banks C and D taking
  turns (one mapped as the slot, the other as LCD memory). At the end of a
  frame (`love.graphics.present`) changed rows are DMA-copied into the LCD
  bank, in the idle time before vblank; right after the vblank the banks swap
  (`cv_vram_swap`, called by `lnds_plat_wait_vblank`). A bank is brought up to
  date the next time it is the back bank, so a canvas changed once is
  copied twice.
* **Texture parameters.** A canvas is a direct-colour texture (format 7)
  at slot 2 (offset 0x40000), set by writing TEXIMAGE_PARAM directly
  (`cv_vram_bind`).
* **Banks.** The sub-screen console moved to bank H (`lnds_plat_console_init`)
  so that C and D are free; libnds is told to leave C and D out of texture
  allocation (`glLockVRAMBank`).
* **Host test build.** The same rasteriser runs on the host; the host model of
  the 3D engine samples the bitmap directly. The guard areas around each bitmap
  catch writes outside it (checked with 216,000 random operations).
