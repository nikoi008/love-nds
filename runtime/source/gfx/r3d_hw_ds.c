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
    // Banks C and D belong to canvases (texture slot 2) once one is created:
    // libnds must never place a texture there.
    cv_vram_reset();
    glLockVRAMBank(VRAM_C);
    glLockVRAMBank(VRAM_D);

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
    glBindTexture(0, 0);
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

int r3d_hw_tex_create(r3d_fmt_t fmt, int w, int h, const void *texels,
                      const uint16_t *pal, int npal, unsigned flags)
{
    int name;
    if (!glGenTextures(1, &name))
        return 0;
    glBindTexture(0, name);

    // The data may still be in the data cache; the VRAM copy reads RAM.
    size_t bytes = (size_t)w * (size_t)h * (size_t)r3d_fmt_bpp(fmt) / 8;
    DC_FlushRange(texels, bytes);

    int param = TEXGEN_TEXCOORD;
    if ((flags & R3D_TEX_COLOR0) && (fmt == R3D_FMT_PAL4 || fmt == R3D_FMT_PAL16 ||
                                     fmt == R3D_FMT_PAL256))
        param |= GL_TEXTURE_COLOR0_TRANSPARENT;
    if (flags & R3D_TEX_REPEAT_S) param |= GL_TEXTURE_WRAP_S;
    if (flags & R3D_TEX_REPEAT_T) param |= GL_TEXTURE_WRAP_T;
    if (flags & R3D_TEX_MIRROR_S) param |= GL_TEXTURE_FLIP_S;
    if (flags & R3D_TEX_MIRROR_T) param |= GL_TEXTURE_FLIP_T;

    if (!glTexImageNtr2D((GL_TEXTURE_TYPE_ENUM)fmt, w, h, param, texels, NULL))
    {
        glDeleteTextures(1, &name);
        return 0;
    }
    if (npal > 0)
    {
        DC_FlushRange(pal, (size_t)npal * 2);
        if (!glColorTableNtr((size_t)npal, pal))
        {
            glDeleteTextures(1, &name);
            return 0;
        }
    }
    cv_tex_add(name, fmt, w, h, texels, pal, npal, flags);  // a copy for drawing into canvases
    return name;
}

void r3d_hw_tex_delete(int name)
{
    cv_tex_remove(name);
    glDeleteTextures(1, &name);
}

void r3d_hw_tex_reset(void)
{
    cv_tex_reset();
    glResetTextures();
}
