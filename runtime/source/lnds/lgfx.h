// SPDX-License-Identifier: Zlib
//
// love-nds: internals shared by the love.graphics binding files
// (l_graphics.c, l_image.c, l_font.c).

#ifndef LNDS_LNDS_LGFX_H
#define LNDS_LNDS_LGFX_H

#include "lnds/lbind.h"

// One-time warnings (printed to the console and the debug log).
#define LNDS_WARN_BLEND_ADD         (1u << 0)
#define LNDS_WARN_PREMULTIPLIED     (1u << 1)
#define LNDS_WARN_LINEAR_FILTER     (1u << 2)
#define LNDS_WARN_FONT_SIZE         (1u << 3)
#define LNDS_WARN_MIPMAPS           (1u << 4)
#define LNDS_WARN_CANVAS_MSAA       (1u << 5)
#define LNDS_WARN_CANVAS_ACTIVE     (1u << 6)

void lnds_warn_once(unsigned bit, const char *msg);

// Something was drawn this frame (see love.graphics.clear).
void lnds_gfx_mark_draw(void);

// Registry reference of the current font (LUA_NOREF if none); setting it
// releases the previous reference.
int lnds_gfx_font_ref(void);
void lnds_gfx_set_font_ref(lua_State *L, int ref);

// Add the image / quad / font functions to the love.graphics table at the
// top of the stack.
void lnds_image_register(lua_State *L);
void lnds_font_register(lua_State *L);

// Read draw()'s x, y, r, sx, sy, ox, oy, kx, ky (from stack index idx) into
// a local transform (LÖVE's setTransformation).
#include "gfx/r3d.h"
void lnds_read_draw_transform(lua_State *L, int idx, r3d_affine_t *m);

// Same with x, y at xi and r, sx, sy, ox, oy, kx, ky starting at ri
// (printf has the wrap limit and alignment in between).
void lnds_read_transform(lua_State *L, int xi, int ri, r3d_affine_t *m);

// Set the hardware colour to the current colour multiplied by c (RGBA,
// 0..1), or back to the current colour when c is NULL.
void lnds_gfx_tint(const lua_Number c[4]);

// floor() for Lua numbers in the int range, without libm.
static inline lua_Number lnds_floor_num(lua_Number v)
{
    lua_Number t = (lua_Number)(int)v;
    return t > v ? t - 1 : t;
}

// Filter set with setDefaultFilter (0 nearest, 1 linear), for new objects.
void lnds_gfx_default_filter(uint8_t *min, uint8_t *mag);

// Live object counts for getStats().
int lnds_image_count(void);
int lnds_font_count(void);

// --- Image and Quad objects (l_image.c), shared with SpriteBatch -----------------

typedef struct
{
    r3d_texture_t tex;
    bool released;
    uint8_t filter_min, filter_mag;     // 0 nearest, 1 linear (reported only)
    uint8_t wrap_s, wrap_t;             // index into wrap_names
} lnds_image_t;

typedef struct
{
    lua_Number x, y, w, h, sw, sh;
    // Texture coordinates and size for the image it was last drawn with
    // (cache_iw == 0: not computed). Converting them takes ~40 soft-float
    // operations, so it is done once, not at every draw.
    lnds_fix16 fw, fh;
    int16_t u0, v0, u1, v1;
    uint16_t cache_iw, cache_ih;
} lnds_quad_t;

// The Image / Quad userdata at idx, or NULL if it is something else. A
// released Image raises an error. Compares the metatable's address, so no
// string lookup (this runs for every draw call).
lnds_image_t *lnds_test_image(lua_State *L, int idx);
lnds_quad_t *lnds_test_quad(lua_State *L, int idx);

// Fill the quad's texture coordinates for `im` (done once per quad and
// image size) and return the local rectangle (fw x fh) with u0..v1 in t16.
void lnds_quad_prepare(lnds_quad_t *quad, const lnds_image_t *im);

// SpriteBatch (l_spritebatch.c): adds love.graphics.newSpriteBatch.
void lnds_spritebatch_register(lua_State *L);

// Canvas (l_canvas.c): newCanvas, setCanvas, getCanvas and the Canvas class.
// A Canvas userdata starts with a lnds_image_t, so it can be drawn, put in a
// SpriteBatch and used in newQuad like an Image.
void lnds_canvas_register(lua_State *L);
extern const void *lnds_canvas_mt;              // its metatable's address
int lnds_canvas_count(void);
bool lnds_canvas_active(void);                  // a canvas is the render target
void lnds_canvas_clear(const lua_Number c[4]);  // love.graphics.clear on the canvas
void lnds_canvas_end_frame(lua_State *L);       // a canvas left as target goes back to the screen (with a warning)
void lnds_canvas_unset(lua_State *L);           // the same, quietly (love.graphics.reset)
void lnds_canvas_flush(void);                   // copy changed canvases to texture memory

// Push a new w x h Canvas, as love.graphics.newCanvas(w, h) does, and return
// its bitmap. Code that writes the bitmap marks the rows it changed in
// dirty_y0..dirty_y1 (widening them), and the next flush uploads them.
#include "gfx/cv.h"
cv_target_t *lnds_canvas_new(lua_State *L, int w, int h);

// love.nds.camera (l_camera.c): registers into the love.nds table at the top
// of the stack; update() runs once per frame before lnds_canvas_flush;
// shutdown() stops the camera before the lua_State (and its canvas) goes.
void lnds_camera_register(lua_State *L);
void lnds_camera_update(void);
void lnds_camera_shutdown(void);

#endif // LNDS_LNDS_LGFX_H
