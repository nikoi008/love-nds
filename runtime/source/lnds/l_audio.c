// SPDX-License-Identifier: Zlib
//
// love-nds: love.audio and the Source object.
//
// newSource("sfx/hit.wav") loads a WAV effect into RAM; newSource("bgm.ogg")
// finds the WavPack stream lovends made from it ("bgm.ogg.wv") and plays it
// through the ARM7 decoder. File names are resolved in this order:
// "<name>.wv", "<name>.wav", "<name>" (lovends writes the converted file
// next to the original name).

#include <ctype.h>
#include <string.h>

#include "audio/audio.h"
#include "lnds/lbind.h"

#define SRC_TNAME   "Source"

// Found by tools/lovends in the ROM image: a runtime without this string was
// built before audio existed (lovends then warns when a game has sounds).
__attribute__((used)) static const char lnds_audio_marker[] = "LNDS-AUDIO-1";
static const char *volatile lnds_audio_marker_ref;

typedef struct
{
    lnds_asrc_t a;              // first member: its address identifies the Source
    lua_Number volume, pitch, pan;
    lua_Number pos[3];
    bool released;
} source_t;

static int srcmap_ref = LUA_NOREF;      // weak table: &source_t.a -> userdata
static lua_Number master_volume = 1;

// --- helpers --------------------------------------------------------------------

static source_t *check_source(lua_State *L, int idx)
{
    source_t *s = (source_t *)luaL_checkudata(L, idx, SRC_TNAME);
    if (s->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return s;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// Push the parameters held as Lua numbers into the core and the hardware.
static void apply(source_t *s)
{
    s->a.volume = (uint8_t)clampi((int)(s->volume * 127 + (lua_Number)0.5), 0, 127);
    s->a.pan = (uint8_t)clampi((int)((s->pan + 1) * (lua_Number)63.5), 0, 127);
    s->a.pitch = (uint32_t)clampi((int)(s->pitch * 1024), 16, 16384);
    lnds_asrc_update_params(&s->a);
}

static bool has_ext(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    if (n < e)
        return false;
    for (size_t i = 0; i < e; i++)
    {
        if (tolower((unsigned char)name[n - e + i]) != ext[i])
            return false;
    }
    return true;
}

static bool is_file(const char *path)
{
    lnds_fs_info_t info;
    return lnds_fs_info(path, &info) && info.type == LNDS_FS_FILE;
}

// --- Source methods ----------------------------------------------------------------

static void map_source(lua_State *L, source_t *s)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, srcmap_ref);
    lua_pushlightuserdata(L, &s->a);
    lua_pushvalue(L, -3);
    lua_rawset(L, -3);
    lua_pop(L, 1);
}

// newSource(soundData): a static source playing a copy of the samples.
static int new_source_from_sounddata(lua_State *L, lnds_sounddata_t *d)
{
    if (!lnds_audio_available())
        return luaL_error(L, "love.audio.newSource: audio is not available: the ARM7 sound driver "
                             "is not running");
    const char *err = NULL;
    lnds_sample_t *smp = lnds_sample_from_pcm(d->data, d->count, d->bits, d->rate, &err);
    if (smp == NULL)
        return luaL_error(L, "Could not create a Source from the SoundData: %s", err);
    source_t *s = (source_t *)lua_newuserdatauv(L, sizeof(source_t), 0);
    memset(s, 0, sizeof(*s));
    luaL_setmetatable(L, SRC_TNAME);
    lnds_asrc_init_static(&s->a, smp);
    lnds_sample_unref(smp);
    s->volume = 1;
    s->pitch = 1;
    s->pan = 0;
    map_source(L, s);
    return 1;
}

static int l_newSource(lua_State *L)
{
    lnds_sounddata_t *sd = lnds_sounddata_test(L, 1);
    if (sd != NULL)
        return new_source_from_sounddata(L, sd);
    if (lua_type(L, 1) != LUA_TSTRING)
        return luaL_error(L, "love.audio.newSource: only file names and SoundData are supported on "
                             "love-nds (Decoder and File objects are not)");
    const char *name = lua_tostring(L, 1);
    const char *type = luaL_optstring(L, 2, "stream");
    if (strcmp(type, "static") != 0 && strcmp(type, "stream") != 0)
        return luaL_error(L, "Invalid source type '%s' (expected 'static' or 'stream')", type);
    if (!lnds_audio_available())
        return luaL_error(L, "love.audio.newSource: audio is not available: the ARM7 sound driver "
                             "is not running (rebuild the runtime with install.bat)");

    char norm[LNDS_FS_PATH_MAX], path[LNDS_FS_PATH_MAX];
    if (!lnds_fs_normalize(name, norm, sizeof(norm)))
        return luaL_error(L, "Could not open file %s. Does not exist.", name);

    // lovends writes "<name>.wv" for music and "<name>.wav" for effects.
    static const char *const suffix[] = { ".wv", ".wav", "" };
    bool found = false;
    for (int i = 0; i < 3 && !found; i++)
    {
        if (snprintf(path, sizeof(path), "%s%s", norm, suffix[i]) >= (int)sizeof(path))
            return luaL_error(L, "Could not open file %s: path too long", name);
        found = is_file(path) && (suffix[i][0] != '\0' || has_ext(path, ".wv") || has_ext(path, ".wav"));
    }
    if (!found)
    {
        if (is_file(norm))
            return luaL_error(L, "Could not load audio %s: only WAV and WavPack (.wv) files can be "
                                 "played; lovends converts ogg, mp3 and flac files when it packages "
                                 "the game (it needs ffmpeg for that)", name);
        return luaL_error(L, "Could not open file %s. Does not exist.", name);
    }

    source_t *s = (source_t *)lua_newuserdatauv(L, sizeof(source_t), 0);
    memset(s, 0, sizeof(*s));
    s->released = true;                 // until it is fully built
    luaL_setmetatable(L, SRC_TNAME);

    const char *err = NULL;
    if (has_ext(path, ".wv"))
    {
        lnds_stream_info_t info;
        if (!lnds_stream_probe(path, &info, &err))
            return luaL_error(L, "Could not load audio %s: %s", name, err);
        lnds_asrc_init_stream(&s->a, path, &info);
    }
    else
    {
        lnds_sample_t *smp = lnds_sample_load(path, &err);
        if (smp == NULL)
            return luaL_error(L, "Could not load audio %s: %s", name, err);
        lnds_asrc_init_static(&s->a, smp);
        lnds_sample_unref(smp);         // the source holds its own reference
    }
    s->volume = 1;
    s->pitch = 1;
    s->pan = 0;
    s->released = false;
    map_source(L, s);
    return 1;
}

static int m_gc(lua_State *L)
{
    source_t *s = (source_t *)luaL_checkudata(L, 1, SRC_TNAME);
    if (!s->released)
    {
        lnds_asrc_release(&s->a);
        s->released = true;
    }
    return 0;
}

static int m_release(lua_State *L)
{
    source_t *s = (source_t *)luaL_checkudata(L, 1, SRC_TNAME);
    bool was = !s->released;
    m_gc(L);
    lua_pushboolean(L, was);
    return 1;
}

static int m_play(lua_State *L)
{
    source_t *s = check_source(L, 1);
    apply(s);
    lua_pushboolean(L, lnds_asrc_play(&s->a));
    return 1;
}

static int m_pause(lua_State *L)
{
    lnds_asrc_pause(&check_source(L, 1)->a);
    return 0;
}

static int m_stop(lua_State *L)
{
    lnds_asrc_stop(&check_source(L, 1)->a);
    return 0;
}

static int m_isPlaying(lua_State *L)
{
    lua_pushboolean(L, check_source(L, 1)->a.state == LNDS_ASRC_PLAYING);
    return 1;
}

static int m_isPaused(lua_State *L)
{
    lua_pushboolean(L, check_source(L, 1)->a.state == LNDS_ASRC_PAUSED);
    return 1;
}

static int m_isStopped(lua_State *L)
{
    lua_pushboolean(L, check_source(L, 1)->a.state == LNDS_ASRC_STOPPED);
    return 1;
}

static int m_setVolume(lua_State *L)
{
    source_t *s = check_source(L, 1);
    lua_Number v = luaL_checknumber(L, 2);
    s->volume = v < 0 ? 0 : (v > 1 ? 1 : v);
    apply(s);
    return 0;
}

static int m_getVolume(lua_State *L)
{
    lua_pushnumber(L, check_source(L, 1)->volume);
    return 1;
}

static int m_setPitch(lua_State *L)
{
    source_t *s = check_source(L, 1);
    lua_Number p = luaL_checknumber(L, 2);
    if (!(p > 0))
        return luaL_error(L, "Pitch has to be greater than 0.");
    s->pitch = p;
    apply(s);
    return 0;
}

static int m_getPitch(lua_State *L)
{
    lua_pushnumber(L, check_source(L, 1)->pitch);
    return 1;
}

// setPan(-1 .. 1): -1 left, 0 centre, 1 right. Mono sources only.
static int m_setPan(lua_State *L)
{
    source_t *s = check_source(L, 1);
    lua_Number p = luaL_checknumber(L, 2);
    s->pan = p < -1 ? -1 : (p > 1 ? 1 : p);
    apply(s);
    return 0;
}

static int m_getPan(lua_State *L)
{
    lua_pushnumber(L, check_source(L, 1)->pan);
    return 1;
}

// setPosition(x, y, z): the DS has no 3D audio; x pans a mono source.
static int m_setPosition(lua_State *L)
{
    source_t *s = check_source(L, 1);
    for (int i = 0; i < 3; i++)
        s->pos[i] = luaL_optnumber(L, 2 + i, 0);
    lua_Number x = s->pos[0];
    s->pan = x < -1 ? -1 : (x > 1 ? 1 : x);
    apply(s);
    return 0;
}

static int m_getPosition(lua_State *L)
{
    source_t *s = check_source(L, 1);
    for (int i = 0; i < 3; i++)
        lua_pushnumber(L, s->pos[i]);
    return 3;
}

static int m_setLooping(lua_State *L)
{
    source_t *s = check_source(L, 1);
    s->a.looping = lua_toboolean(L, 2);
    apply(s);
    return 0;
}

static int m_isLooping(lua_State *L)
{
    lua_pushboolean(L, check_source(L, 1)->a.looping);
    return 1;
}

static int m_getType(lua_State *L)
{
    lua_pushstring(L, check_source(L, 1)->a.stream ? "stream" : "static");
    return 1;
}

static int m_getChannelCount(lua_State *L)
{
    source_t *s = check_source(L, 1);
    lua_pushinteger(L, s->a.stream ? s->a.info.channels : 1);
    return 1;
}

static int check_unit(lua_State *L, int idx)
{
    static const char *const units[] = { "seconds", "samples", NULL };
    return luaL_checkoption(L, idx, "seconds", units);
}

static int m_getDuration(lua_State *L)
{
    source_t *s = check_source(L, 1);
    int unit = check_unit(L, 2);
    double d = lnds_asrc_duration(&s->a);
    if (d < 0)
    {
        lua_pushnumber(L, -1);
        return 1;
    }
    if (unit == 0)
        lua_pushnumber(L, (lua_Number)d);
    else
        lua_pushinteger(L, (lua_Integer)(s->a.stream ? s->a.info.total_samples : s->a.sample->frames));
    return 1;
}

static int m_tell(lua_State *L)
{
    source_t *s = check_source(L, 1);
    int unit = check_unit(L, 2);
    double t = lnds_asrc_tell(&s->a);
    if (unit == 0)
        lua_pushnumber(L, (lua_Number)t);
    else
        lua_pushinteger(L, (lua_Integer)(t * (s->a.stream ? s->a.info.rate : s->a.sample->rate)));
    return 1;
}

static void restart_stream(source_t *s)
{
    bool was_playing = s->a.state == LNDS_ASRC_PLAYING;
    lnds_asrc_stop(&s->a);
    if (was_playing)
        lnds_asrc_play(&s->a);
}

static int m_rewind(lua_State *L)
{
    source_t *s = check_source(L, 1);
    if (s->a.stream)
        restart_stream(s);
    else
        lnds_asrc_seek_frames(&s->a, 0);
    return 0;
}

static int m_seek(lua_State *L)
{
    source_t *s = check_source(L, 1);
    lua_Number off = luaL_checknumber(L, 2);
    int unit = check_unit(L, 3);
    if (off < 0)
        return luaL_error(L, "Invalid seek offset: %f", (double)off);
    if (s->a.stream)
    {
        if (off != 0)
            return luaL_error(L, "Source:seek: streamed sources can only seek to the beginning (0) on love-nds");
        restart_stream(s);
        return 0;
    }
    lua_Number frames = unit == 0 ? off * s->a.sample->rate : off;
    lnds_asrc_seek_frames(&s->a, (uint32_t)frames);
    return 0;
}

static int m_clone(lua_State *L)
{
    source_t *s = check_source(L, 1);
    if (s->a.stream)
        return luaL_error(L, "Source:clone: streamed sources cannot be cloned on love-nds (there is one music stream)");
    source_t *c = (source_t *)lua_newuserdatauv(L, sizeof(source_t), 0);
    memset(c, 0, sizeof(*c));
    c->released = true;
    luaL_setmetatable(L, SRC_TNAME);
    lnds_asrc_init_static(&c->a, s->a.sample);
    c->a.looping = s->a.looping;
    c->volume = s->volume;
    c->pitch = s->pitch;
    c->pan = s->pan;
    memcpy(c->pos, s->pos, sizeof(c->pos));
    c->released = false;
    apply(c);

    lua_rawgeti(L, LUA_REGISTRYINDEX, srcmap_ref);
    lua_pushlightuserdata(L, &c->a);
    lua_pushvalue(L, -3);
    lua_rawset(L, -3);
    lua_pop(L, 1);
    return 1;
}

static const luaL_Reg source_methods[] = {
    { "__gc", m_gc },
    { "release", m_release },
    { "play", m_play },
    { "pause", m_pause },
    { "stop", m_stop },
    { "rewind", m_rewind },
    { "seek", m_seek },
    { "tell", m_tell },
    { "clone", m_clone },
    { "isPlaying", m_isPlaying },
    { "isPaused", m_isPaused },
    { "isStopped", m_isStopped },
    { "setVolume", m_setVolume },
    { "getVolume", m_getVolume },
    { "setPitch", m_setPitch },
    { "getPitch", m_getPitch },
    { "setPan", m_setPan },
    { "getPan", m_getPan },
    { "setPosition", m_setPosition },
    { "getPosition", m_getPosition },
    { "setLooping", m_setLooping },
    { "isLooping", m_isLooping },
    { "getType", m_getType },
    { "getChannelCount", m_getChannelCount },
    { "getDuration", m_getDuration },
    { NULL, NULL }
};

static const char *const source_unsupported[] = {
    "setEffect", "getEffect", "getActiveEffects", "setFilter", "getFilter",
    "setVelocity", "getVelocity", "setDirection", "getDirection", "setCone", "getCone",
    "setRelative", "isRelative", "setAttenuationDistances", "getAttenuationDistances",
    "setRolloff", "getRolloff", "setAirAbsorption", "getAirAbsorption",
    "setVolumeLimits", "getVolumeLimits", "getFreeBufferCount", "queue",
    NULL
};

// --- love.audio ----------------------------------------------------------------------------

// Source arguments: one Source, several, or a table of Sources.
static int for_each_source(lua_State *L, int first, int (*fn)(source_t *))
{
    int ok = 1;
    int n = lua_gettop(L);
    for (int i = first; i <= n; i++)
    {
        if (lua_istable(L, i))
        {
            int len = (int)luaL_len(L, i);
            for (int k = 1; k <= len; k++)
            {
                lua_rawgeti(L, i, k);
                ok &= fn(check_source(L, -1));
                lua_pop(L, 1);
            }
        }
        else
        {
            ok &= fn(check_source(L, i));
        }
    }
    return ok;
}

static int do_play(source_t *s)
{
    apply(s);
    return lnds_asrc_play(&s->a) ? 1 : 0;
}

static int do_stop(source_t *s)
{
    lnds_asrc_stop(&s->a);
    return 1;
}

static int do_pause(source_t *s)
{
    lnds_asrc_pause(&s->a);
    return 1;
}

static int l_play(lua_State *L)
{
    lua_pushboolean(L, for_each_source(L, 1, do_play));
    return 1;
}

// Push the userdata of a core source (or nil if it is gone).
static void push_source(lua_State *L, lnds_asrc_t *a)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, srcmap_ref);
    lua_pushlightuserdata(L, a);
    lua_rawget(L, -2);
    lua_remove(L, -2);
}

static int l_stop(lua_State *L)
{
    if (lua_gettop(L) > 0)
    {
        for_each_source(L, 1, do_stop);
        return 0;
    }
    lnds_asrc_t *list[LNDS_SND_CHANNELS + 2];
    int n = lnds_audio_active_sources(list, LNDS_SND_CHANNELS + 2);
    for (int i = 0; i < n; i++)
        lnds_asrc_stop(list[i]);
    return 0;
}

// pause(): pauses every playing source and returns them, as LÖVE does.
static int l_pause(lua_State *L)
{
    if (lua_gettop(L) > 0)
    {
        for_each_source(L, 1, do_pause);
        return 0;
    }
    lnds_asrc_t *list[LNDS_SND_CHANNELS + 2];
    int n = lnds_audio_active_sources(list, LNDS_SND_CHANNELS + 2);
    lua_newtable(L);
    int count = 0;
    for (int i = 0; i < n; i++)
    {
        if (list[i]->state != LNDS_ASRC_PLAYING)
            continue;
        lnds_asrc_pause(list[i]);
        push_source(L, list[i]);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

static int l_setVolume(lua_State *L)
{
    lua_Number v = luaL_checknumber(L, 1);
    master_volume = v < 0 ? 0 : (v > 1 ? 1 : v);
    lnds_audio_set_master_volume((int)(master_volume * 127 + (lua_Number)0.5));
    return 0;
}

static int l_getVolume(lua_State *L)
{
    lua_pushnumber(L, master_volume);
    return 1;
}

static int l_getActiveSourceCount(lua_State *L)
{
    lua_pushinteger(L, lnds_audio_active_count());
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

static int l_zero(lua_State *L)
{
    lua_pushinteger(L, 0);
    return 1;
}

// love.nds.audioStats(): what the ARM7 driver reports. underruns > 0 means the
// decoder could not keep up; starved > 0 means the card was read too slowly.
int lnds_l_audioStats(lua_State *L)
{
    lnds_audio_stats_t st;
    lnds_audio_get_stats(&st);
    static const char *const states[] = { "stopped", "playing", "paused", "ended", "error" };
    lua_createtable(L, 0, 8);
    lua_pushboolean(L, st.available);
    lua_setfield(L, -2, "available");
    lua_pushinteger(L, st.voices_busy);
    lua_setfield(L, -2, "voices");
    lua_pushstring(L, st.music_state >= 0 && st.music_state <= 4 ? states[st.music_state] : "?");
    lua_setfield(L, -2, "music");
    lua_pushinteger(L, (lua_Integer)st.music_underruns);
    lua_setfield(L, -2, "underruns");
    lua_pushinteger(L, (lua_Integer)st.music_starved);
    lua_setfield(L, -2, "starved");
    lua_pushinteger(L, (lua_Integer)st.music_played);
    lua_setfield(L, -2, "samplesPlayed");
    lua_pushinteger(L, (lua_Integer)st.ring_free);
    lua_setfield(L, -2, "ringFree");
    return 1;
}

// --- RecordingDevice (the microphone) -----------------------------------------------------
//
// One device. start() hands the ARM7 a sample ring; getData()/stop() copy the
// samples recorded since the last call into a new SoundData.

#define REC_TNAME   "RecordingDevice"

static int rec_ref = LUA_NOREF;         // the device userdata (same object every call)
static int rec_bits = 16;
static uint32_t rec_rate = 8000;

static void check_rec(lua_State *L)
{
    luaL_checkudata(L, 1, REC_TNAME);
}

// start(samplecount = 8192, samplerate = 8000, bitdepth = 16, channels = 1)
static int r_start(lua_State *L)
{
    check_rec(L);
    lua_Integer count = luaL_optinteger(L, 2, 8192);
    lua_Integer rate = luaL_optinteger(L, 3, 8000);
    lua_Integer bits = luaL_optinteger(L, 4, 16);
    lua_Integer channels = luaL_optinteger(L, 5, 1);
    bool ok = count > 0 && channels == 1 && (bits == 8 || bits == 16) &&
              rate >= LNDS_MIC_RATE_MIN && rate <= LNDS_MIC_RATE_MAX &&
              lnds_mic_start((uint32_t)(count > 0x7FFFFFFF ? 0x7FFFFFFF : count), (uint32_t)rate);
    if (ok)
    {
        rec_bits = (int)bits;
        rec_rate = (uint32_t)rate;
    }
    lua_pushboolean(L, ok);
    return 1;
}

// Push a SoundData with everything recorded since the last call, or nil.
static int push_recorded(lua_State *L)
{
    uint32_t n = lnds_mic_recording() ? lnds_mic_available() : 0;
    if (n == 0)
    {
        lua_pushnil(L);
        return 1;
    }
    lnds_sounddata_t *d = lnds_sounddata_push(L, n, rec_rate, rec_bits);
    if (rec_bits == 16)
    {
        d->count = lnds_mic_read(d->data, n);
        return 1;
    }
    int16_t tmp[256];
    int8_t *out = (int8_t *)d->data;
    uint32_t done = 0;
    while (done < n)
    {
        uint32_t k = lnds_mic_read(tmp, n - done < 256 ? n - done : 256);
        if (k == 0)
            break;
        for (uint32_t i = 0; i < k; i++)
            out[done + i] = (int8_t)(tmp[i] >> 8);
        done += k;
    }
    d->count = done;
    return 1;
}

static int r_getData(lua_State *L)
{
    check_rec(L);
    return push_recorded(L);
}

static int r_stop(lua_State *L)
{
    check_rec(L);
    push_recorded(L);
    lnds_mic_stop();
    return 1;
}

static int r_getSampleCount(lua_State *L)
{
    check_rec(L);
    lua_pushinteger(L, lnds_mic_recording() ? lnds_mic_available() : 0);
    return 1;
}

static int r_getSampleRate(lua_State *L)
{
    check_rec(L);
    lua_pushinteger(L, rec_rate);
    return 1;
}

static int r_getBitDepth(lua_State *L)
{
    check_rec(L);
    lua_pushinteger(L, rec_bits);
    return 1;
}

static int r_getChannelCount(lua_State *L)
{
    check_rec(L);
    lua_pushinteger(L, 1);
    return 1;
}

static int r_isRecording(lua_State *L)
{
    check_rec(L);
    lua_pushboolean(L, lnds_mic_recording());
    return 1;
}

static int r_getName(lua_State *L)
{
    check_rec(L);
    lua_pushliteral(L, "Nintendo DS microphone");
    return 1;
}

static const luaL_Reg rec_methods[] = {
    { "start", r_start },
    { "stop", r_stop },
    { "getData", r_getData },
    { "getSampleCount", r_getSampleCount },
    { "getSampleRate", r_getSampleRate },
    { "getBitDepth", r_getBitDepth },
    { "getChannelCount", r_getChannelCount },
    { "isRecording", r_isRecording },
    { "getName", r_getName },
    { NULL, NULL }
};

static int l_getRecordingDevices(lua_State *L)
{
    lua_newtable(L);
    if (!lnds_audio_available())
        return 1;
    if (rec_ref == LUA_NOREF)
    {
        lua_newuserdatauv(L, 1, 0);
        luaL_setmetatable(L, REC_TNAME);
        rec_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, rec_ref);
    lua_rawseti(L, -2, 1);
    return 1;
}

// love.nds.getMicLevel(): loudness of the last 1/60 s of microphone input,
// 0..1 (0 when not recording). A love-nds extension.
int lnds_l_getMicLevel(lua_State *L)
{
    uint32_t n = lnds_mic_rate() / 60;
    lua_pushnumber(L, lnds_mic_recording() ? (lua_Number)lnds_mic_level(n < 64 ? 64 : n) : 0);
    return 1;
}

static const luaL_Reg audio_fns[] = {
    { "newSource", l_newSource },
    { "play", l_play },
    { "stop", l_stop },
    { "pause", l_pause },
    { "setVolume", l_setVolume },
    { "getVolume", l_getVolume },
    { "getActiveSourceCount", l_getActiveSourceCount },
    { "isEffectsSupported", l_false },
    { "getMaxSourceEffects", l_zero },
    { "getRecordingDevices", l_getRecordingDevices },
    { "setMixWithSystem", l_true },
    { NULL, NULL }
};

static const char *const audio_unsupported[] = {
    "newQueueableSource", "setEffect", "getEffect", "getActiveEffects",
    "setPosition", "getPosition", "setOrientation", "getOrientation",
    "setVelocity", "getVelocity", "setDopplerScale", "getDopplerScale",
    "setDistanceModel", "getDistanceModel", "getSourceCount",
    NULL
};

void lnds_open_audio(lua_State *L)
{
    lnds_audio_marker_ref = lnds_audio_marker;  // keep the marker through --gc-sections
    lnds_audio_init();

    // Weak map from a core source to its userdata (love.audio.pause returns them).
    lua_newtable(L);
    lua_newtable(L);
    lua_pushliteral(L, "v");
    lua_setfield(L, -2, "__mode");
    lua_setmetatable(L, -2);
    srcmap_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    master_volume = 1;
    lnds_audio_set_master_volume(127);

    lnds_new_class(L, SRC_TNAME, source_methods, NULL);
    lnds_register_unsupported(L, "Source:", source_unsupported);
    lua_pop(L, 1);

    rec_ref = LUA_NOREF;                // a new lua_State: the device is created again
    rec_bits = 16;
    rec_rate = 8000;
    lnds_new_class(L, REC_TNAME, rec_methods, NULL);
    lua_pop(L, 1);

    lnds_register(L, "audio", audio_fns, audio_unsupported);
}
