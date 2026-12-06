// SPDX-License-Identifier: Zlib
//
// love-nds: love.graphics fonts and text.
//
// Fonts are bitmap atlases rendered on the PC by lovends (DFNT files, see
// docs/07-formats.md); the DS never rasterises TrueType. The default font
// (DejaVu Sans 12 px, derived from Bitstream Vera Sans, LÖVE's default) is
// built into the runtime (prelude/font12.bin).
//
// Text is drawn as one textured quad per glyph, batched into one draw call
// per colour run (at most QBATCH glyphs each). Layout follows LÖVE 11's
// Font::generateVertices and Font::getWrap: '\n' breaks lines, '\r' is
// ignored, '\t' is four spaces wide, printf wraps at spaces and aligns
// left/center/right/justify. There is no kerning.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font12_bin.h"         // prelude/font12.bin, embedded by bin2c

#include "fs/fs.h"
#include "gfx/dtex.h"
#include "gfx/r3d.h"
#include "lnds/lgfx.h"

#define FONT_TNAME      "Font"
#define MAX_CPS         2048    // codepoints per print/printf call
#define MAX_LINES       256     // lines per print/printf call
#define MAX_SEGS        128     // colour runs per call (coloredtext)
#define QBATCH          128     // glyph quads per draw call
#define DEFAULT_SIZE    12
#define TAB_SPACES      4

typedef struct
{
    uint32_t cp;
    uint16_t x, y, w, h;        // bitmap rectangle in the atlas (texels)
    int8_t ox, oy;              // bitmap offset from the pen / line top
    int16_t advance;
} glyph_t;

typedef struct
{
    r3d_texture_t tex;
    glyph_t *glyphs;            // sorted by codepoint (malloc)
    int nglyphs;
    int16_t ascii[96];          // glyph index for U+0020..U+007F, -1 = none
    int fallback;               // glyph drawn for missing codepoints, -1 = none
    int height, ascent, descent;    // descent: pixels below the baseline (> 0)
    int size;
    uint32_t serial;            // unique per loaded font (text cache key)
    lua_Number line_height;
    bool image_font;
    bool released;
    uint8_t filter_min, filter_mag;
} font_t;

typedef struct
{
    int start, end;             // [start, end) in cps
    int width;
} line_t;

static const char *const filter_names[] = { "nearest", "linear", NULL };

static int live_fonts;
static int default_ref = LUA_NOREF;

// Layout scratch (one print/printf/getWrap call at a time).
static uint32_t cps[MAX_CPS];
static uint8_t cseg[MAX_CPS];
static lua_Number seg_color[MAX_SEGS][4];
static int ncps, nsegs;
static line_t lines[MAX_LINES];
static int nlines;
static r3d_gquad_t qbuf[QBATCH];
static uint32_t font_serial;    // last font serial handed out (never reset)

// Text cache. A plain string drawn with print/printf is usually drawn again
// next frame with the same font and arguments, so its laid-out glyph quads
// are kept: a hit skips the UTF-8 decoding, glyph lookups and layout and
// only transforms and submits the quads (exactly the draw calls a miss
// makes). 4-way set-associative (least recently used way replaced), the set
// chosen by the address of the Lua string's bytes (Lua interns short
// strings, so the same text drawn every frame has the same address); the
// key also holds a copy of the bytes, so a different string at a reused
// address is a miss, never a wrong hit. Fonts are matched by serial number,
// so a font that was collected can never match either. Colour runs
// (coloredtext tables) are not cached.
#define TC_WAYS         4
#define TC_SETS         16
#define TC_SLOTS        (TC_WAYS * TC_SETS)
#define TC_MAX_QUADS    512                 // longest text that is cached
#define TC_BUDGET       (16 * 1024)         // bytes of cached quads + text

typedef struct
{
    r3d_gquad_t *q;             // the quads, then the text's bytes (malloc)
    char *text;                 // the copy of the text (inside q's block)
    const char *sptr;           // the Lua string's bytes when it was cached
    size_t len;
    size_t bytes;               // size of the allocation
    uint32_t serial;            // font
    lua_Number line_height;     // font's line height then
    lua_Number limit;           // printf wrap limit (0 for print)
    int nq;
    uint32_t used;              // tc_tick at the last use (LRU)
    uint8_t kind;               // 1 print, 2 printf; 0 = slot empty
    uint8_t align;              // printf alignment
} tcache_t;

static tcache_t tcache[TC_SLOTS];
static size_t tc_bytes;
static uint32_t tc_tick;

int lnds_font_count(void)
{
    return live_fonts;
}

// --- glyph lookup --------------------------------------------------------------

static int glyph_index(const font_t *f, uint32_t cp)
{
    if (cp >= 32 && cp < 128)
        return f->ascii[cp - 32];
    int lo = 0, hi = f->nglyphs - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        uint32_t c = f->glyphs[mid].cp;
        if (c == cp)
            return mid;
        if (c < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static const glyph_t *find_glyph(const font_t *f, uint32_t cp)
{
    int i = glyph_index(f, cp);
    if (i < 0)
        i = f->fallback;
    return i < 0 ? NULL : &f->glyphs[i];
}

static int advance_of(const font_t *f, uint32_t cp)
{
    if (cp == '\t')
    {
        const glyph_t *s = find_glyph(f, ' ');
        return s ? TAB_SPACES * s->advance : 0;
    }
    if (cp == '\r' || cp == '\n')
        return 0;
    const glyph_t *g = find_glyph(f, cp);
    return g ? g->advance : 0;
}

static int line_advance(const font_t *f)
{
    // LÖVE: floorf(getHeight() * getLineHeight() + 0.5f)
    return (int)(f->height * f->line_height + (lua_Number)0.5);
}

static void finish_glyph_table(font_t *f)
{
    for (int i = 0; i < 96; i++)
        f->ascii[i] = -1;
    for (int i = 0; i < f->nglyphs; i++)
    {
        uint32_t cp = f->glyphs[i].cp;
        if (cp >= 32 && cp < 128)
            f->ascii[cp - 32] = (int16_t)i;
    }
    f->fallback = -1;
    int r = glyph_index(f, 0xFFFD);
    if (r < 0)
        r = glyph_index(f, '?');
    f->fallback = r;
}

// --- loading -------------------------------------------------------------------------

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

// Upload with one retry after a full garbage collection, so Images and
// Fonts that are unreachable but not yet collected give their VRAM back.
static bool upload_retry(lua_State *L, const lnds_dtex_t *d, r3d_texture_t *tex)
{
    if (lnds_dtex_upload(d, tex, 0))
        return true;
    lua_gc(L, LUA_GCCOLLECT, 0);
    return lnds_dtex_upload(d, tex, 0);
}

// Parse a DFNT held in memory (4-byte aligned) into f and upload its atlas.
// Returns NULL or an error message.
static const char *font_from_dfnt(lua_State *L, font_t *f, const uint8_t *data,
                                  size_t size)
{
    if (size < 24 || memcmp(data, "DFNT", 4) != 0)
        return "not a DFNT font";
    if (data[4] != 1)
        return "unsupported DFNT version (repackage the game with this lovends)";
    int n = rd16(data + 6);
    uint32_t goff = rd32(data + 16), aoff = rd32(data + 20);
    if (n == 0 || goff + 16u * (uint32_t)n > size || aoff >= size || (aoff & 3))
        return "corrupt DFNT font";

    lnds_dtex_t d;
    const char *err = lnds_dtex_parse(data + aoff, size - aoff, &d);
    if (err != NULL)
        return err;

    f->glyphs = malloc(sizeof(glyph_t) * (size_t)n);
    if (f->glyphs == NULL)
        return "out of memory";
    for (int i = 0; i < n; i++)
    {
        const uint8_t *g = data + goff + 16u * (uint32_t)i;
        glyph_t *o = &f->glyphs[i];
        o->cp = rd32(g);
        o->x = rd16(g + 4);
        o->y = rd16(g + 6);
        o->w = g[8];
        o->h = g[9];
        o->ox = (int8_t)g[10];
        o->oy = (int8_t)g[11];
        o->advance = (int16_t)rd16(g + 12);
        if ((i > 0 && o->cp <= f->glyphs[i - 1].cp) ||
            o->x + o->w > d.img_w || o->y + o->h > d.img_h)
        {
            free(f->glyphs);
            f->glyphs = NULL;
            return "corrupt DFNT glyph table";
        }
    }
    f->nglyphs = n;
    f->height = (int16_t)rd16(data + 8);
    f->ascent = (int16_t)rd16(data + 10);
    f->descent = (int16_t)rd16(data + 12);
    f->size = rd16(data + 14);
    f->line_height = 1;
    if (!upload_retry(L, &d, &f->tex))
    {
        free(f->glyphs);
        f->glyphs = NULL;
        return "out of texture memory";
    }
    finish_glyph_table(f);
    return NULL;
}

static font_t *new_font_udata(lua_State *L)
{
    font_t *f = (font_t *)lua_newuserdatauv(L, sizeof(font_t), 0);
    memset(f, 0, sizeof(*f));
    f->serial = ++font_serial;
    f->released = true;         // until loaded
    luaL_setmetatable(L, FONT_TNAME);
    lnds_gfx_default_filter(&f->filter_min, &f->filter_mag);
    return f;
}

// Push a Font loaded from the DFNT file `path`; raises an error on failure.
static font_t *push_font_file(lua_State *L, const char *path, const char *what)
{
    size_t size;
    uint8_t *data = lnds_fs_read_all(path, &size);
    if (data == NULL)
    {
        luaL_error(L, "Could not load font %s: cannot read %s", what, path);
        return NULL;
    }
    font_t *f = new_font_udata(L);
    const char *err = font_from_dfnt(L, f, data, size);
    free(data);
    if (err != NULL)
        luaL_error(L, "Could not load font %s: %s", what, err);
    f->released = false;
    live_fonts++;
    return f;
}

static font_t *push_builtin_font(lua_State *L)
{
    font_t *f = new_font_udata(L);
    const char *err = font_from_dfnt(L, f, font12_bin, font12_bin_size);
    if (err != NULL)
        luaL_error(L, "Could not load the built-in font: %s", err);
    f->released = false;
    live_fonts++;
    return f;
}

typedef struct
{
    const char *prefix;         // "name@"
    size_t plen;
    int want, best;
} size_scan_t;

static void scan_size(const char *name, void *ud)
{
    size_scan_t *s = (size_scan_t *)ud;
    size_t n = strlen(name);
    if (n <= s->plen + 5 || strncmp(name, s->prefix, s->plen) != 0 ||
        strcmp(name + n - 5, ".dfnt") != 0)
        return;
    int size = atoi(name + s->plen);
    if (size <= 0)
        return;
    int d = abs(size - s->want), bd = abs(s->best - s->want);
    if (s->best <= 0 || d < bd || (d == bd && size > s->best))
        s->best = size;
}

// Nearest converted size of `base` (e.g. "fonts/a.ttf") to `want`, or -1.
static int nearest_size(const char *base, int want, int extra_candidate)
{
    char dir[LNDS_FS_PATH_MAX], prefix[LNDS_FS_PATH_MAX];
    const char *slash = strrchr(base, '/');
    const char *name = slash != NULL ? slash + 1 : base;
    int dlen = slash != NULL ? (int)(slash - base) : 0;
    if (dlen >= (int)sizeof(dir) ||
        snprintf(prefix, sizeof(prefix), "%s@", name) >= (int)sizeof(prefix))
        return -1;
    memcpy(dir, base, (size_t)dlen);
    dir[dlen] = '\0';
    size_scan_t s = { prefix, strlen(prefix), want, extra_candidate };
    lnds_fs_list(dir, scan_size, &s);
    return s.best;
}

// Push the default font at `size` (built in at 12 px, other sizes rendered
// by lovends into .lovends/default@N.dfnt).
static font_t *push_default_font(lua_State *L, int size)
{
    // A packaged copy wins: lovends writes default@12 when the game's
    // strings need more than the built-in font's ASCII.
    char path[LNDS_FS_PATH_MAX];
    snprintf(path, sizeof(path), ".lovends/default@%d.dfnt", size);
    lnds_fs_info_t info;
    if (lnds_fs_info(path, &info))
        return push_font_file(L, path, "(default)");
    if (size == DEFAULT_SIZE)
        return push_builtin_font(L);
    int best = nearest_size(".lovends/default", size, DEFAULT_SIZE);
    char msg[160];
    snprintf(msg, sizeof(msg), "the default font was not packaged at %d px; using %d px "
             "(list the size in lovends.json \"default_font_sizes\")", size, best);
    lnds_warn_once(LNDS_WARN_FONT_SIZE, msg);
    if (best == DEFAULT_SIZE)
        return push_builtin_font(L);
    snprintf(path, sizeof(path), ".lovends/default@%d.dfnt", best);
    return push_font_file(L, path, "(default)");
}

static font_t *push_named_font(lua_State *L, const char *file, int size)
{
    size_t n = strlen(file);
    if (n > 4 && strcmp(file + n - 4, ".fnt") == 0)
    {
        luaL_error(L, "love.graphics.newFont: BMFont (.fnt) files are not supported on "
                      "love-nds; use a TrueType/OpenType font or newImageFont");
        return NULL;
    }
    char norm[LNDS_FS_PATH_MAX], path[LNDS_FS_PATH_MAX];
    if (!lnds_fs_normalize(file, norm, sizeof(norm)))
    {
        luaL_error(L, "Could not open file %s. Does not exist.", file);
        return NULL;
    }
    if (snprintf(path, sizeof(path), "%s@%d.dfnt", norm, size) >= (int)sizeof(path))
    {
        luaL_error(L, "Could not load font %s: path too long", file);
        return NULL;
    }
    lnds_fs_info_t info;
    if (lnds_fs_info(path, &info))
        return push_font_file(L, path, file);

    int best = nearest_size(norm, size, -1);
    if (best <= 0)
    {
        if (lnds_fs_info(norm, &info))
            luaL_error(L, "Could not load font %s: it was not converted for the DS. "
                          "Package the game with lovends (tools/lovends).", file);
        luaL_error(L, "Could not open file %s. Does not exist.", file);
        return NULL;
    }
    char msg[200];
    snprintf(msg, sizeof(msg), "%s was not packaged at %d px; using %d px (list the size "
             "in lovends.json \"fonts\")", file, size, best);
    lnds_warn_once(LNDS_WARN_FONT_SIZE, msg);
    if (snprintf(path, sizeof(path), "%s@%d.dfnt", norm, best) >= (int)sizeof(path))
    {
        luaL_error(L, "Could not load font %s: path too long", file);
        return NULL;
    }
    return push_font_file(L, path, file);
}

static font_t *check_font(lua_State *L, int idx)
{
    font_t *f = (font_t *)luaL_checkudata(L, idx, FONT_TNAME);
    if (f->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return f;
}

static font_t *test_font(lua_State *L, int idx)
{
    font_t *f = (font_t *)luaL_testudata(L, idx, FONT_TNAME);
    if (f != NULL && f->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return f;
}

static int round_size(lua_State *L, int idx)
{
    lua_Number s = luaL_optnumber(L, idx, DEFAULT_SIZE);
    if (!(s > 0) || s > 255)
        luaL_error(L, "Invalid font size: %f", (double)s);
    return (int)(s + (lua_Number)0.5);
}

// newFont([filename,] [size [, hinting [, dpiscale]]])
static int l_newFont(lua_State *L)
{
    if (lua_isnoneornil(L, 1) || lua_type(L, 1) == LUA_TNUMBER)
    {
        push_default_font(L, round_size(L, 1));
        return 1;
    }
    if (lua_type(L, 1) != LUA_TSTRING)
        return luaL_error(L, "love.graphics.newFont: only file names and sizes are supported "
                             "on love-nds (Rasterizers and FileData are not)");
    if (lua_type(L, 2) == LUA_TSTRING)
        return luaL_error(L, "love.graphics.newFont: BMFont (.fnt) fonts are not supported "
                             "on love-nds");
    push_named_font(L, lua_tostring(L, 1), round_size(L, 2));
    return 1;
}

// --- image fonts ----------------------------------------------------------------------

static unsigned get_index(const lnds_dtex_t *d, uint8_t *t, size_t i)
{
    switch (d->fmt)
    {
        case R3D_FMT_PAL4:  return (t[i >> 2] >> ((i & 3) * 2)) & 3;
        case R3D_FMT_PAL16: return (t[i >> 1] >> ((i & 1) * 4)) & 15;
        default:            return t[i];
    }
}

static void set_index(const lnds_dtex_t *d, uint8_t *t, size_t i, unsigned v)
{
    switch (d->fmt)
    {
        case R3D_FMT_PAL4:
        {
            unsigned sh = (unsigned)(i & 3) * 2;
            t[i >> 2] = (uint8_t)((t[i >> 2] & ~(3u << sh)) | ((v & 3u) << sh));
            break;
        }
        case R3D_FMT_PAL16:
        {
            unsigned sh = (unsigned)(i & 1) * 4;
            t[i >> 1] = (uint8_t)((t[i >> 1] & ~(15u << sh)) | ((v & 15u) << sh));
            break;
        }
        default:
            t[i] = (uint8_t)v;
            break;
    }
}

// Make every pixel of the spacer colour transparent, as LÖVE's
// ImageRasterizer does. The DTEX buffer is ours (malloc), so it is edited in
// place before the upload.
static void key_out_spacer(lnds_dtex_t *d, uint16_t spacer)
{
    if (!(spacer & 0x8000))
        return;                         // the spacer is transparent already
    uint16_t rgb = spacer & 0x7FFF;
    uint8_t *t = (uint8_t *)(uintptr_t)d->texels;
    uint16_t *pal = (uint16_t *)(uintptr_t)d->pal;
    size_t n = (size_t)d->tex_w * d->tex_h;

    if (d->fmt == R3D_FMT_DIRECT)
    {
        for (size_t i = 0; i < n; i++)
        {
            uint16_t v = (uint16_t)(t[2 * i] | (t[2 * i + 1] << 8));
            if ((v & 0x8000) && (v & 0x7FFF) == rgb)
                t[2 * i] = t[2 * i + 1] = 0;
        }
        return;
    }
    if (d->fmt == R3D_FMT_A3I5 || d->fmt == R3D_FMT_A5I3)
    {
        unsigned ibits = d->fmt == R3D_FMT_A3I5 ? 5 : 3;
        for (size_t i = 0; i < n; i++)
        {
            unsigned idx = t[i] & ((1u << ibits) - 1);
            if ((t[i] >> ibits) && idx < d->pal_count && (pal[idx] & 0x7FFF) == rgb)
                t[i] = 0;
        }
        return;
    }

    // Paletted: palette index 0 must become the transparent one.
    bool match[256] = { false };
    int first = -1;
    for (int i = 0; i < d->pal_count; i++)
    {
        if ((pal[i] & 0x7FFF) == rgb && !(i == 0 && d->color0_transparent))
        {
            match[i] = true;
            if (first < 0)
                first = i;
        }
    }
    if (first < 0)
        return;
    if (!d->color0_transparent && first != 0)
    {
        // Swap palette entries 0 and `first`, so index 0 is the spacer.
        uint16_t tmp = pal[0];
        pal[0] = pal[first];
        pal[first] = tmp;
        match[first] = false;
        match[0] = true;
        for (size_t i = 0; i < n; i++)
        {
            unsigned v = get_index(d, t, i);
            if (v == 0)
                set_index(d, t, i, (unsigned)first);
            else if (v == (unsigned)first)
                set_index(d, t, i, 0);
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        if (match[get_index(d, t, i)])
            set_index(d, t, i, 0);
    }
    d->color0_transparent = true;
}

static int cmp_glyph(const void *a, const void *b)
{
    uint32_t x = ((const glyph_t *)a)->cp, y = ((const glyph_t *)b)->cp;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static int utf8_next(const char *s, size_t n, size_t *i, uint32_t *out);

// newImageFont(filename, glyphs [, extraspacing])
static int l_newImageFont(lua_State *L)
{
    if (lua_type(L, 1) != LUA_TSTRING)
        return luaL_error(L, "love.graphics.newImageFont: only file names are supported on love-nds");
    const char *file = lua_tostring(L, 1);
    size_t glen;
    const char *gstr = luaL_checklstring(L, 2, &glen);
    int extra = (int)luaL_optinteger(L, 3, 0);

    char path[LNDS_FS_PATH_MAX];
    if (snprintf(path, sizeof(path), "%s.dtex", file) >= (int)sizeof(path))
        return luaL_error(L, "Could not load image font %s: path too long", file);
    size_t size;
    uint8_t *data = lnds_fs_read_all(path, &size);
    if (data == NULL)
    {
        lnds_fs_info_t info;
        if (lnds_fs_info(file, &info))
            return luaL_error(L, "Could not load image font %s: it was not converted for the DS. "
                                 "Package the game with lovends (tools/lovends).", file);
        return luaL_error(L, "Could not open file %s. Does not exist.", file);
    }
    lnds_dtex_t d;
    const char *err = lnds_dtex_parse(data, size, &d);
    if (err != NULL)
    {
        free(data);
        return luaL_error(L, "Could not load image font %s: %s", file, err);
    }

    // Count glyphs (and validate the UTF-8) first.
    int count = 0;
    for (size_t i = 0; i < glen;)
    {
        uint32_t cp;
        if (!utf8_next(gstr, glen, &i, &cp))
        {
            free(data);
            return luaL_error(L, "UTF-8 decoding error: Invalid UTF-8");
        }
        count++;
    }
    font_t *f = new_font_udata(L);
    f->glyphs = calloc((size_t)(count > 0 ? count : 1), sizeof(glyph_t));
    if (f->glyphs == NULL)
    {
        free(data);
        return luaL_error(L, "out of memory");
    }

    // LÖVE's ImageRasterizer: the top-left pixel is the spacer colour; each
    // glyph is a run of non-spacer pixels in the top row.
    uint16_t spacer = lnds_dtex_pixel(&d, 0, 0);
    int w = d.img_w, x = 0, ng = 0;
    for (size_t i = 0; i < glen;)
    {
        uint32_t cp;
        utf8_next(gstr, glen, &i, &cp);
        int start = x;
        while (start < w && lnds_dtex_pixel(&d, start, 0) == spacer)
            start++;
        int end = start;
        while (end < w && lnds_dtex_pixel(&d, end, 0) != spacer)
            end++;
        if (start >= end)
            break;
        x = end;
        glyph_t *g = &f->glyphs[ng++];
        g->cp = cp;
        g->x = (uint16_t)start;
        g->y = 0;
        g->w = (uint16_t)(end - start);
        g->h = d.img_h;
        g->advance = (int16_t)(end - start + extra);
    }
    // Sort; on duplicate codepoints the later glyph wins, as in LÖVE.
    for (int i = 0; i < ng; i++)
        f->glyphs[i].oy = 0;
    qsort(f->glyphs, (size_t)ng, sizeof(glyph_t), cmp_glyph);
    int k = 0;
    for (int i = 0; i < ng; i++)
    {
        if (k > 0 && f->glyphs[k - 1].cp == f->glyphs[i].cp)
            f->glyphs[k - 1] = f->glyphs[i];
        else
            f->glyphs[k++] = f->glyphs[i];
    }
    f->nglyphs = k;

    key_out_spacer(&d, spacer);
    bool ok = upload_retry(L, &d, &f->tex);
    free(data);
    if (!ok)
    {
        free(f->glyphs);
        f->glyphs = NULL;
        return luaL_error(L, "Could not load image font %s: out of texture memory", file);
    }
    f->height = d.img_h;
    f->ascent = 0;
    f->descent = 0;
    f->size = d.img_h;
    f->line_height = 1;
    f->image_font = true;
    finish_glyph_table(f);
    f->released = false;
    live_fonts++;
    return 1;
}

// --- Font methods ------------------------------------------------------------------------

static int m_gc(lua_State *L)
{
    font_t *f = (font_t *)luaL_checkudata(L, 1, FONT_TNAME);
    if (!f->released)
    {
        r3d_texture_destroy(&f->tex);
        live_fonts--;
    }
    free(f->glyphs);
    f->glyphs = NULL;
    f->released = true;
    return 0;
}

static int m_release(lua_State *L)
{
    font_t *f = (font_t *)luaL_checkudata(L, 1, FONT_TNAME);
    bool was = !f->released;
    m_gc(L);
    lua_pushboolean(L, was);
    return 1;
}

static int m_getHeight(lua_State *L)
{
    lua_pushinteger(L, check_font(L, 1)->height);
    return 1;
}

static int m_getAscent(lua_State *L)
{
    lua_pushinteger(L, check_font(L, 1)->ascent);
    return 1;
}

static int m_getDescent(lua_State *L)
{
    lua_pushinteger(L, -check_font(L, 1)->descent);     // LÖVE: negative
    return 1;
}

static int baseline_of(const font_t *f)
{
    if (f->ascent != 0)
        return f->ascent;
    if (!f->image_font)
        return (int)(f->height / (lua_Number)1.25 + (lua_Number)0.5);
    return 0;
}

static int m_getBaseline(lua_State *L)
{
    lua_pushinteger(L, baseline_of(check_font(L, 1)));
    return 1;
}

static int m_getLineHeight(lua_State *L)
{
    lua_pushnumber(L, check_font(L, 1)->line_height);
    return 1;
}

static int m_setLineHeight(lua_State *L)
{
    check_font(L, 1)->line_height = luaL_checknumber(L, 2);
    return 0;
}

static int m_setFilter(lua_State *L)
{
    font_t *f = check_font(L, 1);
    f->filter_min = (uint8_t)luaL_checkoption(L, 2, NULL, filter_names);
    f->filter_mag = (uint8_t)luaL_checkoption(L, 3, filter_names[f->filter_min], filter_names);
    if (f->filter_min || f->filter_mag)
        lnds_warn_once(LNDS_WARN_LINEAR_FILTER,
                       "the DS samples textures with \"nearest\" filtering only");
    return 0;
}

static int m_getFilter(lua_State *L)
{
    font_t *f = check_font(L, 1);
    lua_pushstring(L, filter_names[f->filter_min]);
    lua_pushstring(L, filter_names[f->filter_mag]);
    lua_pushinteger(L, 1);
    return 3;
}

static int m_one(lua_State *L)
{
    check_font(L, 1);
    lua_pushinteger(L, 1);
    return 1;
}

static int m_getKerning(lua_State *L)
{
    check_font(L, 1);
    lua_pushinteger(L, 0);      // no kerning on love-nds
    return 1;
}

// --- text input -------------------------------------------------------------------------

static int utf8_next(const char *str, size_t n, size_t *i, uint32_t *out)
{
    const unsigned char *s = (const unsigned char *)str;
    unsigned c = s[*i];
    if (c < 0x80)
    {
        *out = c;
        (*i)++;
        return 1;
    }
    int len;
    uint32_t cp, min;
    if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; min = 0x10000; }
    else return 0;
    if (*i + (size_t)len > n)
        return 0;
    for (int k = 1; k < len; k++)
    {
        unsigned cc = s[*i + (size_t)k];
        if ((cc & 0xC0) != 0x80)
            return 0;
        cp = (cp << 6) | (cc & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return 0;
    *out = cp;
    *i += (size_t)len;
    return 1;
}

static void add_string(lua_State *L, const char *s, size_t len, int seg)
{
    for (size_t i = 0; i < len;)
    {
        if (ncps >= MAX_CPS)
            luaL_error(L, "text is too long (at most %d characters per call on love-nds)", MAX_CPS);
        uint32_t cp;
        if (!utf8_next(s, len, &i, &cp))
            luaL_error(L, "UTF-8 decoding error: Invalid UTF-8");
        cps[ncps] = cp;
        cseg[ncps] = (uint8_t)seg;
        ncps++;
    }
}

// Decode a plain string (one colour run).
static void read_plain(lua_State *L, const char *s, size_t len)
{
    ncps = 0;
    nsegs = 1;
    for (int k = 0; k < 4; k++)
        seg_color[0][k] = 1;
    add_string(L, s, len, 0);
}

// Read a string, a number or a coloredtext table {color1, string1, ...}.
static void read_text(lua_State *L, int idx)
{
    if (!lua_istable(L, idx))
    {
        size_t len;
        const char *s = luaL_checklstring(L, idx, &len);
        read_plain(L, s, len);
        return;
    }
    ncps = 0;
    nsegs = 1;
    for (int k = 0; k < 4; k++)
        seg_color[0][k] = 1;
    int n = (int)luaL_len(L, idx);
    for (int i = 1; i <= n; i += 2)
    {
        int seg = 0;
        if (lua_rawgeti(L, idx, i) == LUA_TTABLE)
        {
            if (nsegs >= MAX_SEGS)
                luaL_error(L, "too many colours in one text (at most %d on love-nds)", MAX_SEGS - 1);
            seg = nsegs++;
            int c = lua_gettop(L);
            for (int k = 0; k < 4; k++)
            {
                lua_rawgeti(L, c, k + 1);
                seg_color[seg][k] = k == 3 ? luaL_optnumber(L, -1, 1) : luaL_checknumber(L, -1);
                lua_pop(L, 1);
            }
        }
        else if (!lua_isnil(L, -1))
        {
            luaL_error(L, "bad coloredtext: element %d must be a colour table", i);
        }
        lua_pop(L, 1);
        lua_rawgeti(L, idx, i + 1);
        size_t len;
        const char *s = lua_tolstring(L, -1, &len);
        if (s == NULL)
            luaL_error(L, "bad coloredtext: element %d must be a string", i + 1);
        add_string(L, s, len, seg);
        lua_pop(L, 1);
    }
}

// --- layout -------------------------------------------------------------------------------

static void push_line(lua_State *L, int start, int end, int width)
{
    if (nlines >= MAX_LINES)
        luaL_error(L, "text has too many lines (at most %d per call on love-nds)", MAX_LINES);
    lines[nlines].start = start;
    lines[nlines].end = end;
    lines[nlines].width = width;
    nlines++;
}

// Lines split at '\n' only (print, getWidth).
static void layout_plain(lua_State *L, const font_t *f)
{
    nlines = 0;
    int start = 0, width = 0;
    for (int i = 0; i < ncps; i++)
    {
        if (cps[i] == '\n')
        {
            push_line(L, start, i, width);
            start = i + 1;
            width = 0;
            continue;
        }
        width += advance_of(f, cps[i]);
    }
    push_line(L, start, ncps, width);
}

// LÖVE 11 Font::getWrap, on index ranges instead of copied codepoints.
static void layout_wrap(lua_State *L, const font_t *f, lua_Number limit)
{
    nlines = 0;
    lua_Number width = 0, wbls = 0, wots = 0;
    uint32_t prev = 0;
    int lastspace = -1, start = 0, count = 0;
    int i = 0;
    while (i < ncps)
    {
        uint32_t c = cps[i];
        if (c == '\n')
        {
            push_line(L, start, i, (int)(width - wots));
            width = wbls = wots = 0;
            prev = 0;
            lastspace = -1;
            count = 0;
            i++;
            start = i;
            continue;
        }
        if (c == '\r')
        {
            i++;
            continue;
        }
        lua_Number cw = (lua_Number)advance_of(f, c);
        lua_Number nw = width + cw;
        if (c != ' ' && nw > limit)
        {
            if (count == 0)
            {
                // A single character wider than the limit: dropped, and the
                // line it would have started is empty.
                push_line(L, start, start, 0);
                i++;
            }
            else if (lastspace != -1)
            {
                // Break after the last space (it stays on this line).
                push_line(L, start, lastspace + 1, (int)wbls);
                i = lastspace + 1;
            }
            else
            {
                push_line(L, start, i, (int)width);
            }
            start = i;
            width = wbls = wots = 0;
            prev = 0;
            lastspace = -1;
            count = 0;
            continue;
        }
        if (prev != ' ' && c == ' ')
            wbls = width;
        width = nw;
        prev = c;
        count++;
        if (c == ' ')
        {
            lastspace = i;
            wots += cw;
        }
        else
        {
            wots = 0;
        }
        i++;
    }
    push_line(L, start, ncps, (int)(width - wots));
}

// --- drawing --------------------------------------------------------------------------------

typedef struct
{
    const font_t *f;
    const r3d_affine_t *m;
    r3d_gquad_t *buf;           // qbuf (drawn in batches) or a text cache entry
    int nq;
    int seg;                    // colour run of the queued quads
    bool batch;                 // buf is qbuf: draw every QBATCH quads
    bool tinted;                // the hardware colour is a colour run's tint
} emit_t;

// Draw the queued quads. Colour run 0 uses the current colour, which is
// the hardware colour whenever no binding is running (every change of the
// colour or blend mode applies it), so it is only set again after a
// tinted run.
static void flush(emit_t *e)
{
    if (e->nq == 0)
        return;
    if (e->seg != 0)
    {
        lnds_gfx_tint(seg_color[e->seg]);
        e->tinted = true;
    }
    else if (e->tinted)
    {
        lnds_gfx_tint(NULL);
        e->tinted = false;
    }
    r3d_draw_gquads(&e->f->tex, e->buf, e->nq, e->m);
    e->nq = 0;
}

static inline int16_t sat16(int v)
{
    return (int16_t)(v < -32768 ? -32768 : (v > 32767 ? 32767 : v));
}

static void emit_line(emit_t *e, const line_t *ln, int x0, int y, lua_Number extra)
{
    const font_t *f = e->f;
    int dx = x0;
    for (int i = ln->start; i < ln->end; i++)
    {
        uint32_t c = cps[i];
        if (c == '\r' || c == '\n')
            continue;
        if (c == '\t')
        {
            dx += advance_of(f, c);
            continue;
        }
        const glyph_t *g = find_glyph(f, c);
        if (g == NULL)
            continue;
        if (g->w > 0 && g->h > 0)
        {
            if (e->batch && (cseg[i] != e->seg || e->nq == QBATCH))
            {
                flush(e);
                e->seg = cseg[i];
            }
            r3d_gquad_t *q = &e->buf[e->nq++];
            int qx = dx + g->ox, qy = y + g->oy;
            q->x0 = sat16(qx);
            q->y0 = sat16(qy);
            q->x1 = sat16(qx + g->w);
            q->y1 = sat16(qy + g->h);
            q->u0 = (int16_t)(g->x * 16);
            q->v0 = (int16_t)(g->y * 16);
            q->u1 = (int16_t)((g->x + g->w) * 16);
            q->v1 = (int16_t)((g->y + g->h) * 16);
        }
        dx += g->advance;
        if (c == ' ' && extra != 0)
            dx = (int)lnds_floor_num(dx + extra);
    }
}

// Lines laid out by layout_plain, one line height apart (print).
static void emit_print(emit_t *e)
{
    int dy = 0, step = line_advance(e->f);
    for (int i = 0; i < nlines; i++)
    {
        emit_line(e, &lines[i], 0, dy, 0);
        dy += step;
    }
}

// Lines laid out by layout_wrap, aligned within `limit` (printf).
static void emit_printf(emit_t *e, lua_Number limit, int align)
{
    const font_t *f = e->f;
    lua_Number y = 0, step = f->height * f->line_height;
    for (int i = 0; i < nlines; i++)
    {
        const line_t *ln = &lines[i];
        int x0 = 0;
        lua_Number extra = 0;
        switch (align)
        {
            case 1: x0 = (int)lnds_floor_num((limit - ln->width) / 2); break;
            case 2: x0 = (int)lnds_floor_num(limit - ln->width); break;
            case 3:
            {
                int spaces = 0;
                for (int k = ln->start; k < ln->end; k++)
                    spaces += cps[k] == ' ';
                if (ln->width < limit && spaces >= 1)
                    extra = (limit - ln->width) / spaces;
                break;
            }
            default: break;
        }
        emit_line(e, ln, x0, (int)lnds_floor_num(y), extra);
        y += step;
    }
}

// --- text cache (see tcache_t) ----------------------------------------------------------

static bool num_same(lua_Number a, lua_Number b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;      // bits, no soft-float compare
}

// The first way of the set for the string at s.
static tcache_t *tc_set(const char *s, size_t len)
{
    uintptr_t p = (uintptr_t)s;
    return &tcache[(((p >> 3) ^ (p >> 9) ^ len) & (TC_SETS - 1)) * TC_WAYS];
}

static void tc_free(tcache_t *t)
{
    if (t->q != NULL)
    {
        free(t->q);
        tc_bytes -= t->bytes;
    }
    memset(t, 0, sizeof(*t));
}

static void tc_clear(void)
{
    for (int i = 0; i < TC_SLOTS; i++)
        tc_free(&tcache[i]);
    tc_bytes = 0;
}

static tcache_t *tc_find(const font_t *f, int kind, const char *s, size_t len,
                         lua_Number limit, int align)
{
    tcache_t *t = tc_set(s, len);
    for (int w = 0; w < TC_WAYS; w++, t++)
    {
        if (t->sptr == s && t->kind == kind && t->len == len && t->serial == f->serial &&
            t->align == align && num_same(t->line_height, f->line_height) &&
            num_same(t->limit, limit) && memcmp(t->text, s, len) == 0)
        {
            t->used = ++tc_tick;
            return t;
        }
    }
    return NULL;
}

// A new (still invalid: kind 0) entry with room for the ncps decoded
// codepoints' quads, or NULL if the text is not cached. Called after the
// layout, which is the last step that can raise an error.
static tcache_t *tc_new(const font_t *f, const char *s, size_t len, lua_Number limit,
                        int align)
{
    if (ncps == 0 || ncps > TC_MAX_QUADS)
        return NULL;
    size_t bytes = (size_t)ncps * sizeof(r3d_gquad_t) + len;
    tcache_t *set = tc_set(s, len), *t = set;
    for (int w = 1; w < TC_WAYS && t->kind != 0; w++)
    {
        if (set[w].kind == 0 || set[w].used < t->used)
            t = &set[w];                    // an empty way, else the oldest
    }
    tc_free(t);
    if (tc_bytes + bytes > TC_BUDGET)
        tc_clear();
    r3d_gquad_t *q = (r3d_gquad_t *)malloc(bytes);
    if (q == NULL)
        return NULL;
    t->q = q;
    t->text = (char *)(q + ncps);
    memcpy(t->text, s, len);
    t->bytes = bytes;
    tc_bytes += bytes;
    t->sptr = s;
    t->len = len;
    t->serial = f->serial;
    t->line_height = f->line_height;
    t->limit = limit;
    t->align = (uint8_t)align;
    t->used = ++tc_tick;
    return t;
}

// The same draw calls as the batched path: QBATCH quads per call.
static void tc_draw(const font_t *f, const tcache_t *t, const r3d_affine_t *m)
{
    for (int i = 0; i < t->nq; i += QBATCH)
    {
        int n = t->nq - i < QBATCH ? t->nq - i : QBATCH;
        r3d_draw_gquads(&f->tex, t->q + i, n, m);
    }
}

// Emit the laid-out text: into a new cache entry and draw it from there,
// or (colour runs, long text, no memory) in batches.
static void emit_text(emit_t *e, int kind, const char *s, size_t len, lua_Number limit,
                      int align)
{
    tcache_t *t = s != NULL ? tc_new(e->f, s, len, limit, align) : NULL;
    if (t != NULL)
    {
        e->buf = t->q;
        e->batch = false;
    }
    if (kind == 1)
        emit_print(e);
    else
        emit_printf(e, limit, align);
    if (t != NULL)
    {
        t->nq = e->nq;
        t->kind = (uint8_t)kind;
        tc_draw(e->f, t, e->m);
        return;
    }
    flush(e);
    if (e->tinted)
        lnds_gfx_tint(NULL);
}

// The current font (creating the default font if none is set).
static font_t *current_font(lua_State *L)
{
    int ref = lnds_gfx_font_ref();
    if (ref == LUA_NOREF)
    {
        if (default_ref == LUA_NOREF)
        {
            push_default_font(L, DEFAULT_SIZE);
            default_ref = luaL_ref(L, LUA_REGISTRYINDEX);
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, default_ref);
        lnds_gfx_set_font_ref(L, luaL_ref(L, LUA_REGISTRYINDEX));
        ref = lnds_gfx_font_ref();
    }
    // Only Fonts are stored under this reference (setFont checks), so the
    // metatable is not looked up again on every print.
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    font_t *f = (font_t *)lua_touserdata(L, -1);
    if (f == NULL)
        f = check_font(L, -1);
    else if (f->released)
        luaL_error(L, "Cannot use object after it has been released.");
    lua_pop(L, 1);              // the registry keeps it alive
    return f;
}

// print(text, [font,] x, y, r, sx, sy, ox, oy, kx, ky)
static int l_print(lua_State *L)
{
    font_t *f = test_font(L, 2);
    int a = 2;
    if (f != NULL)
        a = 3;
    else
        f = current_font(L);
    const char *s = NULL;
    size_t len = 0;
    if (!lua_istable(L, 1))
        s = luaL_checklstring(L, 1, &len);
    r3d_affine_t m;
    if (s != NULL)
    {
        const tcache_t *t = tc_find(f, 1, s, len, 0, 0);
        if (t != NULL)
        {
            lnds_read_transform(L, a, a + 2, &m);
            lnds_gfx_mark_draw();
            tc_draw(f, t, &m);
            return 0;
        }
        read_plain(L, s, len);
    }
    else
    {
        read_text(L, 1);
    }
    lnds_read_transform(L, a, a + 2, &m);
    layout_plain(L, f);
    lnds_gfx_mark_draw();

    emit_t e = { f, &m, qbuf, 0, 0, true, false };
    emit_text(&e, 1, s, len, 0, 0);
    return 0;
}

static const char *const align_names[] = { "left", "center", "right", "justify", NULL };

// The alignment at idx if it is absent or valid, else -1 (no error).
static int peek_align(lua_State *L, int idx)
{
    if (lua_isnoneornil(L, idx))
        return 0;
    if (lua_type(L, idx) != LUA_TSTRING)
        return -1;
    const char *s = lua_tostring(L, idx);
    for (int i = 0; align_names[i] != NULL; i++)
    {
        if (strcmp(s, align_names[i]) == 0)
            return i;
    }
    return -1;
}

// printf(text, [font,] x, y, limit, align, r, sx, sy, ox, oy, kx, ky)
static int l_printf(lua_State *L)
{
    font_t *f = test_font(L, 2);
    int a = 2;
    if (f != NULL)
        a = 3;
    else
        f = current_font(L);
    const char *s = NULL;
    size_t len = 0;
    r3d_affine_t m;
    if (!lua_istable(L, 1))
    {
        s = luaL_checklstring(L, 1, &len);
        // Look the text up only if limit and align are valid; otherwise the
        // checks below raise the same errors as without the cache.
        int isnum;
        lua_Number lim = lua_tonumberx(L, a + 2, &isnum);
        int al = isnum && lim >= 0 ? peek_align(L, a + 3) : -1;
        const tcache_t *t = al >= 0 ? tc_find(f, 2, s, len, lim, al) : NULL;
        if (t != NULL)
        {
            lnds_read_transform(L, a, a + 4, &m);
            lnds_gfx_mark_draw();
            tc_draw(f, t, &m);
            return 0;
        }
        read_plain(L, s, len);
    }
    else
    {
        read_text(L, 1);
    }
    lua_Number limit = luaL_checknumber(L, a + 2);
    if (limit < 0)
        return luaL_error(L, "Horizontal wrap limit cannot be negative.");
    int align = luaL_checkoption(L, a + 3, "left", align_names);
    lnds_read_transform(L, a, a + 4, &m);
    layout_wrap(L, f, limit);
    lnds_gfx_mark_draw();

    emit_t e = { f, &m, qbuf, 0, 0, true, false };
    emit_text(&e, 2, s, len, limit, align);
    return 0;
}

// Font:getWidth(text): width of the widest line, in pixels.
static int m_getWidth(lua_State *L)
{
    font_t *f = check_font(L, 1);
    read_text(L, 2);
    layout_plain(L, f);
    int w = 0;
    for (int i = 0; i < nlines; i++)
        w = lines[i].width > w ? lines[i].width : w;
    lua_pushinteger(L, w);
    return 1;
}

static void push_utf8(luaL_Buffer *b, uint32_t cp)
{
    char tmp[4];
    int n;
    if (cp < 0x80) { tmp[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { tmp[0] = (char)(0xC0 | (cp >> 6)); tmp[1] = (char)(0x80 | (cp & 0x3F)); n = 2; }
    else if (cp < 0x10000)
    {
        tmp[0] = (char)(0xE0 | (cp >> 12)); tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (cp & 0x3F)); n = 3;
    }
    else
    {
        tmp[0] = (char)(0xF0 | (cp >> 18)); tmp[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        tmp[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); tmp[3] = (char)(0x80 | (cp & 0x3F)); n = 4;
    }
    luaL_addlstring(b, tmp, (size_t)n);
}

// Font:getWrap(text, limit) -> maxwidth, {lines}
static int m_getWrap(lua_State *L)
{
    font_t *f = check_font(L, 1);
    read_text(L, 2);
    lua_Number limit = luaL_checknumber(L, 3);
    if (limit < 0)
        return luaL_error(L, "Horizontal wrap limit cannot be negative.");
    layout_wrap(L, f, limit);
    int maxw = 0;
    lua_createtable(L, nlines, 0);
    for (int i = 0; i < nlines; i++)
    {
        const line_t *ln = &lines[i];
        maxw = ln->width > maxw ? ln->width : maxw;
        luaL_Buffer b;
        luaL_buffinit(L, &b);
        for (int k = ln->start; k < ln->end; k++)
        {
            if (cps[k] != '\r')
                push_utf8(&b, cps[k]);
        }
        luaL_pushresult(&b);
        lua_rawseti(L, -2, i + 1);
    }
    lua_pushinteger(L, maxw);
    lua_insert(L, -2);
    return 2;
}

// Font:hasGlyphs(text or codepoint, ...)
static int m_hasGlyphs(lua_State *L)
{
    font_t *f = check_font(L, 1);
    int n = lua_gettop(L);
    if (n < 2)
        luaL_checkany(L, 2);
    for (int i = 2; i <= n; i++)
    {
        if (lua_type(L, i) == LUA_TNUMBER)
        {
            if (glyph_index(f, (uint32_t)luaL_checkinteger(L, i)) < 0)
            {
                lua_pushboolean(L, 0);
                return 1;
            }
            continue;
        }
        size_t len;
        const char *s = luaL_checklstring(L, i, &len);
        for (size_t k = 0; k < len;)
        {
            uint32_t cp;
            if (!utf8_next(s, len, &k, &cp))
                return luaL_error(L, "UTF-8 decoding error: Invalid UTF-8");
            if (glyph_index(f, cp) < 0)
            {
                lua_pushboolean(L, 0);
                return 1;
            }
        }
    }
    lua_pushboolean(L, 1);
    return 1;
}

static const luaL_Reg font_methods[] = {
    { "__gc", m_gc },
    { "release", m_release },
    { "getHeight", m_getHeight },
    { "getAscent", m_getAscent },
    { "getDescent", m_getDescent },
    { "getBaseline", m_getBaseline },
    { "getLineHeight", m_getLineHeight },
    { "setLineHeight", m_setLineHeight },
    { "getWidth", m_getWidth },
    { "getWrap", m_getWrap },
    { "hasGlyphs", m_hasGlyphs },
    { "setFilter", m_setFilter },
    { "getFilter", m_getFilter },
    { "getKerning", m_getKerning },
    { "getDPIScale", m_one },
    { NULL, NULL }
};
static const char *const font_unsupported[] = { "setFallbacks", NULL };

// --- module functions --------------------------------------------------------------------------

static int l_setFont(lua_State *L)
{
    check_font(L, 1);
    lua_settop(L, 1);
    lnds_gfx_set_font_ref(L, luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

static int l_getFont(lua_State *L)
{
    current_font(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, lnds_gfx_font_ref());
    return 1;
}

static int l_setNewFont(lua_State *L)
{
    l_newFont(L);
    lua_pushvalue(L, -1);
    lnds_gfx_set_font_ref(L, luaL_ref(L, LUA_REGISTRYINDEX));
    return 1;
}

void lnds_font_register(lua_State *L)
{
    live_fonts = 0;
    default_ref = LUA_NOREF;        // refs of a previous lua_State are gone
    tc_clear();
    static const char *const parents[] = { NULL };
    lnds_new_class(L, FONT_TNAME, font_methods, parents);
    lnds_register_unsupported(L, "Font:", font_unsupported);
    lua_pop(L, 1);

    static const luaL_Reg fns[] = {
        { "newFont", l_newFont },
        { "setNewFont", l_setNewFont },
        { "newImageFont", l_newImageFont },
        { "setFont", l_setFont },
        { "getFont", l_getFont },
        { "print", l_print },
        { "printf", l_printf },
        { NULL, NULL }
    };
    luaL_setfuncs(L, fns, 0);
}
