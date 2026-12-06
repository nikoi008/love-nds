// SPDX-License-Identifier: Zlib
//
// love-nds: love.filesystem (read-only game files).
//
// The game's files come from NitroFS (fs/fs.c). lines() and newFile() are in
// the Lua prelude, on top of read() and getInfo().
//
// Saving: the save directory is <SD>/love/data/<identity>/ (fs.c). Like in
// LÖVE it is searched before the game files, so a saved file hides a
// packaged one of the same name. With no SD card write/append/remove/
// createDirectory return false plus a message, LÖVE's own failure
// convention, so games that handle a failed save keep running.

#include <string.h>

#include "fs/fs.h"
#include "lnds/lbind.h"

static char identity[64];

// Lookups that see the save directory first, then the game files.
static bool any_info(const char *path, lnds_fs_info_t *info)
{
    return lnds_save_info(path, info) || lnds_fs_info(path, info);
}

static FILE *any_open(const char *path)
{
    FILE *f = lnds_save_open(path);
    return f != NULL ? f : lnds_fs_open(path);
}

static int push_fail(lua_State *L, const char *msg)
{
    lua_pushnil(L);
    lua_pushstring(L, msg);
    return 2;
}

// read([container,] name [, size]) -> contents, size | nil, error
static int l_read(lua_State *L)
{
    int a = 1;
    if (lua_gettop(L) >= 2 && lua_type(L, 2) == LUA_TSTRING)
    {
        const char *container = luaL_checkstring(L, 1);
        if (strcmp(container, "data") == 0)
            return luaL_error(L, "love.filesystem.read: FileData is not supported on love-nds (use \"string\")");
        if (strcmp(container, "string") != 0)
            return luaL_error(L, "Invalid container type: %s", container);
        a = 2;
    }
    const char *name = luaL_checkstring(L, a);
    lua_Integer want = luaL_optinteger(L, a + 1, -1);

    FILE *f = any_open(name);
    if (f == NULL)
    {
        lua_pushnil(L);
        lua_pushfstring(L, "Could not open file %s. Does not exist.", name);
        return 2;
    }
    if (fseek(f, 0, SEEK_END) != 0)
    {
        fclose(f);
        return push_fail(L, "Could not determine file size.");
    }
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0)
    {
        fclose(f);
        return push_fail(L, "Could not determine file size.");
    }
    size_t n = (size_t)size;
    if (want >= 0 && (size_t)want < n)
        n = (size_t)want;

    luaL_Buffer b;
    char *dst = luaL_buffinitsize(L, &b, n);
    size_t got = n > 0 ? fread(dst, 1, n, f) : 0;
    fclose(f);
    luaL_pushresultsize(&b, got);
    lua_pushinteger(L, (lua_Integer)got);
    return 2;
}

static int l_getInfo(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    int tidx = 0;
    const char *filter = NULL;
    if (lua_type(L, 2) == LUA_TSTRING)
    {
        filter = lua_tostring(L, 2);
        if (lua_istable(L, 3))
            tidx = 3;
    }
    else if (lua_istable(L, 2))
    {
        tidx = 2;
    }

    lnds_fs_info_t info;
    if (!any_info(path, &info))
    {
        lua_pushnil(L);
        return 1;
    }
    const char *type = info.type == LNDS_FS_DIR ? "directory" : "file";
    if (filter != NULL && strcmp(filter, type) != 0)
    {
        lua_pushnil(L);
        return 1;
    }

    if (tidx)
        lua_pushvalue(L, tidx);
    else
        lua_createtable(L, 0, 3);
    lua_pushstring(L, type);
    lua_setfield(L, -2, "type");
    if (info.size >= 0)
        lua_pushinteger(L, (lua_Integer)info.size);
    else
        lua_pushnil(L);
    lua_setfield(L, -2, "size");
    if (info.modtime >= 0)
        lua_pushinteger(L, (lua_Integer)info.modtime);
    else
        lua_pushnil(L);
    lua_setfield(L, -2, "modtime");
    return 1;
}

static bool is_type(const char *path, lnds_fs_type_t t)
{
    lnds_fs_info_t info;
    return any_info(path, &info) && (t == LNDS_FS_NONE || info.type == t);
}

static int l_exists(lua_State *L)
{
    lua_pushboolean(L, is_type(luaL_checkstring(L, 1), LNDS_FS_NONE));
    return 1;
}

static int l_isFile(lua_State *L)
{
    lua_pushboolean(L, is_type(luaL_checkstring(L, 1), LNDS_FS_FILE));
    return 1;
}

static int l_isDirectory(lua_State *L)
{
    lua_pushboolean(L, is_type(luaL_checkstring(L, 1), LNDS_FS_DIR));
    return 1;
}

static int l_getSize(lua_State *L)
{
    lnds_fs_info_t info;
    const char *path = luaL_checkstring(L, 1);
    if (!any_info(path, &info) || info.type != LNDS_FS_FILE)
        return luaL_error(L, "Could not determine file size.");
    lua_pushinteger(L, (lua_Integer)info.size);
    return 1;
}

static int l_getLastModified(lua_State *L)
{
    lnds_fs_info_t info;
    const char *path = luaL_checkstring(L, 1);
    if (!any_info(path, &info) || info.modtime < 0)
        return push_fail(L, "Could not determine file modification date.");
    lua_pushinteger(L, (lua_Integer)info.modtime);
    return 1;
}

typedef struct
{
    lua_State *L;
    lua_Integer n;
} list_ctx_t;

// Stack: result table at -2, set of names seen at -1. A name that exists in
// both the save directory and the game is listed once.
static void add_item(const char *name, void *ud)
{
    list_ctx_t *c = (list_ctx_t *)ud;
    lua_getfield(c->L, -1, name);
    bool seen = !lua_isnil(c->L, -1);
    lua_pop(c->L, 1);
    if (seen)
        return;
    lua_pushboolean(c->L, 1);
    lua_setfield(c->L, -2, name);
    lua_pushstring(c->L, name);
    lua_rawseti(c->L, -3, ++c->n);
}

static int l_getDirectoryItems(lua_State *L)
{
    const char *dir = luaL_checkstring(L, 1);
    lua_newtable(L);
    lua_newtable(L);                        // names already listed
    list_ctx_t c = { L, 0 };
    lnds_save_list(dir, add_item, &c);      // missing directory: nothing
    lnds_fs_list(dir, add_item, &c);
    lua_pop(L, 1);
    // Sorted overall, as the game-only listing was.
    lua_getglobal(L, "table");
    lua_getfield(L, -1, "sort");
    lua_remove(L, -2);
    lua_pushvalue(L, -2);
    lua_call(L, 1, 0);
    return 1;
}

// load(name) -> chunk | nil, error. The chunk name is the LÖVE path, so
// error messages read "main.lua:12: ..." as in LÖVE.
static int l_load(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_settop(L, 1);
    lua_pushcfunction(L, l_read);
    lua_pushvalue(L, 1);
    lua_call(L, 1, 2);
    if (lua_isnil(L, -2))
        return 2;                           // nil, message
    size_t len;
    const char *src = lua_tolstring(L, -2, &len);
    lua_pushfstring(L, "@%s", name);
    int rc = luaL_loadbufferx(L, src, len, lua_tostring(L, -1), "bt");
    if (rc != LUA_OK)
    {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    return 1;
}

static int l_setIdentity(lua_State *L)
{
    const char *id = luaL_checkstring(L, 1);
    strncpy(identity, id, sizeof(identity) - 1);
    identity[sizeof(identity) - 1] = '\0';
    lnds_save_set_identity(identity);
    return 0;
}

static int l_getIdentity(lua_State *L)
{
    lua_pushstring(L, identity);
    return 1;
}

static int l_empty(lua_State *L)
{
    lua_pushliteral(L, "");
    return 1;
}

static int l_root(lua_State *L)
{
    lua_pushliteral(L, "/");
    return 1;
}

static int l_true(lua_State *L)
{
    lua_pushboolean(L, 1);
    return 1;
}

static int l_false(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

static int l_nothing(lua_State *L)
{
    (void)L;
    return 0;
}

static int l_getRealDirectory(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    if (!is_type(path, LNDS_FS_NONE))
        return push_fail(L, "File does not exist.");
    lua_pushliteral(L, "/");
    return 1;
}

static int save_fail(lua_State *L, const char *msg)
{
    lua_pushboolean(L, 0);
    lua_pushstring(L, msg);
    return 2;
}

// write/append(name, data [, size]) -> true | false, error
static int write_impl(lua_State *L, bool append)
{
    const char *name = luaL_checkstring(L, 1);
    size_t len;
    const char *data;
    if (lua_type(L, 2) == LUA_TSTRING)
        data = lua_tolstring(L, 2, &len);
    else if (lua_isnumber(L, 2))
        data = lua_tolstring(L, 2, &len);
    else
        return luaL_error(L, "love-nds: only strings can be written (FileData is not supported)");
    lua_Integer want = luaL_optinteger(L, 3, -1);
    if (want >= 0 && (size_t)want < len)
        len = (size_t)want;

    const char *err = "Could not open file for writing.";
    FILE *f = lnds_save_open_write(name, append, &err);
    if (f == NULL)
        return save_fail(L, err);
    size_t put = len > 0 ? fwrite(data, 1, len, f) : 0;
    int rc = fclose(f);                     // flushes: errors show up here
    if (put != len || rc != 0)
        return save_fail(L, "Could not write data (is the SD card full?).");
    lua_pushboolean(L, 1);
    return 1;
}

static int l_write(lua_State *L)
{
    return write_impl(L, false);
}

static int l_append(lua_State *L)
{
    return write_impl(L, true);
}

static int l_remove(lua_State *L)
{
    const char *err = "Could not remove.";
    if (!lnds_save_remove(luaL_checkstring(L, 1), &err))
        return save_fail(L, err);
    lua_pushboolean(L, 1);
    return 1;
}

static int l_createDirectory(lua_State *L)
{
    const char *err = "Could not create directory.";
    if (!lnds_save_mkdir(luaL_checkstring(L, 1), &err))
        return save_fail(L, err);
    lua_pushboolean(L, 1);
    return 1;
}

static int l_getSaveDirectory(lua_State *L)
{
    lua_pushstring(L, lnds_save_dir());     // "" without an SD card
    return 1;
}

static const luaL_Reg fs_fns[] = {
    { "read", l_read },
    { "getInfo", l_getInfo },
    { "exists", l_exists },
    { "isFile", l_isFile },
    { "isDirectory", l_isDirectory },
    { "getSize", l_getSize },
    { "getLastModified", l_getLastModified },
    { "getDirectoryItems", l_getDirectoryItems },
    { "load", l_load },
    { "setIdentity", l_setIdentity },
    { "getIdentity", l_getIdentity },
    { "getSaveDirectory", l_getSaveDirectory },
    { "getAppdataDirectory", l_empty },
    { "getUserDirectory", l_empty },
    { "getWorkingDirectory", l_root },
    { "getSource", l_root },
    { "getSourceBaseDirectory", l_root },
    { "getRealDirectory", l_getRealDirectory },
    { "isFused", l_true },
    { "areSymlinksEnabled", l_false },
    { "setSymlinksEnabled", l_nothing },
    { "mount", l_false },
    { "unmount", l_false },
    { "write", l_write },
    { "append", l_append },
    { "remove", l_remove },
    { "createDirectory", l_createDirectory },
    { NULL, NULL }
};

static const char *const fs_unsupported[] = { "newFileData", NULL };

void lnds_open_filesystem(lua_State *L)
{
    strcpy(identity, "lovends");
    lnds_save_set_identity(identity);
    lnds_register(L, "filesystem", fs_fns, fs_unsupported);
}
