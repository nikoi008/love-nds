// SPDX-License-Identifier: Zlib
//
// love-nds: DTEX parsing (portable).

#include <string.h>

#include "gfx/dtex.h"

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static bool pow2_size(unsigned s)
{
    return s >= 8 && s <= 1024 && (s & (s - 1)) == 0;
}

const char *lnds_dtex_parse(const uint8_t *data, size_t size, lnds_dtex_t *out)
{
    if (size < 24 || memcmp(data, "DTEX", 4) != 0)
        return "not a DTEX texture";
    if (data[4] != 1)
        return "unsupported DTEX version (repackage the game with this lovends)";
    unsigned fmt = data[5];
    if (!(fmt == R3D_FMT_A3I5 || fmt == R3D_FMT_PAL4 || fmt == R3D_FMT_PAL16 ||
          fmt == R3D_FMT_PAL256 || fmt == R3D_FMT_A5I3 || fmt == R3D_FMT_DIRECT))
        return "unknown DTEX texture format";
    out->fmt = (r3d_fmt_t)fmt;
    out->color0_transparent = (data[6] & 1) != 0;
    out->tex_w = rd16(data + 8);
    out->tex_h = rd16(data + 10);
    out->img_w = rd16(data + 12);
    out->img_h = rd16(data + 14);
    out->pal_count = rd16(data + 16);
    out->texel_bytes = rd32(data + 20);
    if (!pow2_size(out->tex_w) || !pow2_size(out->tex_h) ||
        out->img_w == 0 || out->img_h == 0 ||
        out->img_w > out->tex_w || out->img_h > out->tex_h)
        return "invalid DTEX dimensions";
    uint32_t expect = (uint32_t)out->tex_w * out->tex_h * (uint32_t)r3d_fmt_bpp(out->fmt) / 8u;
    if (out->texel_bytes != expect)
        return "DTEX texel size does not match its dimensions";
    if (out->pal_count > r3d_fmt_palette_size(out->fmt) ||
        (out->fmt != R3D_FMT_DIRECT && out->pal_count == 0))
        return "invalid DTEX palette size";
    size_t off = 24 + 2u * out->pal_count;
    off = (off + 3u) & ~(size_t)3u;
    if (off + out->texel_bytes > size)
        return "truncated DTEX file";
    out->pal = (const uint16_t *)(const void *)(data + 24);
    out->texels = data + off;
    return NULL;
}

bool lnds_dtex_upload(const lnds_dtex_t *d, r3d_texture_t *tex, unsigned flags)
{
    if (d->color0_transparent)
        flags |= R3D_TEX_COLOR0;
    return r3d_texture_create(tex, d->fmt, d->tex_w, d->tex_h, d->img_w, d->img_h,
                              d->texels, d->pal, d->pal_count, flags);
}

uint16_t lnds_dtex_pixel(const lnds_dtex_t *d, int x, int y)
{
    size_t i = (size_t)y * d->tex_w + (size_t)x;
    unsigned idx;
    switch (d->fmt)
    {
        case R3D_FMT_DIRECT:
        {
            uint16_t v = rd16(d->texels + 2 * i);
            return (v & 0x8000) ? v : 0;
        }
        case R3D_FMT_PAL4:
            idx = (d->texels[i >> 2] >> ((i & 3) * 2)) & 3;
            break;
        case R3D_FMT_PAL16:
            idx = (d->texels[i >> 1] >> ((i & 1) * 4)) & 15;
            break;
        case R3D_FMT_A3I5:
            idx = d->texels[i] & 31;
            if ((d->texels[i] >> 5) == 0)
                return 0;
            break;
        case R3D_FMT_A5I3:
            idx = d->texels[i] & 7;
            if ((d->texels[i] >> 3) == 0)
                return 0;
            break;
        default:
            idx = d->texels[i];
            break;
    }
    if (idx >= d->pal_count || (idx == 0 && d->color0_transparent))
        return 0;
    return (uint16_t)(0x8000 | (d->pal[idx] & 0x7FFF));
}
