// SPDX-License-Identifier: Zlib
//
// love-nds: love.sound and SoundData.
//
// SoundData is mono PCM, 8 or 16 bit, held inside the Lua userdata (so it
// counts against the Lua heap). It is what RecordingDevice:getData() returns
// and what love.audio.newSource(soundData) plays. Decoders are not supported:
// music streams are WavPack files that the ARM7 decodes (docs/08-audio.md).

#include <stdio.h>
#include <string.h>

#include "audio/audio.h"
#include "fs/fs.h"
#include "lnds/lbind.h"

#define MAX_BYTES   (16u * 1024u * 1024u)

lnds_sounddata_t *lnds_sounddata_push(lua_State *L, uint32_t count, uint32_t rate, int bits)
{
    size_t bytes = (size_t)count * (size_t)(bits / 8);
    lnds_sounddata_t *d = (lnds_sounddata_t *)lua_newuserdatauv(L, sizeof(*d) + bytes, 0);
    memset(d, 0, sizeof(*d) + bytes);
    d->count = count;
    d->rate = rate;
    d->bits = (uint8_t)bits;
    d->channels = 1;
    luaL_setmetatable(L, LNDS_SOUNDDATA_TNAME);
    return d;
}

lnds_sounddata_t *lnds_sounddata_test(lua_State *L, int idx)
{
    lnds_sounddata_t *d = (lnds_sounddata_t *)luaL_testudata(L, idx, LNDS_SOUNDDATA_TNAME);
    if (d != NULL && d->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return d;
}

static lnds_sounddata_t *check_sd(lua_State *L, int idx)
{
    lnds_sounddata_t *d = (lnds_sounddata_t *)luaL_checkudata(L, idx, LNDS_SOUNDDATA_TNAME);
    if (d->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return d;
}

static int check_bits(lua_State *L, int idx, int def)
{
    lua_Integer b = luaL_optinteger(L, idx, def);
    if (b != 8 && b != 16)
        luaL_error(L, "Invalid bit depth: %d", (int)b);
    return (int)b;
}

static void check_channels(lua_State *L, int idx)
{
    lua_Integer c = luaL_optinteger(L, idx, 1);
    if (c != 1)
        luaL_error(L, "love-nds SoundData is mono only (channels must be 1, got %d)", (int)c);
}

static uint32_t check_rate(lua_State *L, int idx, lua_Integer def)
{
    lua_Integer r = luaL_optinteger(L, idx, def);
    if (r < 1 || r > 192000)
        luaL_error(L, "Invalid sample rate: %d", (int)r);
    return (uint32_t)r;
}

// love.sound.newSoundData(filename) or newSoundData(samples, rate, bits, channels)
static int l_newSoundData(lua_State *L)
{
    if (lua_type(L, 1) == LUA_TSTRING)
    {
        const char *name = lua_tostring(L, 1);
        char norm[LNDS_FS_PATH_MAX], path[LNDS_FS_PATH_MAX + 8];
        if (!lnds_fs_normalize(name, norm, sizeof(norm)))
            return luaL_error(L, "Could not open file %s. Does not exist.", name);
        // lovends writes "<name>.wav" next to an ogg/mp3/flac effect.
        lnds_fs_info_t info;
        snprintf(path, sizeof(path), "%s.wav", norm);
        if (!(lnds_fs_info(path, &info) && info.type == LNDS_FS_FILE))
            snprintf(path, sizeof(path), "%s", norm);
        if (!(lnds_fs_info(path, &info) && info.type == LNDS_FS_FILE))
            return luaL_error(L, "Could not open file %s. Does not exist.", name);
        const char *err = NULL;
        lnds_sample_t *s = lnds_sample_load(path, &err);
        if (s == NULL)
            return luaL_error(L, "Could not decode %s: %s (love-nds decodes WAV files only)", name, err);
        int bits = s->format == LNDS_FMT_PCM16 ? 16 : 8;
        lnds_sounddata_t *d = lnds_sounddata_push(L, s->frames, s->rate, bits);
        memcpy(d->data, s->data, (size_t)s->frames * (size_t)(bits / 8));
        lnds_sample_unref(s);
        return 1;
    }
    if (luaL_testudata(L, 1, "Decoder") != NULL)
        return luaL_error(L, "love.sound.newSoundData: Decoders are not supported on love-nds");

    lua_Integer count = luaL_checkinteger(L, 1);
    uint32_t rate = check_rate(L, 2, 44100);
    int bits = check_bits(L, 3, 16);
    check_channels(L, 4);
    if (count <= 0)
        return luaL_error(L, "Invalid sample count: %d", (int)count);
    if ((uint64_t)count * (uint64_t)(bits / 8) > MAX_BYTES)
        return luaL_error(L, "love.sound.newSoundData: %d samples is too large for the DS", (int)count);
    lnds_sounddata_push(L, (uint32_t)count, rate, bits);
    return 1;
}

// --- SoundData methods ----------------------------------------------------------------

static int m_getSampleCount(lua_State *L)
{
    lua_pushinteger(L, check_sd(L, 1)->count);
    return 1;
}

static int m_getSampleRate(lua_State *L)
{
    lua_pushinteger(L, check_sd(L, 1)->rate);
    return 1;
}

static int m_getBitDepth(lua_State *L)
{
    lua_pushinteger(L, check_sd(L, 1)->bits);
    return 1;
}

static int m_getChannelCount(lua_State *L)
{
    lua_pushinteger(L, check_sd(L, 1)->channels);
    return 1;
}

static int m_getDuration(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    lua_pushnumber(L, (lua_Number)d->count / (lua_Number)d->rate);
    return 1;
}

static int m_getSize(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    lua_pushinteger(L, (lua_Integer)d->count * (d->bits / 8));
    return 1;
}

// Sample index (0-based) and the value's argument position, for
// getSample(i), getSample(i, channel), setSample(i, v), setSample(i, channel, v).
static uint32_t check_index(lua_State *L, lnds_sounddata_t *d)
{
    lua_Integer i = luaL_checkinteger(L, 2);
    if (i < 0 || (uint64_t)i >= d->count)
        luaL_error(L, "Attempt to access SoundData out of bounds.");
    return (uint32_t)i;
}

static void check_channel_arg(lua_State *L, int idx)
{
    lua_Integer c = luaL_checkinteger(L, idx);
    if (c != 1)
        luaL_error(L, "Attempt to access SoundData out of bounds.");
}

static int m_getSample(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    uint32_t i = check_index(L, d);
    if (!lua_isnoneornil(L, 3))
        check_channel_arg(L, 3);
    if (d->bits == 16)
        lua_pushnumber(L, (lua_Number)d->data[i] / 32767);
    else
        lua_pushnumber(L, (lua_Number)((const int8_t *)d->data)[i] / 127);
    return 1;
}

static int m_setSample(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    uint32_t i = check_index(L, d);
    int vidx = 3;
    if (lua_gettop(L) >= 4)
    {
        check_channel_arg(L, 3);
        vidx = 4;
    }
    lua_Number v = luaL_checknumber(L, vidx);
    v = v < -1 ? -1 : (v > 1 ? 1 : v);
    if (d->bits == 16)
        d->data[i] = (int16_t)(v * 32767);
    else
        ((int8_t *)d->data)[i] = (int8_t)(v * 127);
    return 0;
}

// getString(): the raw samples as LÖVE stores them (16-bit signed little
// endian, 8-bit unsigned).
static int m_getString(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    if (d->bits == 16)
    {
        lua_pushlstring(L, (const char *)d->data, (size_t)d->count * 2);
        return 1;
    }
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, d->count);
    const int8_t *s = (const int8_t *)d->data;
    for (uint32_t i = 0; i < d->count; i++)
        p[i] = (char)(uint8_t)(s[i] + 128);
    luaL_pushresultsize(&b, d->count);
    return 1;
}

static int m_clone(lua_State *L)
{
    lnds_sounddata_t *d = check_sd(L, 1);
    lnds_sounddata_t *c = lnds_sounddata_push(L, d->count, d->rate, d->bits);
    memcpy(c->data, d->data, (size_t)d->count * (d->bits / 8));
    return 1;
}

static int m_release(lua_State *L)
{
    lnds_sounddata_t *d = (lnds_sounddata_t *)luaL_checkudata(L, 1, LNDS_SOUNDDATA_TNAME);
    lua_pushboolean(L, !d->released);
    d->released = 1;
    return 1;
}

static const luaL_Reg sd_methods[] = {
    { "getSampleCount", m_getSampleCount },
    { "getSampleRate", m_getSampleRate },
    { "getBitDepth", m_getBitDepth },
    { "getChannelCount", m_getChannelCount },
    { "getChannels", m_getChannelCount },       // LÖVE 0.10 name
    { "getDuration", m_getDuration },
    { "getSize", m_getSize },
    { "getSample", m_getSample },
    { "setSample", m_setSample },
    { "getString", m_getString },
    { "clone", m_clone },
    { "release", m_release },
    { NULL, NULL }
};

static const char *const sd_parents[] = { "Data", NULL };
static const char *const sd_unsupported[] = { "getPointer", "getFFIPointer", NULL };

static const luaL_Reg sound_fns[] = {
    { "newSoundData", l_newSoundData },
    { NULL, NULL }
};

static const char *const sound_unsupported[] = { "newDecoder", NULL };

void lnds_open_sound(lua_State *L)
{
    lnds_new_class(L, LNDS_SOUNDDATA_TNAME, sd_methods, sd_parents);
    lnds_register_unsupported(L, "SoundData:", sd_unsupported);
    lua_pop(L, 1);
    lnds_register(L, "sound", sound_fns, sound_unsupported);
}
