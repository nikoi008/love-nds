# 7. Packaged asset formats

The packager (`tools/lovends`) converts assets on the PC into formats the
DS can use directly, so the runtime never decodes PNG, JPEG or TrueType.
All multi-byte values are little-endian. Both formats are versioned;
the runtime rejects unknown versions with an error that names the file.

## 7.1 File naming

Converted files sit next to their originals in NitroFS:

| Source | Converted | Used by |
|---|---|---|
| `gfx/hero.png` | `gfx/hero.png.dtex` | `love.graphics.newImage("gfx/hero.png")` |
| `fonts/pixel.ttf` at 16 px | `fonts/pixel.ttf@16.dfnt` | `newFont("fonts/pixel.ttf", 16)` |
| default font at 16 px | `.lovends/default@16.dfnt` | `newFont(16)` |

The runtime always has the default font at 12 px built in, as LÖVE has
Vera Sans 12. Other sizes are rendered by the packager. It finds them by
scanning the Lua sources for `newFont`/`setNewFont` calls with literal
sizes, and also takes them from `lovends.json`. A size that was not
rendered falls back to the nearest available size, with a one-time
warning.

The originals stay in the ROM by default, so `love.filesystem.read`
returns the real bytes. `--strip-originals` drops them to save ROM space.

## 7.2 DTEX: texture

```
offset size  field
0      4     magic "DTEX"
4      1     version = 1
5      1     format: hardware texture format (r3d_fmt_t)
               1 A3I5   8 bpp, palette index (5 bits) + alpha (3 bits)
               2 PAL4   2 bpp, 4-colour palette
               3 PAL16  4 bpp, 16-colour palette
               4 PAL256 8 bpp, 256-colour palette
               6 A5I3   8 bpp, palette index (3 bits) + alpha (5 bits)
               7 DIRECT 16 bpp RGB555, bit 15 = opaque
6      1     flags: bit 0 = palette index 0 is transparent (PAL4/16/256)
7      1     reserved (0)
8      2     tex_w   texture width, power of two, 8..1024
10     2     tex_h   texture height, power of two, 8..1024
12     2     img_w   image width (the image is the top-left region)
14     2     img_h   image height
16     2     pal_count  palette entries (0 for DIRECT)
18     2     reserved (0)
20     4     texel_bytes = tex_w * tex_h * bpp / 8
24     2*pal_count  palette, RGB555
...          padding to a multiple of 4
...          texel_bytes of texels in hardware layout: row-major; for
             sub-byte formats the leftmost texel is in the lowest bits
```

**Format choice (automatic):**

| Image content | Format |
|---|---|
| Opaque or 1-bit alpha, ≤ 4 colours (3 + transparent) | PAL4 |
| Opaque or 1-bit alpha, ≤ 16 colours (15 + transparent) | PAL16 |
| Opaque or 1-bit alpha, ≤ 256 colours (255 + transparent) | PAL256 |
| Opaque or 1-bit alpha, more colours | quantised to PAL256, or DIRECT with `--truecolor` |
| Smooth alpha, ≤ 8 colours | A5I3 (32 alpha levels) |
| Smooth alpha, more colours | A3I5 (8 alpha levels, ≤ 32 colours, quantised if needed) |

Colours are counted after reduction to RGB555. Pixels with alpha < 128
count as transparent for 1-bit images.

**VRAM cost.** `tex_w * tex_h * bpp / 8 + 2 * pal_count` bytes, out of
256 KB of texture memory and 64 KB of palette memory. A 100×60 image is
padded to 128×64, which is 8 KB in PAL256 and 4 KB in PAL16.

## 7.3 DFNT: bitmap font

```
offset size  field
0      4     magic "DFNT"
4      1     version = 1
5      1     flags: bit 0 = antialiased
6      2     glyph_count
8      2     height    LÖVE Font:getHeight() (line advance at lineHeight 1)
10     2     ascent    pixels above the baseline
12     2     descent   pixels below the baseline (positive)
14     2     size      nominal pixel size
16     4     glyph_offset  (= 24)
20     4     atlas_offset  start of the embedded DTEX
24     16*glyph_count  glyphs, sorted by codepoint:
               u32 codepoint
               u16 x, y        top-left of the bitmap in the atlas
               u8  w, h        bitmap size (0 for spaces)
               i8  ox, oy      bitmap offset from the pen: ox to the
                               right, oy down from the top of the line
               i16 advance     pen advance in pixels
               u16 reserved
atlas_offset  DTEX           the glyph atlas: white glyphs in A5I3 for
                             antialiased fonts, PAL4 with transparent
                             index 0 otherwise
```

Text is drawn as one textured quad per glyph, all in one draw call. The
vertex colour (`setColor`) tints the white glyphs.

**Image fonts** (`newImageFont`) need no special format. The PNG is
packaged as a normal DTEX, and the runtime finds the glyphs at load time
by scanning for LÖVE's separator colour (the colour of the top-left
pixel), as LÖVE does.
