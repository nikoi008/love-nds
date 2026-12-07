// SPDX-License-Identifier: Zlib
//
// love-nds: binding helpers.

#include <string.h>

#include "core/fixconv.h"
#include "core/hot.h"
#include "lnds/lbind.h"

#define FIX_LIMIT   ((lua_Number)32767)

static inline lnds_fix16 tofix(lua_Number v)
{
#if defined(LUA_FLOAT_TYPE) && LUA_FLOAT_TYPE == LUA_FLOAT_FLOAT
    // float32 numbers (the DS build): integer-only conversion, no soft-float.
    return lnds_f32_to_fix16(v);
#else
    if (!(v == v))
        return 0;                           // NaN
    if (v > FIX_LIMIT)
        return (lnds_fix16)32767 * LNDS_FIX16_ONE;
    if (v < -FIX_LIMIT)
        return -(lnds_fix16)32767 * LNDS_FIX16_ONE;
    return (lnds_fix16)(v * (lua_Number)LNDS_FIX16_ONE);
#endif
}

static inline lnds_fix16 int_tofix(lua_Integer i)
{
    if (i > 32767) i = 32767;
    if (i < -32767) i = -32767;
    return (lnds_fix16)(i * LNDS_FIX16_ONE);
}

lnds_fix16 lnds_tofix(lua_Number v)
{
    return tofix(v);
}

// lua_lnds_tonumbers only takes positive (absolute) stack indices. Bindings
// also pass relative ones (-1: a value just pushed, e.g. a table element
// from lua_rawgeti): those are made absolute here. Pseudo-indices (upvalues,
// the registry) give 0, which means "use the ordinary path".
static inline int abs_index(lua_State *L, int idx)
{
    if (idx > 0)
        return idx;
    if (idx > LUA_REGISTRYINDEX)
        return lua_gettop(L) + idx + 1;
    return 0;
}

// Integers are clamped to +-32767, floats converted by tofix (the same
// values for integral floats). The argument's own type is read, so a float
// argument costs no float-to-integer test (that is a soft-float floor).
LNDS_HOT(lnds_checkfix) lnds_fix16 lnds_checkfix(lua_State *L, int idx)
{
    lua_LndsNumber v;
    unsigned isint;
    int a = abs_index(L, idx);
    if (a > 0 && lua_lnds_tonumbers(L, a, 1, &v, &isint, NULL) == 1)
        return isint ? int_tofix(v.i) : tofix(v.n);
    return tofix(luaL_checknumber(L, idx));     // strings, errors
}

LNDS_HOT(lnds_checkfixn) void lnds_checkfixn(lua_State *L, int idx, int n, lnds_fix16 *out)
{
    lua_LndsNumber v[8];
    unsigned isint = 0;
    int a = abs_index(L, idx);
    int k = a > 0 ? lua_lnds_tonumbers(L, a, n, v, &isint, NULL) : 0;
    for (int i = 0; i < k; i++)
        out[i] = ((isint >> i) & 1) ? int_tofix(v[i].i) : tofix(v[i].n);
    for (int i = k; i < n; i++)
        out[i] = lnds_checkfix(L, a > 0 ? a + i : idx + i);
}

LNDS_HOT(lnds_optfix) lnds_fix16 lnds_optfix(lua_State *L, int idx, lnds_fix16 def)
{
    lua_LndsNumber v;
    unsigned isint;
    int a = abs_index(L, idx);
    if (a > 0 && lua_lnds_tonumbers(L, a, 1, &v, &isint, NULL) == 1)
        return isint ? int_tofix(v.i) : tofix(v.n);
    if (lua_isnoneornil(L, idx))
        return def;
    return tofix(luaL_checknumber(L, idx));     // strings, errors
}

int lnds_checkint_clamped(lua_State *L, int idx)
{
    int isint;
    lua_Integer i = lua_tointegerx(L, idx, &isint);
    if (isint)
        return (int)i;                      // lua_Integer is 32-bit here
    lua_Number v = luaL_checknumber(L, idx);
    if (!(v == v))
        return 0;
    if (v > (lua_Number)1e9) return 1000000000;
    if (v < (lua_Number)-1e9) return -1000000000;
    return (int)v;
}

static int unsupported_fn(lua_State *L)
{
    return luaL_error(L, "%s is not supported on love-nds (see docs/05-api.md)",
                      lua_tostring(L, lua_upvalueindex(1)));
}

void lnds_register_unsupported(lua_State *L, const char *what_prefix,
                               const char *const *names)
{
    for (; names != NULL && *names != NULL; names++)
    {
        lua_pushfstring(L, "%s%s", what_prefix, *names);
        lua_pushcclosure(L, unsupported_fn, 1);
        lua_setfield(L, -2, *names);
    }
}

void lnds_register(lua_State *L, const char *name, const luaL_Reg *fns,
                   const char *const *unsupported)
{
    lua_newtable(L);
    if (fns != NULL)
        luaL_setfuncs(L, fns, 0);
    lua_pushfstring(L, "love.%s.", name);
    const char *prefix = lua_tostring(L, -1);
    lua_insert(L, -2);
    lnds_register_unsupported(L, prefix, unsupported);
    lua_remove(L, -2);
    lua_setfield(L, -2, name);
}

// Object:type() -> the type name
static int obj_type(lua_State *L)
{
    luaL_checkany(L, 1);
    if (!lua_getmetatable(L, 1))
        return luaL_error(L, "not a love-nds object");
    lua_getfield(L, -1, "__name");
    return 1;
}

// Object:typeOf(name) -> whether the object is of (or derives from) name
static int obj_typeOf(lua_State *L)
{
    const char *want = luaL_checkstring(L, 2);
    if (!lua_getmetatable(L, 1))
    {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_getfield(L, -1, "__typeset");
    lua_getfield(L, -1, want);
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

void lnds_new_class(lua_State *L, const char *tname, const luaL_Reg *fns,
                    const char *const *parents)
{
    if (!luaL_newmetatable(L, tname))
        return;                             // already created
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_setfuncs(L, fns, 0);
    lua_pushcfunction(L, obj_type);
    lua_setfield(L, -2, "type");
    lua_pushcfunction(L, obj_typeOf);
    lua_setfield(L, -2, "typeOf");

    // typeOf set: the type itself, "Object" and the listed parents.
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, tname);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "Object");
    for (; parents != NULL && *parents != NULL; parents++)
    {
        lua_pushboolean(L, 1);
        lua_setfield(L, -2, *parents);
    }
    lua_setfield(L, -2, "__typeset");
}
