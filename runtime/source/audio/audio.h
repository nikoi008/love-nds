// SPDX-License-Identifier: Zlib
//
// love-nds ARM9: audio core (portable).
//
// Sound effects are WAV files (mono, 8 or 16 bit, converted by lovends) held
// in RAM and played by hardware channels; one long track at a time is a
// WavPack (.wv) file that the ARM7 decodes while this side only feeds it
// bytes from the game files. See common/audio_ipc.h for the protocol.
//
// The core owns the 14 effect voices and the music stream. A Source object
// (lnds_asrc_t, embedded in a Lua userdata by lnds/l_audio.c) is a request
// to play one sample or the stream, with its own volume, pitch and pan.

#ifndef LNDS_AUDIO_AUDIO_H
#define LNDS_AUDIO_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_ipc.h"
#include "fs/fs.h"

#define LNDS_SAMPLE_MAX_BYTES   (1024u * 1024u)     // one static sound

typedef struct lnds_sample
{
    int refs;
    uint8_t *data;              // word aligned, padded to whole words
    uint32_t bytes;             // padded size
    uint32_t frames;
    uint16_t rate;
    uint8_t format;             // LNDS_FMT_*
} lnds_sample_t;

typedef struct
{
    uint32_t rate;
    uint32_t total_samples;     // 0xFFFFFFFF if the file does not say
    uint8_t channels;
    uint32_t file_bytes;
} lnds_stream_info_t;

typedef enum { LNDS_ASRC_STOPPED, LNDS_ASRC_PLAYING, LNDS_ASRC_PAUSED } lnds_asrc_state_t;

typedef struct lnds_asrc
{
    lnds_sample_t *sample;      // static sources
    char path[LNDS_FS_PATH_MAX];                // stream sources
    lnds_stream_info_t info;
    bool stream;
    bool looping;
    uint8_t volume;             // 0..127
    uint8_t pan;                // 0..127, 64 = centre
    uint32_t pitch;             // 1/1024 units, 1024 = normal
    lnds_asrc_state_t state;
    int voice;                  // hardware voice index, or -1
    uint32_t voice_gen;
    uint32_t offset_frames;     // where a paused / sought static sound resumes
    uint64_t start_us;          // clock when it (re)started, for tell()
} lnds_asrc_t;

// --- lifecycle -------------------------------------------------------------------

// Handshake with the ARM7 driver (once per power-on). Returns false if it is
// not running (a runtime built without audio support); every other call is
// then a harmless no-op that fails.
bool lnds_audio_init(void);
bool lnds_audio_available(void);

// Stop everything and release memory held back for the ARM7. Call after
// lua_close, before the next lua_State.
void lnds_audio_shutdown(void);

// Once per frame: pushes pending changes to the ARM7, notices sounds that
// finished, and feeds the music stream.
void lnds_audio_update(void);

void lnds_audio_set_master_volume(int volume);      // 0..127

// --- files -------------------------------------------------------------------------

// Load a WAV file into RAM. Returns NULL and a message in *err on failure.
lnds_sample_t *lnds_sample_load(const char *path, const char **err);
void lnds_sample_ref(lnds_sample_t *s);
void lnds_sample_unref(lnds_sample_t *s);

// Read the header of a WavPack file.
bool lnds_stream_probe(const char *path, lnds_stream_info_t *info, const char **err);

// --- sources -----------------------------------------------------------------------------

void lnds_asrc_init_static(lnds_asrc_t *a, lnds_sample_t *s);       // takes a reference
void lnds_asrc_init_stream(lnds_asrc_t *a, const char *path, const lnds_stream_info_t *info);
void lnds_asrc_release(lnds_asrc_t *a);                              // stops, drops the sample

// Returns false if nothing could be started (no hardware, no voice).
bool lnds_asrc_play(lnds_asrc_t *a);
void lnds_asrc_pause(lnds_asrc_t *a);
void lnds_asrc_stop(lnds_asrc_t *a);

// Live parameter changes (applied to a playing source at once).
void lnds_asrc_update_params(lnds_asrc_t *a);

// Seconds played since the source started, including time before a pause.
double lnds_asrc_tell(const lnds_asrc_t *a);
void lnds_asrc_seek_frames(lnds_asrc_t *a, uint32_t frames);       // static only
double lnds_asrc_duration(const lnds_asrc_t *a);                   // seconds, -1 unknown

// --- statistics -------------------------------------------------------------------------------

typedef struct
{
    bool available;
    int voices_busy;
    int music_state;            // LNDS_MST_*
    uint32_t music_underruns;   // decoder too slow
    uint32_t music_starved;     // input too slow
    uint32_t music_played;
    int music_error;
    uint32_t ring_free;         // bytes of free space in the input ring
} lnds_audio_stats_t;

void lnds_audio_get_stats(lnds_audio_stats_t *s);
int lnds_audio_active_count(void);

// The sources that are playing or paused on a voice or the stream (a snapshot,
// safe to stop while walking it). Returns how many were stored.
int lnds_audio_active_sources(lnds_asrc_t **out, int max);

#endif // LNDS_AUDIO_AUDIO_H
