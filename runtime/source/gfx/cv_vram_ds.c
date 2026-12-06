// SPDX-License-Identifier: Zlib
//
// love-nds: canvas texture memory on the Nintendo DS (see gfx/cv_vram.h).
//
// Texture slot 2 is backed by VRAM bank C or D. One is mapped as the slot
// (the 3D engine reads it), the other as LCD memory (the CPU writes it); they
// swap right after a vblank. Neither bank is used by anything else: the
// sub-screen console is in bank H, regular textures are in A and B.

#include <nds.h>

#include "gfx/cv.h"
#include "gfx/cv_vram.h"

#define MAX_CANVAS      (CV_MAX_TEX - CV_NAME_BASE)
#define SLOT2_BASE      0x40000u            // slot 2 in the 512 KB texture address space
#define DMA_CHANNEL     2

#define LCD_BANK_C      0x06840000u
#define LCD_BANK_D      0x06860000u

static uint32_t tex_param[MAX_CANVAS];      // TEXIMAGE_PARAM of each canvas texture
static bool inited;
static int front;                           // bank mapped as the slot: 0 = C, 1 = D
static bool pending;                        // the back bank was written since the last swap

static void init(void)
{
    if (inited)
        return;
    vramSetBankC(VRAM_C_TEXTURE_SLOT2);     // front
    vramSetBankD(VRAM_D_LCD);               // back
    front = 0;
    pending = false;
    inited = true;
}

static int log2_size(int n)
{
    int l = 0;
    while ((1 << l) < n)
        l++;
    return l;
}

void cv_vram_register(int name, int tex_w, int tex_h, int off, uint16_t *px)
{
    (void)px;
    if (name < CV_NAME_BASE || name >= CV_MAX_TEX)
        return;
    init();
    // Direct colour (format 7), clamped, texture coordinates as given.
    tex_param[name - CV_NAME_BASE] = (((SLOT2_BASE + (unsigned)off) >> 3) & 0xFFFFu) |
                                     ((uint32_t)(log2_size(tex_w) - 3) << 20) |
                                     ((uint32_t)(log2_size(tex_h) - 3) << 23) |
                                     (7u << 26) | TEXGEN_TEXCOORD;
}

void cv_vram_unregister(int name)
{
    if (name >= CV_NAME_BASE && name < CV_MAX_TEX)
        tex_param[name - CV_NAME_BASE] = 0;
}

void cv_vram_bind(int name)
{
    if (name >= CV_NAME_BASE && name < CV_MAX_TEX)
    {
        // libnds remembers which texture it bound last and skips a repeated
        // glBindTexture. Writing the register directly behind its back would
        // leave the canvas bound when libnds is next asked for the texture it
        // thinks is still active (text drawn after a canvas showed canvas
        // pieces). Binding "no texture" first resets what it remembers.
        glBindTexture(0, 0);
        GFX_TEX_FORMAT = tex_param[name - CV_NAME_BASE];
    }
}

int cv_vram_back(void)
{
    return front ^ 1;
}

void cv_vram_upload(int off, const uint16_t *px, int stride, int y0, int y1)
{
    if (y1 < y0)
        return;
    init();
    size_t row = (size_t)stride * 2;
    const uint8_t *src = (const uint8_t *)px + (size_t)y0 * row;
    size_t bytes = (size_t)(y1 - y0 + 1) * row;
    uint8_t *dst = (uint8_t *)(front == 0 ? LCD_BANK_D : LCD_BANK_C) + (size_t)off + (size_t)y0 * row;

    DC_FlushRange(src, bytes);              // the CPU wrote the bitmap through the data cache
    while (dmaBusy(DMA_CHANNEL))
        ;
    dmaCopyWordsAsynch(DMA_CHANNEL, src, dst, bytes);
    pending = true;
}

void cv_vram_swap(void)
{
    if (!inited || !pending)
        return;
    while (dmaBusy(DMA_CHANNEL))
        ;
    // Unmap the old front first, so that no moment has both banks in the slot.
    if (front == 0)
    {
        vramSetBankC(VRAM_C_LCD);
        vramSetBankD(VRAM_D_TEXTURE_SLOT2);
    }
    else
    {
        vramSetBankD(VRAM_D_LCD);
        vramSetBankC(VRAM_C_TEXTURE_SLOT2);
    }
    front ^= 1;
    pending = false;
}

void cv_vram_reset(void)
{
    cv_vram_alloc_reset();
    for (int i = 0; i < MAX_CANVAS; i++)
        tex_param[i] = 0;
    if (inited)
    {
        vramSetBankC(VRAM_C_LCD);
        vramSetBankD(VRAM_D_LCD);
    }
    inited = false;
    pending = false;
}
