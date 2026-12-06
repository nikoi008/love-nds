// SPDX-License-Identifier: Zlib
//
// love-nds host test build: a software model of the DS sound chip
// (arm7/snd7_hw.h) plus the glue that runs the real ARM7 driver in-process.
//
// Modelled: 16 channels with PCM8/PCM16 data, one-shot and looping playback,
// the channel timer (same integer rate arithmetic as the hardware), volume and
// panning (0 left .. 127 right), master volume, and the TIMER0/TIMER1 pair that
// counts the samples the music channel has played.
//
// Outputs (optional):
//  * a stereo 32768 Hz mix, to listen to or analyse;
//  * "taps": every sample each channel consumed, before volume and pan, so a
//    test can compare lossless music with the original bit for bit.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "snd7.h"
#include "snd7_hw.h"
#include "audio/audio_hw.h"
#include "host.h"

#define OUT_RATE        32768.0
#define FRAME_SECONDS   (16715e-6)      // plat_host.c: one vblank
#define BUS_CLOCK_HALF  16756991.0      // channel timer clock

typedef struct
{
    bool on;
    const uint8_t *data;
    uint32_t len;                       // bytes
    uint32_t loop_start;                // bytes
    int format, loop, volume, pan;
    double rate;                        // real hardware sample rate
    double pos;                         // in samples
} chan_t;

static chan_t ch[LNDS_SND_CHANNELS];
static int master = 127;
static bool timer_on;
static uint16_t counter;
static double timer_rate;

static lnds_ipc_t *ipc_ptr;

// capture
static char wav_path[512], tap_prefix[512];
static bool capturing;
static int16_t *mix;
static size_t mix_len, mix_cap;                 // stereo frames
static FILE *tap[LNDS_SND_CHANNELS];
static double out_carry;
static unsigned long total_frames;

// --- lnds_audio_hw_* (the ARM9 side of the platform layer) ----------------------

bool lnds_audio_hw_start(lnds_ipc_t *ipc)
{
    ipc_ptr = ipc;
    snd7_init(ipc);
    return ipc->stat.magic == LNDS_IPC_MAGIC;
}

void lnds_audio_hw_flush(const void *p, size_t n) { (void)p; (void)n; }
void lnds_audio_hw_invalidate(const void *p, size_t n) { (void)p; (void)n; }

void *lnds_audio_hw_alloc(size_t n)
{
    size_t sz = (n + 31) & ~(size_t)31;
    void *p = aligned_alloc(32, sz);
    if (p != NULL)
        memset(p, 0, sz);
    return p;
}

// --- snd7_hw.h (the ARM7 side) ------------------------------------------------------

static double chan_rate(int rate)
{
    return BUS_CLOCK_HALF / (double)(0x1000000 / (uint32_t)rate);
}

void snd7_hw_voice_start(int c, lnds_addr_t data, uint32_t length_words,
                         uint32_t loop_start_words, int rate, int format,
                         int loop, int volume, int pan)
{
    chan_t *h = &ch[c];
    h->on = true;
    h->data = (const uint8_t *)data;
    h->len = length_words * 4;
    h->loop_start = loop_start_words * 4;
    h->format = format;
    h->loop = loop;
    h->volume = volume;
    h->pan = pan;
    h->rate = chan_rate(rate);
    h->pos = 0;
}

void snd7_hw_voice_stop(int c) { ch[c].on = false; }

void snd7_hw_voice_update(int c, int rate, int volume, int pan)
{
    ch[c].rate = chan_rate(rate);
    ch[c].volume = volume;
    ch[c].pan = pan;
}

bool snd7_hw_voice_busy(int c) { return ch[c].on; }

void snd7_hw_master_volume(int volume) { master = volume; }

static void music_chan(int c, lnds_addr_t ring, uint32_t samples, int rate, int volume, int pan)
{
    snd7_hw_voice_start(c, ring, samples / 2, 0, rate, LNDS_FMT_PCM16, 1, volume, pan);
}

void snd7_hw_music_start(int nch, lnds_addr_t out_l, lnds_addr_t out_r,
                         uint32_t samples, int rate, int volume, int pan)
{
    if (nch == 2)
    {
        music_chan(LNDS_MUSIC_CH_L, out_l, samples, rate, volume, 0);
        music_chan(LNDS_MUSIC_CH_R, out_r, samples, rate, volume, 127);
    }
    else
    {
        music_chan(LNDS_MUSIC_CH_L, out_l, samples, rate, volume, pan);
    }
    timer_on = true;
    counter = 0;
    timer_rate = chan_rate(rate);
}

void snd7_hw_music_stop(void)
{
    ch[LNDS_MUSIC_CH_L].on = false;
    ch[LNDS_MUSIC_CH_R].on = false;
    timer_on = false;
}

void snd7_hw_music_update(int nch, int rate, int volume, int pan)
{
    snd7_hw_voice_update(LNDS_MUSIC_CH_L, rate, volume, nch == 2 ? 0 : pan);
    if (nch == 2)
        snd7_hw_voice_update(LNDS_MUSIC_CH_R, rate, volume, 127);
    timer_rate = chan_rate(rate);
}

uint16_t snd7_hw_music_counter(void) { return counter; }

// --- microphone ------------------------------------------------------------------------
//
// A simulated microphone: a 440 Hz sine at a quarter of full scale, delivered
// at the requested rate, one frame's worth per vblank (the DS delivers it from
// a timer interrupt). LNDS_HOST_MIC=silent makes it deliver zeros.

static bool mic_running;
static double mic_rate, mic_carry, mic_phase;

void snd7_hw_mic_start(int rate)
{
    mic_running = true;
    mic_rate = rate;
    mic_carry = 0;
}

void snd7_hw_mic_stop(void) { mic_running = false; }

static void mic_frame(void)
{
    if (!mic_running)
        return;
    static int silent = -1;
    if (silent < 0)
    {
        const char *e = getenv("LNDS_HOST_MIC");
        silent = e != NULL && strcmp(e, "silent") == 0;
    }
    double want = mic_rate * FRAME_SECONDS + mic_carry;
    int n = (int)want;
    mic_carry = want - n;
    for (int i = 0; i < n && mic_running; i++)
    {
        mic_phase += 440.0 / mic_rate;
        mic_phase -= (double)(int)mic_phase;
        snd7_mic_sample(silent ? 0 : (int16_t)(8192.0 * sin(2.0 * M_PI * mic_phase)));
    }
}

// --- the sound chip ------------------------------------------------------------------------

static inline int sample_at(const chan_t *h, uint32_t i)
{
    // i: sample index (relative to the start of the data)
    if (h->format == LNDS_FMT_PCM16)
    {
        const int16_t *p = (const int16_t *)(const void *)h->data;
        return p[i];
    }
    return (int8_t)h->data[i] << 8;
}

static inline uint32_t frame_len(const chan_t *h)
{
    return h->len / (h->format == LNDS_FMT_PCM16 ? 2u : 1u);
}

static inline uint32_t loop_len(const chan_t *h)
{
    return (h->len - h->loop_start) / (h->format == LNDS_FMT_PCM16 ? 2u : 1u);
}

static inline uint32_t loop_first(const chan_t *h)
{
    return h->loop_start / (h->format == LNDS_FMT_PCM16 ? 2u : 1u);
}

// Index to read for a position that may be past the end (loops wrap).
static bool resolve(const chan_t *h, uint64_t p, uint32_t *idx)
{
    uint32_t n = frame_len(h);
    if (p < n)
    {
        *idx = (uint32_t)p;
        return true;
    }
    if (!h->loop || loop_len(h) == 0)
        return false;
    *idx = loop_first(h) + (uint32_t)((p - n) % loop_len(h));
    return true;
}

static void tap_write(int c, int v)
{
    if (tap_prefix[0] == '\0')
        return;
    if (tap[c] == NULL)
    {
        char name[600];
        snprintf(name, sizeof(name), "%s_ch%d.raw", tap_prefix, c);
        tap[c] = fopen(name, "wb");
        if (tap[c] == NULL)
            return;
    }
    int16_t s = (int16_t)v;
    fwrite(&s, 2, 1, tap[c]);
}

static void mix_frame(void)
{
    double want = OUT_RATE * FRAME_SECONDS + out_carry;
    size_t nout = (size_t)want;
    out_carry = want - (double)nout;
    double span = (double)nout / OUT_RATE;

    // Consumed samples (for the taps and the music counter).
    for (int c = 0; c < LNDS_SND_CHANNELS; c++)
    {
        chan_t *h = &ch[c];
        if (!h->on)
            continue;
        uint64_t p0 = (uint64_t)h->pos, p1 = (uint64_t)(h->pos + h->rate * span);
        for (uint64_t p = p0; p < p1; p++)
        {
            uint32_t idx;
            if (!resolve(h, p, &idx))
                break;
            if (capturing)
                tap_write(c, sample_at(h, idx));
            if (c == LNDS_MUSIC_CH_L && timer_on)
                counter++;
        }
    }

    if (capturing)
    {
        if (mix_len + nout > mix_cap)
        {
            mix_cap = (mix_len + nout) * 2 + 4096;
            mix = realloc(mix, mix_cap * 2 * sizeof(int16_t));
        }
        for (size_t k = 0; k < nout; k++)
        {
            int32_t l = 0, r = 0;
            for (int c = 0; c < LNDS_SND_CHANNELS; c++)
            {
                const chan_t *h = &ch[c];
                if (!h->on)
                    continue;
                uint32_t idx;
                if (!resolve(h, (uint64_t)(h->pos + h->rate * ((double)k / OUT_RATE)), &idx))
                    continue;
                int v = sample_at(h, idx);
                l += v * h->volume / 127 * (127 - h->pan) / 127;
                r += v * h->volume / 127 * h->pan / 127;
            }
            l = l * master / 127;
            r = r * master / 127;
            mix[(mix_len + k) * 2] = (int16_t)(l > 32767 ? 32767 : (l < -32768 ? -32768 : l));
            mix[(mix_len + k) * 2 + 1] = (int16_t)(r > 32767 ? 32767 : (r < -32768 ? -32768 : r));
        }
        mix_len += nout;
    }

    // Advance, and end one-shot sounds.
    for (int c = 0; c < LNDS_SND_CHANNELS; c++)
    {
        chan_t *h = &ch[c];
        if (!h->on)
            continue;
        h->pos += h->rate * span;
        if (!h->loop && h->pos >= frame_len(h))
        {
            h->on = false;
            if (c == LNDS_MUSIC_CH_L)
                timer_on = false;
        }
        else if (h->loop && loop_len(h) > 0 && h->pos >= frame_len(h))
        {
            h->pos = loop_first(h) + fmod(h->pos - frame_len(h), (double)loop_len(h));
        }
    }
    total_frames++;
}

void host_audio_vblank(void)
{
    mic_frame();                    // the microphone samples of the last frame
    snd7_vblank();                  // the ARM7 driver acts at each vblank...
    mix_frame();                    // ...then one frame of sound is produced
}

void host_audio_capture(const char *wav, const char *taps)
{
    snprintf(wav_path, sizeof(wav_path), "%s", wav ? wav : "");
    snprintf(tap_prefix, sizeof(tap_prefix), "%s", taps ? taps : "");
    capturing = (wav && wav[0]) || (taps && taps[0]);
}

void host_audio_finish(void)
{
    for (int c = 0; c < LNDS_SND_CHANNELS; c++)
    {
        if (tap[c] != NULL)
        {
            fclose(tap[c]);
            tap[c] = NULL;
        }
    }
    if (wav_path[0] != '\0' && mix != NULL)
    {
        FILE *f = fopen(wav_path, "wb");
        if (f != NULL)
        {
            uint32_t data_bytes = (uint32_t)(mix_len * 4);
            uint32_t hdr[11] = { 0x46464952u, 36 + data_bytes, 0x45564157u, 0x20746D66u, 16,
                                 0x00020001u, 32768, 32768 * 4, 0x00100004u, 0x61746164u, data_bytes };
            fwrite(hdr, 4, 11, f);
            fwrite(mix, 4, mix_len, f);
            fclose(f);
        }
    }
    free(mix);
    mix = NULL;
    mix_len = mix_cap = 0;
}
