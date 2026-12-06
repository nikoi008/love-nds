// SPDX-License-Identifier: Zlib
//
// love-nds ARM9: audio core. See audio.h.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/audio.h"
#include "audio/audio_hw.h"
#include "core/clock.h"
#include "core/log.h"
#include "core/plat.h"

#define RING_BYTES      LNDS_MUSIC_RING_BYTES
#define OUT_SAMPLES     LNDS_MUSIC_OUT_SAMPLES
#define FEED_CHUNK      8192            // bytes read from the file per step
#define FEED_MIN_FREE   2048            // do not bother below this much free space
#define GRAVE_SLOTS     16
#define GRAVE_FRAMES    3               // frames to wait before freeing a sample the ARM7 may still read

// --- state -----------------------------------------------------------------------

static lnds_ipc_t ipc;                  // shared with the ARM7 (32-byte aligned members)
static bool hw_tried, hw_ready;
static uint32_t frame_no;
static uint32_t gen_counter;

typedef struct
{
    lnds_asrc_t *owner;
    uint32_t gen;                       // generation of the sound on this voice
    uint32_t gen_sent;                  // generation the ARM7 was last told about
    uint32_t start_seq;                 // ctl.seq value that carried gen
    uint32_t started_frame;
    bool dirty;                         // the voice mailbox needs updating
} voice_t;

static voice_t voices[LNDS_SND_CHANNELS];

static bool mic_pending(void);          // microphone section below

typedef struct
{
    lnds_asrc_t *owner;                 // the source whose stream is running
    lnds_asrc_t *pending;               // a source waiting for the ARM7 to stop the old stream
    FILE *fp;
    uint8_t *ring;
    int16_t *out;
    uint32_t wr;                        // bytes written into the input ring
    uint32_t gen;
    uint8_t request;
    bool dirty;
    bool stop_sent;
    int reported_error;
} music_t;

static music_t mus;

static struct
{
    uint8_t *data;
    uint32_t due;                       // frame_no at which it may be freed
} grave[GRAVE_SLOTS];

// --- ARM7 status ---------------------------------------------------------------------

static void refresh_stat(void)
{
    lnds_audio_hw_invalidate(&ipc.stat, sizeof(ipc.stat));
}

static void refresh_mstat(void)
{
    lnds_audio_hw_invalidate(&ipc.mstat, sizeof(ipc.mstat));
}

static void flush_ctl(void)
{
    lnds_audio_hw_flush(&ipc.ctl, sizeof(ipc.ctl));
}

static inline uint32_t voice_applied(int ch) { return ipc.stat.voice[ch] >> 1; }
static inline bool voice_pending(int ch) { return voice_applied(ch) != ipc.ctl.seq[ch]; }
static inline bool music_pending(void) { return (ipc.stat.music >> 8) != ipc.ctl.music_seq; }
static inline int music_arm7_state(void) { return (int)(ipc.stat.music & 0xFF); }

// --- lifecycle -------------------------------------------------------------------------

bool lnds_audio_init(void)
{
    if (!hw_tried)
    {
        hw_tried = true;
        ipc.ctl.master_volume = 127;
        hw_ready = lnds_audio_hw_start(&ipc);
        if (!hw_ready)
            lnds_log_both("love-nds: the ARM7 sound driver did not answer: no audio\n");
    }
    return hw_ready;
}

bool lnds_audio_available(void)
{
    return hw_ready;
}

static void free_grave(bool all)
{
    for (int i = 0; i < GRAVE_SLOTS; i++)
    {
        if (grave[i].data != NULL && (all || (int32_t)(frame_no - grave[i].due) >= 0))
        {
            free(grave[i].data);
            grave[i].data = NULL;
        }
    }
}

// Memory the ARM7 may still be reading is freed a few frames after the stop.
static void bury(uint8_t *data)
{
    if (!hw_ready)
    {
        free(data);
        return;
    }
    for (int tries = 0; tries < 2; tries++)
    {
        for (int i = 0; i < GRAVE_SLOTS; i++)
        {
            if (grave[i].data == NULL)
            {
                grave[i].data = data;
                grave[i].due = frame_no + GRAVE_FRAMES;
                return;
            }
        }
        // Full: let the ARM7 catch up, then free everything.
        for (int w = 0; w < GRAVE_FRAMES; w++)
            lnds_plat_wait_vblank();
        free_grave(true);
    }
    free(data);
}

void lnds_audio_set_master_volume(int volume)
{
    if (!hw_ready)
        return;
    if (volume < 0) volume = 0;
    if (volume > 127) volume = 127;
    ipc.ctl.master_volume = (uint32_t)volume;
    flush_ctl();
}

// --- voices ----------------------------------------------------------------------------------

static uint32_t eff_rate(const lnds_asrc_t *a)
{
    uint32_t r = (uint32_t)(((uint64_t)a->sample->rate * a->pitch) >> 10);
    if (r < 512) r = 512;
    if (r > 65535) r = 65535;
    return r;
}

static inline uint32_t frame_bytes(const lnds_sample_t *s)
{
    return s->format == LNDS_FMT_PCM16 ? 2u : 1u;
}

// Write the mailbox of one voice and tell the ARM7, unless it has not
// consumed the previous message yet (then it is retried next frame).
static void voice_push(int ch)
{
    voice_t *v = &voices[ch];
    refresh_stat();
    if (voice_pending(ch))
    {
        v->dirty = true;
        return;
    }
    lnds_voice_cmd_t *c = &ipc.voice[ch];
    lnds_asrc_t *o = v->owner;
    if (o == NULL)
    {
        c->active = 0;
    }
    else
    {
        const lnds_sample_t *s = o->sample;
        uint32_t off = o->looping ? 0 : o->offset_frames * frame_bytes(s);
        off &= ~3u;
        if (off >= s->bytes)
            off = 0;
        c->data = (lnds_addr_t)(s->data + off);
        c->length_words = (s->bytes - off) >> 2;
        c->loop_start_words = 0;
        c->rate = (uint16_t)eff_rate(o);
        c->format = s->format;
        c->loop = o->looping ? 1 : 0;
        c->volume = o->volume;
        c->pan = o->pan;
        c->active = 1;
    }
    c->gen = v->gen;
    lnds_audio_hw_flush(c, sizeof(*c));
    ipc.ctl.seq[ch]++;
    flush_ctl();
    if (v->gen != v->gen_sent)
    {
        v->gen_sent = v->gen;
        v->start_seq = ipc.ctl.seq[ch];
    }
    v->dirty = false;
}

static int voice_alloc(void)
{
    int best = -1;
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
    {
        if (voices[ch].owner == NULL)
            return ch;
    }
    // No free voice: take the oldest one that is not looping, else the oldest.
    for (int pass = 0; pass < 2 && best < 0; pass++)
    {
        uint32_t oldest = 0xFFFFFFFFu;
        for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
        {
            if (pass == 0 && voices[ch].owner->looping)
                continue;
            if (voices[ch].started_frame <= oldest)
            {
                oldest = voices[ch].started_frame;
                best = ch;
            }
        }
    }
    return best;
}

static void voice_release(lnds_asrc_t *a, lnds_asrc_state_t new_state)
{
    int ch = a->voice;
    if (ch >= 0 && voices[ch].owner == a)
    {
        voices[ch].owner = NULL;
        voice_push(ch);                 // owner NULL: a stop command
    }
    a->voice = -1;
    a->state = new_state;
}

static bool static_play(lnds_asrc_t *a)
{
    int ch = voice_alloc();
    if (ch < 0)
        return false;
    voice_t *v = &voices[ch];
    if (v->owner != NULL)
    {
        v->owner->voice = -1;           // stolen
        v->owner->state = LNDS_ASRC_STOPPED;
        v->owner->offset_frames = 0;
    }
    v->owner = a;
    v->gen = ++gen_counter;
    v->started_frame = frame_no;
    a->voice = ch;
    a->voice_gen = v->gen;
    a->state = LNDS_ASRC_PLAYING;
    a->start_us = lnds_clock_us();
    voice_push(ch);
    return true;
}

static double elapsed_s(const lnds_asrc_t *a)
{
    return (double)(lnds_clock_us() - a->start_us) / 1e6;
}

// --- music stream ---------------------------------------------------------------------------------

static bool music_alloc(void)
{
    if (mus.ring != NULL)
        return true;
    mus.ring = lnds_audio_hw_alloc(RING_BYTES);
    mus.out = lnds_audio_hw_alloc(2u * OUT_SAMPLES * sizeof(int16_t));
    if (mus.ring == NULL || mus.out == NULL)
    {
        free(mus.ring);
        free(mus.out);
        mus.ring = NULL;
        mus.out = NULL;
        return false;
    }
    return true;
}

static void music_close_file(void)
{
    if (mus.fp != NULL)
    {
        fclose(mus.fp);
        mus.fp = NULL;
    }
}

// Send the current music request. Retried by lnds_audio_update if the ARM7
// has not consumed the previous one.
static void music_push(void)
{
    refresh_stat();
    if (music_pending())
    {
        mus.dirty = true;
        return;
    }
    lnds_music_cmd_t *c = &ipc.music;
    lnds_asrc_t *o = mus.owner;
    c->ring = (lnds_addr_t)mus.ring;
    c->out = (lnds_addr_t)mus.out;
    c->gen = mus.gen;
    c->request = mus.request;
    if (o != NULL)
    {
        c->file_bytes = o->info.file_bytes;
        c->pitch = (uint16_t)(o->pitch > 65535 ? 65535 : o->pitch);
        c->loop = o->looping ? 1 : 0;
        c->volume = o->volume;
        c->pan = o->pan;
    }
    lnds_audio_hw_flush(c, sizeof(*c));
    ipc.ctl.music_seq++;
    flush_ctl();
    mus.dirty = false;
}

// Read more of the file into the input ring.
static void music_feed(bool fresh)
{
    if (mus.fp == NULL || mus.owner == NULL)
        return;
    uint32_t rd = 0;
    if (!fresh)
    {
        refresh_stat();
        refresh_mstat();
        // Until the ARM7 has applied the start request its read counter is
        // stale; zero is then exactly right.
        if (!music_pending())
            rd = ipc.mstat.ring_rd;
    }
    // Card reads are slow (a few ms per 8 KB): the first fill reads 16 KB,
    // later frames at most one chunk.
    for (int step = 0; step < (fresh ? 2 : 1); step++)
    {
        uint32_t used = mus.wr - rd;
        if (used > RING_BYTES)
            used = RING_BYTES;
        uint32_t freeb = RING_BYTES - used;
        if (freeb < FEED_MIN_FREE)
            break;
        uint32_t idx = mus.wr & (RING_BYTES - 1);
        uint32_t chunk = freeb < FEED_CHUNK ? freeb : FEED_CHUNK;
        if (chunk > RING_BYTES - idx)
            chunk = RING_BYTES - idx;
        size_t n = fread(mus.ring + idx, 1, chunk, mus.fp);
        if (n > 0)
        {
            lnds_audio_hw_flush(mus.ring + idx, n);
            mus.wr += (uint32_t)n;
            ipc.ctl.ring_wr = mus.wr;
            flush_ctl();
        }
        if (n < chunk)
        {
            if (mus.owner->looping && mus.owner->info.total_samples != 0xFFFFFFFFu &&
                fseek(mus.fp, 0, SEEK_SET) == 0)
                continue;                       // the next copy of the file follows
            music_close_file();
            ipc.ctl.input_done = 1;
            flush_ctl();
            break;
        }
    }
}

static void music_begin(lnds_asrc_t *a)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_fs_native(a->path, native, sizeof(native)) || (mus.fp = fopen(native, "rb")) == NULL)
    {
        a->state = LNDS_ASRC_STOPPED;
        lnds_log_both("love-nds: cannot open %s\n", a->path);
        return;
    }
    mus.owner = a;
    mus.wr = 0;
    mus.gen = ++gen_counter;
    mus.reported_error = 0;
    ipc.ctl.ring_wr = 0;
    ipc.ctl.input_done = 0;
    flush_ctl();
    music_feed(true);
    mus.request = LNDS_MREQ_PLAY;
    music_push();
    a->state = LNDS_ASRC_PLAYING;
    a->start_us = lnds_clock_us();
}

// Start a pending source once the ARM7 is idle.
static void music_service(void)
{
    if (mus.pending == NULL)
        return;
    refresh_stat();
    int st = music_arm7_state();
    if (st == LNDS_MST_PLAYING || st == LNDS_MST_PAUSED || music_pending())
    {
        if (!mus.stop_sent && !music_pending() && mus.owner == NULL)
        {
            mus.request = LNDS_MREQ_STOP;
            music_push();
            mus.stop_sent = true;
        }
        return;
    }
    lnds_asrc_t *a = mus.pending;
    mus.pending = NULL;
    mus.stop_sent = false;
    music_begin(a);
}

static void music_detach(lnds_asrc_t *a, lnds_asrc_state_t new_state)
{
    if (mus.pending == a)
        mus.pending = NULL;
    if (mus.owner == a)
    {
        music_close_file();
        mus.owner = NULL;
        mus.request = LNDS_MREQ_STOP;
        music_push();
    }
    a->state = new_state;
}

static void music_poll(void)
{
    lnds_asrc_t *o = mus.owner;
    if (o == NULL)
        return;
    refresh_stat();
    if (music_pending())
        return;
    int st = music_arm7_state();
    if (st == LNDS_MST_ENDED)
    {
        music_close_file();
        mus.owner = NULL;
        o->state = LNDS_ASRC_STOPPED;
    }
    else if (st == LNDS_MST_ERROR)
    {
        refresh_mstat();
        lnds_log_both("love-nds: music stream %s failed (error %d)\n", o->path, ipc.mstat.error);
        mus.reported_error = ipc.mstat.error;
        music_close_file();
        mus.owner = NULL;
        o->state = LNDS_ASRC_STOPPED;
    }
}

// --- public: update ---------------------------------------------------------------------------------

void lnds_audio_update(void)
{
    frame_no++;
    if (!hw_ready)
        return;
    refresh_stat();
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
    {
        voice_t *v = &voices[ch];
        if (v->dirty)
            voice_push(ch);
        if (v->owner != NULL && !v->dirty)
        {
            uint32_t w = ipc.stat.voice[ch];
            bool started = (int32_t)((w >> 1) - v->start_seq) >= 0;
            if (started && !(w & 1))
            {
                lnds_asrc_t *o = v->owner;      // the sound played to its end
                o->voice = -1;
                o->state = LNDS_ASRC_STOPPED;
                o->offset_frames = 0;
                v->owner = NULL;
            }
        }
    }
    if (mus.dirty)
        music_push();
    music_service();
    music_poll();
    if (mus.owner != NULL)
        music_feed(false);
    free_grave(false);
}

void lnds_audio_shutdown(void)
{
    if (!hw_ready)
        return;
    lnds_mic_stop();
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
    {
        if (voices[ch].owner != NULL)
        {
            voices[ch].owner->voice = -1;
            voices[ch].owner->state = LNDS_ASRC_STOPPED;
        }
        voices[ch].owner = NULL;
        voices[ch].dirty = true;
    }
    if (mus.owner != NULL)
        mus.owner->state = LNDS_ASRC_STOPPED;
    if (mus.pending != NULL)
        mus.pending->state = LNDS_ASRC_STOPPED;
    music_close_file();
    mus.owner = NULL;
    mus.pending = NULL;
    mus.stop_sent = false;
    mus.request = LNDS_MREQ_STOP;
    mus.dirty = true;

    // Give the ARM7 a few vblanks to take every stop command.
    for (int i = 0; i < 12; i++)
    {
        for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
        {
            if (voices[ch].dirty)
                voice_push(ch);
        }
        if (mus.dirty)
            music_push();
        lnds_plat_wait_vblank();
        refresh_stat();
        bool idle = !music_pending() && !mic_pending();
        for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
            idle = idle && !voices[ch].dirty && !voice_pending(ch);
        if (idle)
            break;
    }
    free_grave(true);
}

// --- public: files ------------------------------------------------------------------------------------

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

lnds_sample_t *lnds_sample_load(const char *path, const char **err)
{
    FILE *f = lnds_fs_open(path);
    if (f == NULL)
    {
        *err = "cannot open the file";
        return NULL;
    }
    lnds_sample_t *s = NULL;
    uint8_t hdr[48];
    uint32_t rate = 0, data_len = 0;
    int bits = 0, channels = 0;
    bool have_fmt = false, have_data = false;

    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0)
    {
        *err = "not a WAV file (lovends converts audio files when it packages the game)";
        goto fail;
    }
    while (fread(hdr, 1, 8, f) == 8)
    {
        uint32_t len = rd32(hdr + 4);
        if (memcmp(hdr, "fmt ", 4) == 0 && len >= 16)
        {
            uint32_t take = len < sizeof(hdr) ? len : (uint32_t)sizeof(hdr);
            if (fread(hdr, 1, take, f) != take)
                break;
            uint16_t tag = rd16(hdr);
            if (tag == 0xFFFE && take >= 26)
                tag = rd16(hdr + 24);               // WAVE_FORMAT_EXTENSIBLE sub-format
            if (tag != 1)
            {
                *err = "only uncompressed PCM WAV files are supported";
                goto fail;
            }
            channels = rd16(hdr + 2);
            rate = rd32(hdr + 4);
            bits = rd16(hdr + 14);
            have_fmt = true;
            fseek(f, (long)((len - take) + (len & 1)), SEEK_CUR);
        }
        else if (memcmp(hdr, "data", 4) == 0)
        {
            data_len = len;
            long pos = ftell(f);
            if (fsize > 0 && (long)data_len > fsize - pos)
                data_len = (uint32_t)(fsize - pos);   // truncated or streaming WAV header
            have_data = true;
            break;
        }
        else
        {
            fseek(f, (long)(len + (len & 1)), SEEK_CUR);
        }
    }
    if (!have_fmt || !have_data)
    {
        *err = "the WAV file has no usable fmt/data chunks";
        goto fail;
    }
    if (channels != 1)
    {
        *err = "stereo WAV files are not supported: package the game with lovends, which converts sounds to mono";
        goto fail;
    }
    if (bits != 8 && bits != 16)
    {
        *err = "only 8 and 16 bit WAV files are supported";
        goto fail;
    }
    if (rate < 2000 || rate > 48000)
    {
        *err = "sample rate must be between 2000 and 48000 Hz";
        goto fail;
    }
    if (data_len == 0)
    {
        *err = "the WAV file contains no samples";
        goto fail;
    }
    if (data_len > LNDS_SAMPLE_MAX_BYTES)
    {
        *err = "the sound is larger than 1 MB: long audio must be a .wv music stream (lovends does that for long files)";
        goto fail;
    }

    s = calloc(1, sizeof(*s));
    if (s != NULL)
    {
        s->bytes = (data_len + 3u) & ~3u;
        s->data = malloc(s->bytes);
    }
    if (s == NULL || s->data == NULL)
    {
        free(s);
        s = NULL;
        *err = "out of memory";
        goto fail;
    }
    size_t got = fread(s->data, 1, data_len, f);
    memset(s->data + got, 0, s->bytes - got);
    if (bits == 8)
    {
        for (uint32_t i = 0; i < got; i++)
            s->data[i] ^= 0x80;                     // WAV is unsigned, the DS wants signed
    }
    s->refs = 1;
    s->rate = (uint16_t)rate;
    s->format = bits == 16 ? LNDS_FMT_PCM16 : LNDS_FMT_PCM8;
    s->frames = (uint32_t)got / (bits / 8);
    lnds_audio_hw_flush(s->data, s->bytes);
fail:
    fclose(f);
    return s;
}

void lnds_sample_ref(lnds_sample_t *s)
{
    s->refs++;
}

void lnds_sample_unref(lnds_sample_t *s)
{
    if (s == NULL || --s->refs > 0)
        return;
    bury(s->data);
    free(s);
}

lnds_sample_t *lnds_sample_from_pcm(const void *pcm, uint32_t frames, int bits,
                                    uint32_t rate, const char **err)
{
    if (bits != 8 && bits != 16)
    {
        *err = "only 8 and 16 bit sounds can be played";
        return NULL;
    }
    if (frames == 0)
    {
        *err = "the sound contains no samples";
        return NULL;
    }
    if (rate < 1000 || rate > 65535)
    {
        *err = "sample rate must be between 1000 and 65535 Hz";
        return NULL;
    }
    uint64_t data_len = (uint64_t)frames * (uint32_t)(bits / 8);
    if (data_len > LNDS_SAMPLE_MAX_BYTES)
    {
        *err = "the sound is larger than 1 MB";
        return NULL;
    }
    lnds_sample_t *s = calloc(1, sizeof(*s));
    if (s != NULL)
    {
        s->bytes = ((uint32_t)data_len + 3u) & ~3u;
        s->data = malloc(s->bytes);
    }
    if (s == NULL || s->data == NULL)
    {
        free(s);
        *err = "out of memory";
        return NULL;
    }
    memcpy(s->data, pcm, (size_t)data_len);
    memset(s->data + data_len, 0, s->bytes - (uint32_t)data_len);
    s->refs = 1;
    s->rate = (uint16_t)rate;
    s->format = bits == 16 ? LNDS_FMT_PCM16 : LNDS_FMT_PCM8;
    s->frames = frames;
    lnds_audio_hw_flush(s->data, s->bytes);
    return s;
}

bool lnds_stream_probe(const char *path, lnds_stream_info_t *info, const char **err)
{
    static const uint32_t rates[] = { 6000, 8000, 9600, 11025, 12000, 16000, 22050,
                                      24000, 32000, 44100, 48000, 64000, 88200, 96000, 192000 };
    FILE *f = lnds_fs_open(path);
    if (f == NULL)
    {
        *err = "cannot open the file";
        return false;
    }
    uint8_t h[32];
    size_t n = fread(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (n != sizeof(h) || memcmp(h, "wvpk", 4) != 0)
    {
        *err = "not a WavPack (.wv) file";
        return false;
    }
    uint16_t version = rd16(h + 8);
    if (version < 0x402 || version > 0x410)
    {
        *err = "unsupported WavPack version (need WavPack 4.x)";
        return false;
    }
    uint32_t flags = rd32(h + 24);
    uint32_t ri = (flags >> 23) & 0xF;
    if (ri >= 15)
    {
        *err = "unsupported WavPack sample rate";
        return false;
    }
    info->rate = rates[ri];
    info->channels = (flags & 4) ? 1 : 2;
    info->total_samples = rd32(h + 12);
    info->file_bytes = size > 0 ? (uint32_t)size : 0;
    if (info->rate < 4000 || info->rate > 48000)
    {
        *err = "WavPack sample rate must be between 4000 and 48000 Hz";
        return false;
    }
    return true;
}

// --- public: sources ---------------------------------------------------------------------------------------

static void asrc_defaults(lnds_asrc_t *a)
{
    memset(a, 0, sizeof(*a));
    a->volume = 127;
    a->pan = 64;
    a->pitch = 1024;
    a->voice = -1;
    a->state = LNDS_ASRC_STOPPED;
}

void lnds_asrc_init_static(lnds_asrc_t *a, lnds_sample_t *s)
{
    asrc_defaults(a);
    a->sample = s;
    lnds_sample_ref(s);
}

void lnds_asrc_init_stream(lnds_asrc_t *a, const char *path, const lnds_stream_info_t *info)
{
    asrc_defaults(a);
    a->stream = true;
    snprintf(a->path, sizeof(a->path), "%s", path);
    a->info = *info;
}

bool lnds_asrc_play(lnds_asrc_t *a)
{
    if (!hw_ready)
        return false;
    if (a->state == LNDS_ASRC_PLAYING)
        return true;
    if (!a->stream)
    {
        return static_play(a);              // a paused sound resumes from offset_frames
    }
    if (a->state == LNDS_ASRC_PAUSED && mus.owner == a)
    {
        mus.request = LNDS_MREQ_PLAY;
        music_push();
        a->state = LNDS_ASRC_PLAYING;
        return true;
    }
    if (!music_alloc())
        return false;
    if (mus.owner != NULL && mus.owner != a)
        mus.owner->state = LNDS_ASRC_STOPPED;
    if (mus.pending != NULL && mus.pending != a)
        mus.pending->state = LNDS_ASRC_STOPPED;
    if (mus.owner != NULL)
        music_detach(mus.owner, LNDS_ASRC_STOPPED);
    mus.pending = a;
    a->state = LNDS_ASRC_PLAYING;           // optimistic: it starts within a frame or two
    music_service();
    return true;
}

void lnds_asrc_pause(lnds_asrc_t *a)
{
    if (!hw_ready || a->state != LNDS_ASRC_PLAYING)
        return;
    if (!a->stream)
    {
        double played = elapsed_s(a) * (double)eff_rate(a);
        uint32_t f = a->offset_frames + (uint32_t)played;
        uint32_t align = a->sample->format == LNDS_FMT_PCM16 ? 2u : 4u;
        f -= f % align;
        a->offset_frames = f < a->sample->frames ? f : 0;
        voice_release(a, LNDS_ASRC_PAUSED);
        return;
    }
    if (mus.owner == a)
    {
        mus.request = LNDS_MREQ_PAUSE;
        music_push();
    }
    a->state = LNDS_ASRC_PAUSED;
}

void lnds_asrc_stop(lnds_asrc_t *a)
{
    if (!hw_ready)
    {
        a->state = LNDS_ASRC_STOPPED;
        return;
    }
    if (!a->stream)
    {
        a->offset_frames = 0;
        voice_release(a, LNDS_ASRC_STOPPED);
    }
    else
    {
        music_detach(a, LNDS_ASRC_STOPPED);
    }
}

void lnds_asrc_release(lnds_asrc_t *a)
{
    if (hw_ready && a->state != LNDS_ASRC_STOPPED)
        lnds_asrc_stop(a);
    if (hw_ready && a->stream && (mus.owner == a || mus.pending == a))
        music_detach(a, LNDS_ASRC_STOPPED);
    if (a->sample != NULL)
    {
        lnds_sample_unref(a->sample);
        a->sample = NULL;
    }
}

void lnds_asrc_update_params(lnds_asrc_t *a)
{
    if (!hw_ready)
        return;
    if (!a->stream)
    {
        if (a->voice >= 0 && voices[a->voice].owner == a)
            voice_push(a->voice);
    }
    else if (mus.owner == a)
    {
        music_push();
    }
}

void lnds_asrc_seek_frames(lnds_asrc_t *a, uint32_t frames)
{
    if (a->stream || a->sample == NULL)
        return;
    uint32_t align = a->sample->format == LNDS_FMT_PCM16 ? 2u : 4u;
    frames -= frames % align;
    if (frames >= a->sample->frames)
        frames = 0;
    a->offset_frames = frames;
    if (a->state == LNDS_ASRC_PLAYING && hw_ready)
    {
        // Restart from the new position.
        int ch = a->voice;
        if (ch >= 0 && voices[ch].owner == a)
        {
            voices[ch].gen = ++gen_counter;
            a->start_us = lnds_clock_us();
            voice_push(ch);
        }
    }
}

double lnds_asrc_duration(const lnds_asrc_t *a)
{
    if (!a->stream)
        return a->sample != NULL && a->sample->rate ? (double)a->sample->frames / a->sample->rate : -1.0;
    if (a->info.total_samples == 0xFFFFFFFFu || a->info.rate == 0)
        return -1.0;
    return (double)a->info.total_samples / a->info.rate;
}

double lnds_asrc_tell(const lnds_asrc_t *a)
{
    if (!a->stream)
    {
        double rate = a->sample != NULL ? (double)a->sample->rate : 1.0;
        double base = (double)a->offset_frames / rate;
        if (a->state != LNDS_ASRC_PLAYING)
            return base;
        double t = base + elapsed_s(a) * (double)a->pitch / 1024.0;
        double d = lnds_asrc_duration(a);
        if (d > 0 && t >= d)
            t = a->looping ? t - d * (double)(int)(t / d) : d;
        return t;
    }
    if (mus.owner != a || a->info.rate == 0)
        return 0.0;
    refresh_mstat();
    double t = (double)ipc.mstat.played / (double)a->info.rate;
    double d = lnds_asrc_duration(a);
    if (a->looping && d > 0)
        t -= d * (double)(int)(t / d);
    return t;
}

// --- microphone ---------------------------------------------------------------------------------------------------
//
// The ring is at least twice `keep`, so the samples handed out are never the
// ones the ARM7 is overwriting at that moment. The ARM9 never writes the ring
// after allocating it, so dropping its cache lines before a read is safe.

#define MIC_RING_MIN    1024u
#define MIC_RING_MAX    131072u         // 256 KB
#define MIC_KEEP_MAX    (MIC_RING_MAX / 2)

static struct
{
    int16_t *ring;
    uint32_t size, keep, rate;
    uint32_t rd;                        // samples taken out so far
    bool on;
} mic;

static void mic_push(void)
{
    lnds_audio_hw_flush(&ipc.mic, sizeof(ipc.mic));
    ipc.ctl.mic_seq++;
    flush_ctl();
}

static bool mic_pending(void)
{
    lnds_audio_hw_invalidate(&ipc.micstat, sizeof(ipc.micstat));
    return (ipc.micstat.applied >> 1) != (ipc.ctl.mic_seq & 0x7FFFFFFFu);
}

// Samples the ARM7 has written for the current recording (0 until it has
// taken the start command).
static uint32_t mic_written(void)
{
    if (!mic.on || mic_pending())
        return 0;
    return ipc.micstat.wr;
}

bool lnds_mic_start(uint32_t keep, uint32_t rate)
{
    if (!hw_ready || keep == 0 || rate < LNDS_MIC_RATE_MIN || rate > LNDS_MIC_RATE_MAX)
        return false;
    lnds_mic_stop();
    if (keep > MIC_KEEP_MAX)
        keep = MIC_KEEP_MAX;
    uint32_t size = MIC_RING_MIN;
    while (size < keep * 2)
        size <<= 1;
    int16_t *ring = lnds_audio_hw_alloc(size * sizeof(int16_t));
    if (ring == NULL)
        return false;
    mic.ring = ring;
    mic.size = size;
    mic.keep = keep;
    mic.rate = rate;
    mic.rd = 0;
    mic.on = true;
    ipc.mic.ring = (lnds_addr_t)ring;
    ipc.mic.ring_samples = size;
    ipc.mic.rate = rate;
    ipc.mic.on = 1;
    mic_push();
    return true;
}

void lnds_mic_stop(void)
{
    if (!mic.on)
        return;
    ipc.mic.on = 0;
    ipc.mic.ring = 0;
    mic_push();
    bury((uint8_t *)mic.ring);          // the ARM7 stops writing at its next vblank
    mic.ring = NULL;
    mic.on = false;
}

bool lnds_mic_recording(void)
{
    return mic.on;
}

uint32_t lnds_mic_rate(void)
{
    return mic.rate;
}

uint32_t lnds_mic_available(void)
{
    uint32_t w = mic_written();
    uint32_t n = w - mic.rd;
    if (n > mic.keep)
    {
        mic.rd = w - mic.keep;          // too slow: drop the oldest
        n = mic.keep;
    }
    return n;
}

// Copy n samples starting at sample number `from` (all already written).
static void mic_copy(int16_t *dst, uint32_t from, uint32_t n)
{
    uint32_t mask = mic.size - 1;
    while (n > 0)
    {
        uint32_t i = from & mask;
        uint32_t run = mic.size - i;
        if (run > n)
            run = n;
        lnds_audio_hw_invalidate(mic.ring + i, run * sizeof(int16_t));
        memcpy(dst, mic.ring + i, run * sizeof(int16_t));
        dst += run;
        from += run;
        n -= run;
    }
}

uint32_t lnds_mic_read(int16_t *dst, uint32_t max)
{
    uint32_t n = lnds_mic_available();
    if (n > max)
        n = max;
    mic_copy(dst, mic.rd, n);
    mic.rd += n;
    return n;
}

float lnds_mic_level(uint32_t n)
{
    uint32_t w = mic_written();
    if (n > w)
        n = w;
    if (n > mic.size / 2)
        n = mic.size / 2;
    if (n == 0)
        return 0.0f;
    int16_t buf[256];
    uint64_t sum = 0;
    for (uint32_t done = 0; done < n;)
    {
        uint32_t k = n - done < 256 ? n - done : 256;
        mic_copy(buf, w - n + done, k);
        for (uint32_t i = 0; i < k; i++)
            sum += (uint64_t)((int32_t)buf[i] * buf[i]);
        done += k;
    }
    // RMS of a full-scale sine is 32767 / sqrt(2).
    float level = sqrtf((float)sum / (float)n) * 1.41421356f / 32767.0f;
    return level > 1.0f ? 1.0f : level;
}

// --- statistics -------------------------------------------------------------------------------------------------

void lnds_audio_get_stats(lnds_audio_stats_t *s)
{
    memset(s, 0, sizeof(*s));
    s->available = hw_ready;
    if (!hw_ready)
        return;
    refresh_stat();
    refresh_mstat();
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
        s->voices_busy += (ipc.stat.voice[ch] & 1) ? 1 : 0;
    s->music_state = music_arm7_state();
    s->music_underruns = ipc.mstat.underruns;
    s->music_starved = ipc.mstat.starved;
    s->music_played = ipc.mstat.played;
    s->music_error = ipc.mstat.error;
    uint32_t used = mus.wr - ipc.mstat.ring_rd;
    s->ring_free = used > RING_BYTES ? 0 : RING_BYTES - used;
}

int lnds_audio_active_count(void)
{
    int n = 0;
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS; ch++)
        n += voices[ch].owner != NULL;
    if (mus.owner != NULL || mus.pending != NULL)
        n++;
    return n;
}

int lnds_audio_active_sources(lnds_asrc_t **out, int max)
{
    int n = 0;
    for (int ch = LNDS_SFX_FIRST; ch < LNDS_SND_CHANNELS && n < max; ch++)
    {
        if (voices[ch].owner != NULL)
            out[n++] = voices[ch].owner;
    }
    if (mus.owner != NULL && n < max)
        out[n++] = mus.owner;
    if (mus.pending != NULL && mus.pending != mus.owner && n < max)
        out[n++] = mus.pending;
    return n;
}
