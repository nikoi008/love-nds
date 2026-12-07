// SPDX-License-Identifier: Zlib
//
// love-nds: r3d hardware layer for the Nintendo DS (see gfx/r3d_hw.h).
//
// Coordinate convention (same as libnds gl2d): the projection is set up with
// glOrthof32 using *raw* f32 units and vertices are sent as raw v16
// integers, so one raw unit is one pixel and the origin is the top-left
// corner. Eye-space z in [-4096, 4096] is visible; a larger z is closer.

#include <nds.h>

#include "gfx/cv.h"
#include "gfx/cv_vram.h"
#include "gfx/r3d.h"
#include "gfx/r3d_hw.h"
#include "gfx/tvram.h"

// Map the 2D rectangle (x, y, w, h) of the screen to the full clip volume.
static void set_projection(int x, int y, int w, int h)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthof32(x, x + w, y + h, y, -4096, 4096);
    glMatrixMode(GL_MODELVIEW);
}

void r3d_hw_init(void)
{
    videoSetMode(MODE_0_3D);
    glInit();

    // 3D textures in A+B (256 KB), palettes in E (64 KB). C and D stay free
    // for the sub screen (console / canvas / sprites).
    vramSetBankA(VRAM_A_TEXTURE);
    vramSetBankB(VRAM_B_TEXTURE);
    vramSetBankE(VRAM_E_TEX_PALETTE);
    // A, B and E are managed by the runtime (see "texture memory" below),
    // and banks C and D belong to canvases (texture slot 2) once one is
    // created: libnds' own texture allocator must never use any of them.
    cv_vram_reset();
    glLockVRAMBank(VRAM_A);
    glLockVRAMBank(VRAM_B);
    glLockVRAMBank(VRAM_C);
    glLockVRAMBank(VRAM_D);
    glLockVRAMBank(VRAM_E);

    glEnable(GL_TEXTURE_2D | GL_BLEND);
    glDisable(GL_ANTIALIAS | GL_OUTLINE | GL_FOG);

    glClearColor(0, 0, 0, 31);
    glClearPolyID(63);
    glClearDepth(GL_MAX_DEPTH);
    glViewport(0, 0, 255, 191);

    set_projection(0, 0, R3D_SCREEN_W, R3D_SCREEN_H);

    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // Untextured polygons need no texture bound.
    GFX_TEX_FORMAT = 0;
    GFX_PAL_FORMAT = 0;
}

// The DS 3D engine has no scissor test, but the geometry engine clips every
// polygon against the view volume. Pointing the viewport at the scissor
// rectangle and the projection at the same rectangle clips geometry to it
// exactly, in hardware. The viewport is applied when vertices are stored,
// so this can change between draws. Viewport y runs bottom-up.
void r3d_hw_scissor(int x, int y, int w, int h)
{
    if (r3d_cv_on)
    {
        cv_scissor(x, y, w, h);
        return;
    }
    if (w <= 0 || h <= 0)
        return;     // r3d skips all draws while the scissor is empty
    int x1 = x, x2 = x + w - 1;
    int y1 = (R3D_SCREEN_H - 1) - (y + h - 1), y2 = (R3D_SCREEN_H - 1) - y;
    glViewport((uint8_t)x1, (uint8_t)y1, (uint8_t)x2, (uint8_t)y2);
    set_projection(x, y, w, h);
}

// --- texture memory ------------------------------------------------------------
//
// libnds' GL texture allocator (glTexImage2D / glColorTable) is first-fit
// and never moves a texture, so after images of different sizes have been
// loaded and released, newImage could fail with plenty of free VRAM split
// into holes. The runtime owns texture memory instead (gfx/tvram.c): texels
// in banks A+B, palettes in bank E. When an allocation fails although the
// free space in total is enough, the live textures are slid down
// (compacted) and their GPU parameters updated, so texture names and Lua
// objects stay valid. libnds is told to keep out of these banks.

uint32_t r3d_hw_tex_param[CV_NAME_BASE];   // TEXIMAGE_PARAM per name; 0: none
uint16_t r3d_hw_tex_pal[CV_NAME_BASE];     // PLTT_BASE per name
static uint8_t tex_fmt[CV_NAME_BASE];      // 0: the name is free
static int next_name = 1;

// The banks in LCD mode, where the CPU can read and write them. A and B are
// next to each other there too, like texture slots 0 and 1.
#define LCD_TEX     ((uint8_t *)0x06800000)
#define LCD_PAL     ((uint8_t *)0x06880000)
#define BANK_SIZE   0x20000u

static int log2_size(int n)
{
    int l = 0;
    while ((1 << l) < n)
        l++;
    return l;
}

static unsigned pal_shift(int fmt)
{
    return fmt == R3D_FMT_PAL4 ? 3u : 4u;   // PLTT_BASE units: 8 or 16 bytes
}

// Copy lowest address first (safe for overlapping moves to a lower address),
// in 16-bit or 32-bit units: VRAM ignores 8-bit writes. Kept as a plain loop
// on purpose: GCC must not turn it into memcpy, which may copy backwards.
__attribute__((optimize("no-tree-loop-distribute-patterns")))
static void vram_copy(uint8_t *dst, const uint8_t *src, unsigned bytes)
{
    if ((((uintptr_t)dst | (uintptr_t)src | bytes) & 3u) == 0)
    {
        uint32_t *d = (uint32_t *)(void *)dst;
        const uint32_t *s = (const uint32_t *)(const void *)src;
        unsigned n = bytes >> 2;
        while (n >= 4)
        {
            uint32_t a = s[0], b = s[1], c = s[2], e = s[3];
            d[0] = a; d[1] = b; d[2] = c; d[3] = e;
            d += 4;
            s += 4;
            n -= 4;
        }
        while (n--)
            *d++ = *s++;
    }
    else
    {
        uint16_t *d = (uint16_t *)(void *)dst;
        const uint16_t *s = (const uint16_t *)(const void *)src;
        for (unsigned n = bytes >> 1; n; n--)
            *d++ = *s++;
    }
}

// Map the banks under [off, off + bytes) of a pool to the CPU. The 3D engine
// reads zeros from them meanwhile, so keep it short. `saved` gets the old
// bank settings for unmap_banks.
static void map_banks(int pool, unsigned off, unsigned bytes, uint8_t saved[2])
{
    saved[0] = VRAM_A_CR;
    saved[1] = VRAM_B_CR;
    if (pool == TVRAM_PAL)
    {
        saved[0] = VRAM_E_CR;
        vramSetBankE(VRAM_E_LCD);
        return;
    }
    if (off < BANK_SIZE)
        vramSetBankA(VRAM_A_LCD);
    if (off + bytes > BANK_SIZE)
        vramSetBankB(VRAM_B_LCD);
}

static void unmap_banks(int pool, const uint8_t saved[2])
{
    if (pool == TVRAM_PAL)
    {
        VRAM_E_CR = saved[0];
        return;
    }
    VRAM_A_CR = saved[0];
    VRAM_B_CR = saved[1];
}

static void on_move(int pool, int name, unsigned from, unsigned to, unsigned bytes,
                    void *user)
{
    (void)user;
    uint8_t *base = pool == TVRAM_PAL ? LCD_PAL : LCD_TEX;
    vram_copy(base + to, base + from, bytes);
    if (pool == TVRAM_PAL)
        r3d_hw_tex_pal[name] = (uint16_t)(to >> pal_shift(tex_fmt[name]));
    else
        r3d_hw_tex_param[name] = (r3d_hw_tex_param[name] & ~0xFFFFu) | ((to >> 3) & 0xFFFFu);
}

static bool in_vblank_before_render(void)
{
    unsigned v = REG_VCOUNT;
    return v >= 192 && v <= 212;
}

// Slide the live blocks of a pool down. Only runs when an allocation would
// otherwise fail, so it may take a frame:
//
// * The copy starts at a vertical blank. The 3D engine renders a frame's
//   lines from about line 214 until line 191 of the next frame and reads
//   zeros from banks mapped to the CPU, so starting there keeps the copy
//   (a few milliseconds) mostly out of the rendering. The frame on screen
//   still shows the polygons sent before the compaction, at the old
//   addresses, until the game's next frame: moved textures can look wrong
//   for that one frame.
// * The banks stay mapped to the CPU until line 215 has passed. On the DS
//   that should only blank textures in the top few lines of that one frame.
//   melonDS 1.1 (threaded software renderer) keeps its own copy of texture
//   memory, updated from what changed, and showed stale texels at the new
//   addresses after a compaction; it copies everything again when it sees
//   the banks remapped at line 215.
static void compact(int pool)
{
    if (!in_vblank_before_render())
        swiWaitForVBlank();             // returns at the start of line 192
    uint8_t saved[2];
    map_banks(pool, 0, pool == TVRAM_PAL ? TVRAM_PAL_SIZE : TVRAM_TEX_SIZE, saved);
    tvram_compact(pool, on_move, NULL);
    while (!in_vblank_before_render())
        swiWaitForVBlank();
    while (REG_VCOUNT <= 215)
        ;
    unmap_banks(pool, saved);
}

static int alloc_vram(int pool, int name, unsigned bytes, unsigned align)
{
    int off = tvram_alloc(pool, name, bytes, align);
    if (off < 0 && tvram_compaction_helps(pool, bytes, align))
    {
        compact(pool);
        off = tvram_alloc(pool, name, bytes, align);
    }
    return off;
}

static void upload(int pool, unsigned off, const void *src, unsigned bytes)
{
    // The data may still be in the data cache; the copy reads RAM.
    DC_FlushRange(src, bytes);
    uint8_t saved[2];
    map_banks(pool, off, bytes, saved);
    vram_copy((pool == TVRAM_PAL ? LCD_PAL : LCD_TEX) + off, src, bytes);
    unmap_banks(pool, saved);
}

int r3d_hw_tex_create(r3d_fmt_t fmt, int w, int h, const void *texels,
                      const uint16_t *pal, int npal, unsigned flags)
{
    if (texels == NULL || w < 8 || h < 8 || w > 1024 || h > 1024)
        return 0;
    if (npal > 256)
        npal = 256;
    if (pal == NULL)
        npal = 0;

    // A free name, searching on from the last one handed out.
    int name = 0;
    for (int i = 0; i < CV_NAME_BASE - 1; i++)
    {
        int n = next_name + i;
        if (n >= CV_NAME_BASE)
            n -= CV_NAME_BASE - 1;
        if (tex_fmt[n] == 0)
        {
            name = n;
            break;
        }
    }
    if (name == 0)
        return 0;

    unsigned bytes = (unsigned)w * (unsigned)h * (unsigned)r3d_fmt_bpp(fmt) / 8u;
    int toff = alloc_vram(TVRAM_TEX, name, bytes, 8);
    if (toff < 0)
        return 0;
    int poff = -1;
    if (npal > 0)
    {
        poff = alloc_vram(TVRAM_PAL, name, (unsigned)npal * 2u, 1u << pal_shift(fmt));
        if (poff < 0)
        {
            tvram_free(TVRAM_TEX, name);
            return 0;
        }
    }

    upload(TVRAM_TEX, (unsigned)toff, texels, bytes);
    if (poff >= 0)
        upload(TVRAM_PAL, (unsigned)poff, pal, (unsigned)npal * 2u);

    uint32_t param = ((unsigned)toff >> 3) |
                     ((uint32_t)(log2_size(w) - 3) << 20) |
                     ((uint32_t)(log2_size(h) - 3) << 23) |
                     ((uint32_t)fmt << 26) | TEXGEN_TEXCOORD;
    if ((flags & R3D_TEX_COLOR0) && (fmt == R3D_FMT_PAL4 || fmt == R3D_FMT_PAL16 ||
                                     fmt == R3D_FMT_PAL256))
        param |= GL_TEXTURE_COLOR0_TRANSPARENT;
    if (flags & R3D_TEX_REPEAT_S) param |= GL_TEXTURE_WRAP_S;
    if (flags & R3D_TEX_REPEAT_T) param |= GL_TEXTURE_WRAP_T;
    if (flags & R3D_TEX_MIRROR_S) param |= GL_TEXTURE_FLIP_S;
    if (flags & R3D_TEX_MIRROR_T) param |= GL_TEXTURE_FLIP_T;

    tex_fmt[name] = (uint8_t)fmt;
    r3d_hw_tex_param[name] = param;
    r3d_hw_tex_pal[name] = poff >= 0 ? (uint16_t)((unsigned)poff >> pal_shift(fmt)) : 0;
    next_name = name + 1 < CV_NAME_BASE ? name + 1 : 1;

    cv_tex_add(name, fmt, w, h, texels, pal, npal, flags);  // a copy for drawing into canvases
    return name;
}

void r3d_hw_tex_delete(int name)
{
    if (name <= 0 || name >= CV_NAME_BASE || tex_fmt[name] == 0)
        return;
    cv_tex_remove(name);
    tvram_free(TVRAM_TEX, name);
    tvram_free(TVRAM_PAL, name);
    tex_fmt[name] = 0;
    r3d_hw_tex_param[name] = 0;
    r3d_hw_tex_pal[name] = 0;
}

void r3d_hw_tex_reset(void)
{
    cv_tex_reset();
    tvram_reset();
    for (int i = 0; i < CV_NAME_BASE; i++)
    {
        tex_fmt[i] = 0;
        r3d_hw_tex_param[i] = 0;
        r3d_hw_tex_pal[i] = 0;
    }
    next_name = 1;
}
