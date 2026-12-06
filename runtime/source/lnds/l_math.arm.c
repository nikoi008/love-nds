// SPDX-License-Identifier: Zlib
//
// love-nds: love.math.
//
// RandomGenerator follows LÖVE's algorithm (xorshift64* with a Wang-hash
// seed, random(max) derived in double precision), so seeded integer
// sequences match desktop LÖVE. Floats are returned as the runtime's 32-bit
// Lua numbers.
//
// noise() is Stefan Gustavson's public-domain SimplexNoise1234 (1D, 2D) and
// Noise1234 Perlin noise (3D), the code LÖVE uses, in float32. It costs a
// few hundred soft-float operations per call on the DS: fine for tens of
// calls per frame, not for per-pixel work.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "core/fsincos.h"
#include "core/hot.h"
#include "lnds/lbind.h"

#define RNG_TNAME   "RandomGenerator"

typedef struct
{
    uint64_t state;
    uint64_t seed;
    double last_normal;     // cached second Box-Muller value, or HUGE_VAL
} rng_t;

static rng_t global_rng;

// --- LÖVE RandomGenerator ----------------------------------------------------

static uint64_t wang_hash64(uint64_t key)
{
    key = (~key) + (key << 21);
    key = key ^ (key >> 24);
    key = (key + (key << 3)) + (key << 8);
    key = key ^ (key >> 14);
    key = (key + (key << 2)) + (key << 4);
    key = key ^ (key >> 28);
    key = key + (key << 31);
    return key;
}

static void rng_seed(rng_t *r, uint64_t seed)
{
    r->seed = seed;
    // Xorshift cannot start from 0; the hash also spreads small seeds.
    do
    {
        seed = wang_hash64(seed);
    } while (seed == 0);
    r->state = seed;
    r->last_normal = HUGE_VAL;
}

static uint64_t rng_next(rng_t *r)
{
    r->state ^= (r->state >> 12);
    r->state ^= (r->state << 25);
    r->state ^= (r->state >> 27);
    return r->state * 2685821657736338717ULL;
}

// [0, 1) with 52 random bits, exactly as LÖVE computes it.
static double rng_unit(uint64_t m)
{
    return (double)m / 4503599627370496.0;     // 2^52
}

static double rng_random(rng_t *r)
{
    return rng_unit(rng_next(r) >> 12);
}

// The ARM9 has no FPU: a double division, multiplication and floor cost
// thousands of cycles, and games call random() many times per frame. The
// two functions below give the same results with integer arithmetic.

// The float32 nearest to m / 2^52 (m < 2^52), round half to even: what
// (float)((double)m / 2^52) gives.
static float rng_unit_f32(uint64_t m)
{
    if (m == 0)
        return 0.0f;
    uint32_t hi = (uint32_t)(m >> 32);
    int p = hi ? 63 - __builtin_clz(hi) : 31 - __builtin_clz((uint32_t)m);
    uint32_t mant;
    if (p >= 24)
    {
        int shift = p - 23;
        mant = (uint32_t)(m >> shift);
        uint64_t rem = m & (((uint64_t)1 << shift) - 1);
        uint64_t half = (uint64_t)1 << (shift - 1);
        if (rem > half || (rem == half && (mant & 1)))
            mant++;
        if (mant == (1u << 24))
        {
            mant >>= 1;
            p++;
        }
    }
    else
    {
        mant = (uint32_t)(m << (23 - p));
    }
    uint32_t bits = ((uint32_t)(p - 52 + 127) << 23) | (mant & 0x7FFFFFu);
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

// floor(m / 2^52 * n) for n in 1..2^32, exactly: splitting m = a * 2^26 + b
// keeps every product below 2^59, so no 128-bit arithmetic is needed.
static uint32_t rng_scale(uint64_t m, uint64_t n)
{
    uint64_t a = m >> 26, b = m & ((1u << 26) - 1);
    return (uint32_t)((a * n + ((b * n) >> 26)) >> 26);
}

static double rng_normal(rng_t *r, double stddev)
{
    if (r->last_normal != HUGE_VAL)
    {
        double v = r->last_normal;
        r->last_normal = HUGE_VAL;
        return v * stddev;
    }
    double rad = sqrt(-2.0 * log(1.0 - rng_random(r)));
    double phi = 2.0 * 3.14159265358979323846 * (1.0 - rng_random(r));
    r->last_normal = rad * cos(phi);
    return rad * sin(phi) * stddev;
}

// random(), random(max), random(min, max) with arguments from `idx`.
static int push_random(lua_State *L, rng_t *r, int idx)
{
    int n = lua_gettop(L) - idx + 1;
    uint64_t m = rng_next(r) >> 12;
    if (n <= 0)
    {
        lua_pushnumber(L, (lua_Number)rng_unit_f32(m));
        return 1;
    }

    // Integer arguments (the usual case): integer arithmetic only.
    {
        int lo_int = 1, hi_int;
        lua_Integer ilo = 1, ihi;
        if (n == 1)
        {
            ihi = lua_tointegerx(L, idx, &hi_int);
        }
        else
        {
            ilo = lua_tointegerx(L, idx, &lo_int);
            ihi = lua_tointegerx(L, idx + 1, &hi_int);
        }
        if (lo_int && hi_int && ihi >= ilo)
        {
            uint64_t range = (uint64_t)((int64_t)ihi - (int64_t)ilo) + 1;
            lua_pushinteger(L, (lua_Integer)((int64_t)ilo + (int64_t)rng_scale(m, range)));
            return 1;
        }
    }

    // Anything else (fractions, empty ranges, errors): LÖVE's double code.
    double v = rng_unit(m);
    double lo = 1, hi;
    if (n == 1)
        hi = floor((double)luaL_checknumber(L, idx));
    else
    {
        lo = floor((double)luaL_checknumber(L, idx));
        hi = floor((double)luaL_checknumber(L, idx + 1));
    }
    double res = floor(v * (hi - lo + 1.0)) + lo;
    if (res >= -2147483648.0 && res <= 2147483647.0)
        lua_pushinteger(L, (lua_Integer)res);
    else
        lua_pushnumber(L, (lua_Number)res);
    return 1;
}

static int push_normal(lua_State *L, rng_t *r, int idx)
{
    double stddev = luaL_optnumber(L, idx, 1);
    double mean = luaL_optnumber(L, idx + 1, 0);
    lua_pushnumber(L, (lua_Number)(rng_normal(r, stddev) + mean));
    return 1;
}

// Seed from (number) or (low, high) at `idx`.
static uint64_t check_seed(lua_State *L, int idx)
{
    if (!lua_isnoneornil(L, idx + 1))
    {
        uint32_t lo = (uint32_t)luaL_checkinteger(L, idx);
        uint32_t hi = (uint32_t)luaL_checkinteger(L, idx + 1);
        return ((uint64_t)hi << 32) | lo;
    }
    int isint;
    lua_Integer i = lua_tointegerx(L, idx, &isint);
    if (isint)
        return (uint64_t)(int64_t)i;
    lua_Number v = luaL_checknumber(L, idx);
    if (!(v == v) || v == (lua_Number)HUGE_VAL || v == -(lua_Number)HUGE_VAL)
        luaL_argerror(L, idx, "invalid random seed");
    return (uint64_t)(int64_t)v;
}

static int push_seed(lua_State *L, uint64_t seed)
{
    lua_pushinteger(L, (lua_Integer)(int32_t)(uint32_t)seed);
    lua_pushinteger(L, (lua_Integer)(int32_t)(uint32_t)(seed >> 32));
    return 2;
}

static int push_state(lua_State *L, const rng_t *r)
{
    char buf[24];
    snprintf(buf, sizeof(buf), "0x%016llx", (unsigned long long)r->state);
    lua_pushstring(L, buf);
    return 1;
}

static void set_state(lua_State *L, rng_t *r, int idx)
{
    const char *s = luaL_checkstring(L, idx);
    unsigned long long v = 0;
    if (sscanf(s, "0x%llx", &v) != 1)
        luaL_argerror(L, idx, "invalid random state");
    r->state = (uint64_t)v;
    r->last_normal = HUGE_VAL;
}

// --- module functions ----------------------------------------------------------

static int l_random(lua_State *L) { return push_random(L, &global_rng, 1); }
static int l_randomNormal(lua_State *L) { return push_normal(L, &global_rng, 1); }
static int l_getRandomSeed(lua_State *L) { return push_seed(L, global_rng.seed); }
static int l_getRandomState(lua_State *L) { return push_state(L, &global_rng); }

static int l_setRandomSeed(lua_State *L)
{
    rng_seed(&global_rng, check_seed(L, 1));
    return 0;
}

static int l_setRandomState(lua_State *L)
{
    set_state(L, &global_rng, 1);
    return 0;
}

static rng_t *check_rng(lua_State *L)
{
    return (rng_t *)luaL_checkudata(L, 1, RNG_TNAME);
}

static int l_newRandomGenerator(lua_State *L)
{
    // LÖVE default seed: low 0xCBBF7A44, high 0x0139408D.
    uint64_t seed = 0x0139408DCBBF7A44ULL;
    if (!lua_isnoneornil(L, 1))
        seed = check_seed(L, 1);
    rng_t *r = (rng_t *)lua_newuserdatauv(L, sizeof(rng_t), 0);
    rng_seed(r, seed);
    luaL_setmetatable(L, RNG_TNAME);
    return 1;
}

static int m_random(lua_State *L) { return push_random(L, check_rng(L), 2); }
static int m_randomNormal(lua_State *L) { return push_normal(L, check_rng(L), 2); }
static int m_getSeed(lua_State *L) { return push_seed(L, check_rng(L)->seed); }
static int m_getState(lua_State *L) { return push_state(L, check_rng(L)); }

static int m_setSeed(lua_State *L)
{
    rng_t *r = check_rng(L);
    rng_seed(r, check_seed(L, 2));
    return 0;
}

static int m_setState(lua_State *L)
{
    set_state(L, check_rng(L), 2);
    return 0;
}

static int m_release(lua_State *L)
{
    check_rng(L);
    lua_pushboolean(L, 0);      // nothing to free early; memory is GC-owned
    return 1;
}

static const luaL_Reg rng_methods[] = {
    { "random", m_random },
    { "randomNormal", m_randomNormal },
    { "setSeed", m_setSeed },
    { "getSeed", m_getSeed },
    { "setState", m_setState },
    { "getState", m_getState },
    { "release", m_release },
    { NULL, NULL }
};

// --- noise (S. Gustavson, public domain) ----------------------------------------

static const uint8_t perm[512] = {
    151,160,137,91,90,15,131,13,201,95,96,53,194,233,7,225,140,36,103,30,69,
    142,8,99,37,240,21,10,23,190,6,148,247,120,234,75,0,26,197,62,94,252,219,
    203,117,35,11,32,57,177,33,88,237,149,56,87,174,20,125,136,171,168,68,175,
    74,165,71,134,139,48,27,166,77,146,158,231,83,111,229,122,60,211,133,230,
    220,105,92,41,55,46,245,40,244,102,143,54,65,25,63,161,1,216,80,73,209,76,
    132,187,208,89,18,169,200,196,135,130,116,188,159,86,164,100,109,198,173,
    186,3,64,52,217,226,250,124,123,5,202,38,147,118,126,255,82,85,212,207,206,
    59,227,47,16,58,17,182,189,28,42,223,183,170,213,119,248,152,2,44,154,163,
    70,221,153,101,155,167,43,172,9,129,22,39,253,19,98,108,110,79,113,224,232,
    178,185,112,104,218,246,97,228,251,34,242,193,238,210,144,12,191,179,162,
    241,81,51,145,235,249,14,239,107,49,192,214,31,181,199,106,157,184,84,204,
    176,115,121,50,45,127,4,150,254,138,236,205,93,222,114,67,29,24,72,243,141,
    128,195,78,66,215,61,156,180,
    151,160,137,91,90,15,131,13,201,95,96,53,194,233,7,225,140,36,103,30,69,
    142,8,99,37,240,21,10,23,190,6,148,247,120,234,75,0,26,197,62,94,252,219,
    203,117,35,11,32,57,177,33,88,237,149,56,87,174,20,125,136,171,168,68,175,
    74,165,71,134,139,48,27,166,77,146,158,231,83,111,229,122,60,211,133,230,
    220,105,92,41,55,46,245,40,244,102,143,54,65,25,63,161,1,216,80,73,209,76,
    132,187,208,89,18,169,200,196,135,130,116,188,159,86,164,100,109,198,173,
    186,3,64,52,217,226,250,124,123,5,202,38,147,118,126,255,82,85,212,207,206,
    59,227,47,16,58,17,182,189,28,42,223,183,170,213,119,248,152,2,44,154,163,
    70,221,153,101,155,167,43,172,9,129,22,39,253,19,98,108,110,79,113,224,232,
    178,185,112,104,218,246,97,228,251,34,242,193,238,210,144,12,191,179,162,
    241,81,51,145,235,249,14,239,107,49,192,214,31,181,199,106,157,184,84,204,
    176,115,121,50,45,127,4,150,254,138,236,205,93,222,114,67,29,24,72,243,141,
    128,195,78,66,215,61,156,180,
};

static inline int fastfloor(float x)
{
    return x > 0 ? (int)x : (int)x - 1;
}

static float grad1(int hash, float x)
{
    int h = hash & 15;
    float g = 1.0f + (float)(h & 7);
    if (h & 8)
        g = -g;
    return g * x;
}

static float grad2(int hash, float x, float y)
{
    int h = hash & 7;
    float u = h < 4 ? x : y;
    float v = h < 4 ? y : x;
    return ((h & 1) ? -u : u) + ((h & 2) ? -2.0f * v : 2.0f * v);
}

static float grad3(int hash, float x, float y, float z)
{
    int h = hash & 15;
    float u = h < 8 ? x : y;
    float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}

static float simplex1(float x)
{
    int i0 = fastfloor(x);
    int i1 = i0 + 1;
    float x0 = x - (float)i0;
    float x1 = x0 - 1.0f;
    float t0 = 1.0f - x0 * x0;
    t0 *= t0;
    float n0 = t0 * t0 * grad1(perm[i0 & 0xff], x0);
    float t1 = 1.0f - x1 * x1;
    t1 *= t1;
    float n1 = t1 * t1 * grad1(perm[i1 & 0xff], x1);
    return 0.395f * (n0 + n1);
}

static float simplex2(float x, float y)
{
    const float F2 = 0.366025403f;      // (sqrt(3) - 1) / 2
    const float G2 = 0.211324865f;      // (3 - sqrt(3)) / 6
    float s = (x + y) * F2;
    int i = fastfloor(x + s), j = fastfloor(y + s);
    float t = (float)(i + j) * G2;
    float x0 = x - ((float)i - t), y0 = y - ((float)j - t);
    int i1 = x0 > y0 ? 1 : 0, j1 = x0 > y0 ? 0 : 1;
    float x1 = x0 - (float)i1 + G2, y1 = y0 - (float)j1 + G2;
    float x2 = x0 - 1.0f + 2.0f * G2, y2 = y0 - 1.0f + 2.0f * G2;
    int ii = i & 0xff, jj = j & 0xff;
    float n0 = 0, n1 = 0, n2 = 0;
    float t0 = 0.5f - x0 * x0 - y0 * y0;
    if (t0 >= 0.0f)
    {
        t0 *= t0;
        n0 = t0 * t0 * grad2(perm[ii + perm[jj]], x0, y0);
    }
    float t1 = 0.5f - x1 * x1 - y1 * y1;
    if (t1 >= 0.0f)
    {
        t1 *= t1;
        n1 = t1 * t1 * grad2(perm[ii + i1 + perm[jj + j1]], x1, y1);
    }
    float t2 = 0.5f - x2 * x2 - y2 * y2;
    if (t2 >= 0.0f)
    {
        t2 *= t2;
        n2 = t2 * t2 * grad2(perm[ii + 1 + perm[jj + 1]], x2, y2);
    }
    return 40.0f * (n0 + n1 + n2);
}

static inline float fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static inline float lerp(float t, float a, float b)
{
    return a + t * (b - a);
}

static float perlin3(float x, float y, float z)
{
    int ix0 = fastfloor(x), iy0 = fastfloor(y), iz0 = fastfloor(z);
    float fx0 = x - (float)ix0, fy0 = y - (float)iy0, fz0 = z - (float)iz0;
    float fx1 = fx0 - 1.0f, fy1 = fy0 - 1.0f, fz1 = fz0 - 1.0f;
    int ix1 = (ix0 + 1) & 0xff, iy1 = (iy0 + 1) & 0xff, iz1 = (iz0 + 1) & 0xff;
    ix0 &= 0xff; iy0 &= 0xff; iz0 &= 0xff;
    float r = fade(fz0), t = fade(fy0), s = fade(fx0);

    float nxy0 = grad3(perm[ix0 + perm[iy0 + perm[iz0]]], fx0, fy0, fz0);
    float nxy1 = grad3(perm[ix0 + perm[iy0 + perm[iz1]]], fx0, fy0, fz1);
    float nx0 = lerp(r, nxy0, nxy1);
    nxy0 = grad3(perm[ix0 + perm[iy1 + perm[iz0]]], fx0, fy1, fz0);
    nxy1 = grad3(perm[ix0 + perm[iy1 + perm[iz1]]], fx0, fy1, fz1);
    float nx1 = lerp(r, nxy0, nxy1);
    float n0 = lerp(t, nx0, nx1);

    nxy0 = grad3(perm[ix1 + perm[iy0 + perm[iz0]]], fx1, fy0, fz0);
    nxy1 = grad3(perm[ix1 + perm[iy0 + perm[iz1]]], fx1, fy0, fz1);
    nx0 = lerp(r, nxy0, nxy1);
    nxy0 = grad3(perm[ix1 + perm[iy1 + perm[iz0]]], fx1, fy1, fz0);
    nxy1 = grad3(perm[ix1 + perm[iy1 + perm[iz1]]], fx1, fy1, fz1);
    nx1 = lerp(r, nxy0, nxy1);
    float n1 = lerp(t, nx0, nx1);

    return 0.936f * lerp(s, n0, n1);
}

// noise(x [, y [, z]]) in [0, 1].
static int l_noise(lua_State *L)
{
    int n = lua_gettop(L);
    float x = (float)luaL_checknumber(L, 1);
    float v;
    if (n == 1)
        v = simplex1(x);
    else if (n == 2)
        v = simplex2(x, (float)luaL_checknumber(L, 2));
    else if (n == 3)
        v = perlin3(x, (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3));
    else
        return luaL_error(L, "love.math.noise: 4D noise is not supported on love-nds (1 to 3 dimensions)");
    lua_pushnumber(L, (lua_Number)(v * 0.5f + 0.5f));
    return 1;
}

// --- colour helpers -------------------------------------------------------------

static lua_Number clamp01(lua_Number v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

static int l_colorFromBytes(lua_State *L)
{
    int n = lua_istable(L, 1) ? 4 : (lua_gettop(L) < 4 ? 3 : 4);
    for (int i = 0; i < n; i++)
    {
        lua_Number v;
        if (lua_istable(L, 1))
        {
            lua_rawgeti(L, 1, i + 1);
            if (i == 3 && lua_isnil(L, -1))
            {
                lua_pop(L, 1);
                n = 3;
                break;
            }
            v = luaL_checknumber(L, -1);
            lua_pop(L, 1);
        }
        else
            v = luaL_checknumber(L, i + 1);
        lua_pushnumber(L, clamp01(v / 255));
    }
    return n;
}

static int l_colorToBytes(lua_State *L)
{
    int n = lua_istable(L, 1) ? 4 : (lua_gettop(L) < 4 ? 3 : 4);
    for (int i = 0; i < n; i++)
    {
        lua_Number v;
        if (lua_istable(L, 1))
        {
            lua_rawgeti(L, 1, i + 1);
            if (i == 3 && lua_isnil(L, -1))
            {
                lua_pop(L, 1);
                n = 3;
                break;
            }
            v = luaL_checknumber(L, -1);
            lua_pop(L, 1);
        }
        else
            v = luaL_checknumber(L, i + 1);
        lua_pushinteger(L, (lua_Integer)floor(clamp01(v) * 255 + 0.5));
    }
    return n;
}

static float g2l(float c)
{
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float l2g(float c)
{
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static int convert_colors(lua_State *L, float (*fn)(float))
{
    int n = lua_istable(L, 1) ? (int)luaL_len(L, 1) : lua_gettop(L);
    if (n > 4)
        n = 4;
    for (int i = 0; i < n; i++)
    {
        lua_Number v;
        if (lua_istable(L, 1))
        {
            lua_rawgeti(L, 1, i + 1);
            v = luaL_checknumber(L, -1);
            lua_pop(L, 1);
        }
        else
            v = luaL_checknumber(L, i + 1);
        // Alpha is linear in both spaces.
        lua_pushnumber(L, i == 3 ? v : (lua_Number)fn((float)v));
    }
    return n;
}

static int l_gammaToLinear(lua_State *L) { return convert_colors(L, g2l); }
static int l_linearToGamma(lua_State *L) { return convert_colors(L, l2g); }

// isConvex(vertices) / isConvex(x1, y1, x2, y2, ...)
static int l_isConvex(lua_State *L)
{
    bool tbl = lua_istable(L, 1);
    int n = (tbl ? (int)luaL_len(L, 1) : lua_gettop(L)) / 2;
    if (n < 3)
    {
        lua_pushboolean(L, 0);
        return 1;
    }
    int sign = 0;
    for (int i = 0; i < n; i++)
    {
        lua_Number p[6];
        for (int k = 0; k < 3; k++)
        {
            int vi = (i + k) % n;
            for (int c = 0; c < 2; c++)
            {
                if (tbl)
                {
                    lua_rawgeti(L, 1, 2 * vi + c + 1);
                    p[2 * k + c] = luaL_checknumber(L, -1);
                    lua_pop(L, 1);
                }
                else
                    p[2 * k + c] = luaL_checknumber(L, 2 * vi + c + 1);
            }
        }
        lua_Number cross = (p[2] - p[0]) * (p[5] - p[3]) - (p[3] - p[1]) * (p[4] - p[2]);
        int s = cross > 0 ? 1 : (cross < 0 ? -1 : 0);
        if (s != 0)
        {
            if (sign != 0 && s != sign)
            {
                lua_pushboolean(L, 0);
                return 1;
            }
            sign = s;
        }
    }
    lua_pushboolean(L, 1);
    return 1;
}

static const luaL_Reg math_fns[] = {
    { "random", l_random },
    { "randomNormal", l_randomNormal },
    { "setRandomSeed", l_setRandomSeed },
    { "getRandomSeed", l_getRandomSeed },
    { "setRandomState", l_setRandomState },
    { "getRandomState", l_getRandomState },
    { "newRandomGenerator", l_newRandomGenerator },
    { "noise", l_noise },
    { "colorFromBytes", l_colorFromBytes },
    { "colorToBytes", l_colorToBytes },
    { "gammaToLinear", l_gammaToLinear },
    { "linearToGamma", l_linearToGamma },
    { "isConvex", l_isConvex },
    { NULL, NULL }
};

static const char *const math_unsupported[] = {
    "newBezierCurve", "newTransform", "compress", "decompress", NULL
};

// Lua's math.sin / math.cos: integer-arithmetic versions of sinf / cosf
// (core/fsincos.h; ~1e-8 from the exact value, libm's soft-float sinf costs
// ~30 us per call on the DS).
#if defined(LUA_FLOAT_TYPE) && LUA_FLOAT_TYPE == LUA_FLOAT_FLOAT
LNDS_HOT(lua_math_sin) static int lua_math_sin(lua_State *L)
{
    lua_pushnumber(L, lnds_sinf(luaL_checknumber(L, 1)));
    return 1;
}

LNDS_HOT(lua_math_cos) static int lua_math_cos(lua_State *L)
{
    lua_pushnumber(L, lnds_cosf(luaL_checknumber(L, 1)));
    return 1;
}

static void replace_lua_trig(lua_State *L)
{
    if (lua_getglobal(L, "math") == LUA_TTABLE)
    {
        lua_pushcfunction(L, lua_math_sin);
        lua_setfield(L, -2, "sin");
        lua_pushcfunction(L, lua_math_cos);
        lua_setfield(L, -2, "cos");
    }
    lua_pop(L, 1);
}
#else
static void replace_lua_trig(lua_State *L)
{
    (void)L;                    // double numbers: keep libm's
}
#endif

void lnds_open_math(lua_State *L)
{
    replace_lua_trig(L);
    lnds_new_class(L, RNG_TNAME, rng_methods, NULL);
    lua_pop(L, 1);
    // LÖVE seeds the global generator at startup.
    rng_seed(&global_rng, (uint64_t)time(NULL));
    lnds_register(L, "math", math_fns, math_unsupported);
}
