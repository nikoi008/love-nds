// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: sound driver core.
//
// Sound effects: the ARM9 describes each voice in a mailbox (audio_ipc.h);
// this code starts, updates and stops the matching hardware channel, and
// reports busy/finished back.
//
// Music: a WavPack file is decoded here (the ARM9 stays free for Lua) into
// two PCM ring buffers that the hardware plays in a loop, the technique of
// the classic "streaming" examples. A hardware timer pair counts the samples
// played, which tells us how much of the ring is free to refill; the ring is
// kept about 90 % full, so a late vblank does not make the music stutter.

#include <string.h>

#include "mstream.h"
#include "snd7.h"
#include "snd7_hw.h"

#define N               LNDS_MUSIC_OUT_SAMPLES
#define GUARD           128                 // samples never overwritten ahead of the play cursor
#define MAX_PER_PUMP    2048                // bounds the decode time of one vblank

static volatile lnds_ipc_t *ipc;

static uint32_t voice_gen[LNDS_SND_CHANNELS];
static uint32_t voice_applied[LNDS_SND_CHANNELS];
static uint32_t music_applied;
static uint32_t last_master = 0xFFFFFFFFu;

typedef struct
{
    int state;                  // LNDS_MST_*
    uint32_t gen;
    mstream_t ms;
    bool hw_on;                 // the hardware channels are running
    bool loop;
    bool eof;                   // the decoder reached the end of a non-looping file
    uint8_t empty_reopens;      // consecutive reopens that produced no samples
    uint32_t decoded;           // samples written into the rings since the start
    uint32_t played;            // samples the hardware has played
    uint32_t origin;            // sample number that sits at ring index 0
    uint32_t end_total;         // `decoded` at end of file
    uint16_t last_counter;
    uint8_t channels;
    uint8_t volume, pan;
    uint16_t pitch;
    uint32_t rate;
    uint32_t underruns, starved;
    int error;
} music_t;

static music_t mu;

static inline int16_t *out_l(void) { return (int16_t *)ipc->music.out; }
static inline int16_t *out_r(void) { return (int16_t *)ipc->music.out + N; }

// --- sound effect voices -------------------------------------------------------

static void apply_voice(int v)
{
    const volatile lnds_voice_cmd_t *c = &ipc->voice[v];
    int active = c->active;
    uint32_t gen = c->gen;
    if (!active)
    {
        snd7_hw_voice_stop(v);
        voice_gen[v] = gen;
        return;
    }
    if (gen != voice_gen[v])
    {
        voice_gen[v] = gen;
        snd7_hw_voice_start(v, c->data, c->length_words, c->loop_start_words,
                            c->rate, c->format, c->loop, c->volume, c->pan);
    }
    else
    {
        snd7_hw_voice_update(v, c->rate, c->volume, c->pan);
    }
}

static void voices_pump(void)
{
    for (int v = LNDS_SFX_FIRST; v < LNDS_SND_CHANNELS; v++)
    {
        uint32_t seq = ipc->ctl.seq[v];
        if (seq != voice_applied[v])
        {
            apply_voice(v);
            voice_applied[v] = seq;
        }
        // The applied sequence number and the busy bit share one word, so the
        // ARM9 never sees one without the other.
        ipc->stat.voice[v] = (voice_applied[v] << 1) | (snd7_hw_voice_busy(v) ? 1u : 0u);
    }
}

// --- music ---------------------------------------------------------------------

static void publish_music(void)
{
    ipc->stat.music = (music_applied << 8) | (uint32_t)mu.state;
}

static void publish_music_stats(void)
{
    volatile lnds_music_stat_t *s = &ipc->mstat;
    s->ring_rd = mu.ms.rd;
    s->played = mu.played;
    s->underruns = mu.underruns;
    s->starved = mu.starved;
    s->error = (uint8_t)mu.error;
}

static uint32_t hw_rate(void)
{
    uint32_t r = (mu.rate * (uint32_t)mu.pitch) >> 10;
    if (r < 2000)
        r = 2000;
    if (r > 65000)
        r = 65000;
    return r;
}

static void reverse16(int16_t *a, uint32_t n)
{
    for (uint32_t i = 0, j = n - 1; i < j; i++, j--)
    {
        int16_t t = a[i];
        a[i] = a[j];
        a[j] = t;
    }
}

// Rotate a ring left by k samples (three reversals, no scratch memory).
static void rotate16(int16_t *a, uint32_t n, uint32_t k)
{
    if (k == 0 || k >= n)
        return;
    reverse16(a, k);
    reverse16(a + k, n - k);
    reverse16(a, n);
}

static void music_hw_start(void)
{
    snd7_hw_music_start(mu.channels, (lnds_addr_t)out_l(), (lnds_addr_t)out_r(), N,
                        (int)hw_rate(), mu.volume, mu.pan);
    mu.hw_on = true;
    mu.last_counter = snd7_hw_music_counter();
}

// Fold the hardware's sample counter into `played`.
static void music_account(void)
{
    if (!mu.hw_on)
        return;
    uint16_t c = snd7_hw_music_counter();
    mu.played += (uint16_t)(c - mu.last_counter);
    mu.last_counter = c;
}

static void music_stop(int new_state)
{
    snd7_hw_music_stop();
    mu.hw_on = false;
    mu.state = new_state;
}

static void music_pause(void)
{
    if (mu.state != LNDS_MST_PLAYING)
        return;
    music_account();
    if (mu.hw_on)
    {
        snd7_hw_music_stop();
        mu.hw_on = false;
    }
    // The hardware restarts at ring index 0: move the unplayed samples there.
    uint32_t cursor = (mu.played - mu.origin) & (N - 1);
    rotate16(out_l(), N, cursor);
    if (mu.channels == 2)
        rotate16(out_r(), N, cursor);
    mu.origin = mu.played;
    mu.state = LNDS_MST_PAUSED;
}

static void music_resume(void)
{
    if (mu.state != LNDS_MST_PAUSED)
        return;
    mu.state = LNDS_MST_PLAYING;
    if (mu.decoded - mu.played >= N / 2 || mu.eof)
        music_hw_start();               // else the pump starts it once primed
}

static void music_begin(const volatile lnds_music_cmd_t *c)
{
    if (mu.hw_on)
        snd7_hw_music_stop();
    memset(&mu, 0, sizeof(mu));
    mu.gen = c->gen;
    mu.loop = c->loop != 0;
    mu.volume = c->volume;
    mu.pan = c->pan;
    mu.pitch = c->pitch ? c->pitch : 1024;
    mu.state = LNDS_MST_PLAYING;
    mstream_init(&mu.ms, (const uint8_t *)c->ring, &ipc->ctl.ring_wr, &ipc->ctl.input_done);
    memset(out_l(), 0, 2 * N * sizeof(int16_t));
    // Reset before the request is acknowledged: the ARM9 trusts ring_rd once
    // it sees the acknowledgement.
    ipc->mstat.ring_rd = 0;
    ipc->mstat.played = 0;
    ipc->mstat.rate = 0;
    ipc->mstat.channels = 0;
    ipc->mstat.total_samples = 0xFFFFFFFFu;
    ipc->mstat.error = 0;
}

static void music_command(void)
{
    uint32_t seq = ipc->ctl.music_seq;
    if (seq == music_applied)
        return;
    const volatile lnds_music_cmd_t *c = &ipc->music;
    switch (c->request)
    {
        case LNDS_MREQ_STOP:
            music_stop(LNDS_MST_STOPPED);
            break;
        case LNDS_MREQ_PLAY:
            if (c->gen != mu.gen || mu.state == LNDS_MST_STOPPED)
                music_begin(c);
            else if (mu.state == LNDS_MST_PAUSED)
                music_resume();
            break;
        case LNDS_MREQ_PAUSE:
            music_pause();
            break;
        default:
            break;
    }
    // Live parameters.
    mu.volume = c->volume;
    mu.pan = c->pan;
    mu.pitch = c->pitch ? c->pitch : 1024;
    mu.loop = c->loop != 0;
    if (mu.hw_on)
        snd7_hw_music_update(mu.channels, (int)hw_rate(), mu.volume, mu.pan);
    music_applied = seq;
    publish_music();
}

static void music_set_error(int err, int state)
{
    mu.error = err;
    music_stop(state);
    publish_music();
}

// Decode (or, after the end of a file, write silence) until `want` more
// samples are in the rings or the input runs dry.
static void music_fill(uint32_t want)
{
    int16_t *l = out_l(), *r = out_r();
    while (want > 0)
    {
        uint32_t idx = (mu.decoded - mu.origin) & (N - 1);
        uint32_t chunk = want;
        if (chunk > MSTREAM_CHUNK)
            chunk = MSTREAM_CHUNK;
        if (chunk > N - idx)
            chunk = N - idx;                // never wrap inside one call

        if (mu.eof)
        {
            memset(l + idx, 0, chunk * sizeof(int16_t));
            if (mu.channels == 2)
                memset(r + idx, 0, chunk * sizeof(int16_t));
            mu.decoded += chunk;
            want -= chunk;
            continue;
        }
        if (!mu.ms.open)
        {
            int rc = mstream_open(&mu.ms);
            if (rc == 0)
            {
                if (mu.hw_on)
                    mu.starved++;
                return;
            }
            if (rc < 0)
            {
                music_set_error(mu.ms.error, LNDS_MST_ERROR);
                return;
            }
            mu.channels = mu.ms.channels;
            mu.rate = mu.ms.rate;
            ipc->mstat.rate = mu.rate;
            ipc->mstat.channels = mu.channels;
            ipc->mstat.total_samples = mu.ms.total;
            continue;
        }
        if (!mstream_input_ready(&mu.ms, MSTREAM_MIN_INPUT))
        {
            mu.starved++;
            return;
        }
        uint32_t got = mstream_decode(&mu.ms, l + idx, r + idx, chunk);
        if (got == 0)
        {
            // Only files that declare their length can loop (see mstream.h).
            if (mu.loop && mu.ms.total != 0xFFFFFFFFu)
            {
                // Reopen at the start of the next copy of the file. A file
                // that opens but holds no samples must not spin forever.
                if (++mu.empty_reopens > 2)
                {
                    music_set_error(LNDS_MERR_DECODE, LNDS_MST_ERROR);
                    return;
                }
                mu.ms.open = false;
                continue;
            }
            mu.eof = true;
            mu.end_total = mu.decoded;
            continue;
        }
        mu.empty_reopens = 0;
        mu.decoded += got;
        want -= got;
    }
}

static void music_pump(void)
{
    if (mu.state != LNDS_MST_PLAYING)
    {
        publish_music_stats();
        return;
    }
    music_account();

    // The hardware ran past what was decoded: the decoder was too slow. Carry
    // on from the play cursor.
    if (mu.hw_on && (int32_t)(mu.decoded - mu.played) < 0)
    {
        mu.underruns++;
        mu.decoded = mu.played;
    }

    uint32_t ahead = mu.decoded - mu.played;
    uint32_t target = mu.hw_on ? (uint32_t)(N - GUARD) : (uint32_t)(N / 2);
    if (ahead < target)
    {
        uint32_t want = target - ahead;
        if (want > MAX_PER_PUMP)
            want = MAX_PER_PUMP;
        music_fill(want);
        if (mu.state != LNDS_MST_PLAYING)
        {
            publish_music_stats();
            return;
        }
    }

    if (!mu.hw_on && mu.ms.open && (mu.decoded - mu.played >= (uint32_t)(N / 2) || mu.eof))
        music_hw_start();

    // A non-looping stream ends when everything decoded has been played.
    if (mu.eof && mu.hw_on && mu.played >= mu.end_total)
    {
        music_stop(LNDS_MST_ENDED);
        publish_music();
    }
    publish_music_stats();
}

// --- microphone --------------------------------------------------------------------
//
// The timer interrupt stores one sample per call into the ARM9's ring and
// publishes the count; it is the only writer of micstat.wr. Commands are
// applied at vblank: the timer is stopped before the ring changes.

static volatile int16_t *mic_ring;
static uint32_t mic_mask;
static volatile uint32_t mic_wr;
static uint32_t mic_applied;
static bool mic_on;

void snd7_mic_sample(int16_t s)
{
    if (mic_ring == NULL)
        return;
    uint32_t w = mic_wr;
    mic_ring[w & mic_mask] = s;
    mic_wr = w + 1;
    ipc->micstat.wr = w + 1;
}

static void mic_command(void)
{
    uint32_t seq = ipc->ctl.mic_seq;
    if (seq == mic_applied)
        return;
    mic_applied = seq;
    if (mic_on)
    {
        snd7_hw_mic_stop();
        mic_on = false;
    }
    mic_ring = NULL;
    const volatile lnds_mic_cmd_t *c = &ipc->mic;
    uint32_t n = c->ring_samples;
    uint32_t rate = c->rate;
    if (c->on && c->ring != 0 && n != 0 && (n & (n - 1)) == 0 &&
        rate >= LNDS_MIC_RATE_MIN && rate <= LNDS_MIC_RATE_MAX)
    {
        mic_mask = n - 1;
        mic_wr = 0;
        ipc->micstat.wr = 0;
        mic_ring = (volatile int16_t *)c->ring;
        mic_on = true;
        snd7_hw_mic_start((int)rate);
    }
    ipc->micstat.applied = (seq << 1) | (mic_on ? 1u : 0u);
}

// --- entry points --------------------------------------------------------------------

void snd7_init(lnds_ipc_t *p)
{
    ipc = p;
    memset(voice_gen, 0, sizeof(voice_gen));
    memset(voice_applied, 0, sizeof(voice_applied));
    music_applied = 0;
    last_master = 0xFFFFFFFFu;
    memset(&mu, 0, sizeof(mu));
    mu.state = LNDS_MST_STOPPED;
    ipc->stat.version = LNDS_IPC_VERSION;
    ipc->stat.pumps = 0;
    for (int v = 0; v < LNDS_SND_CHANNELS; v++)
        ipc->stat.voice[v] = 0;
    ipc->stat.music = LNDS_MST_STOPPED;
    ipc->mstat.total_samples = 0xFFFFFFFFu;
    if (mic_on)
        snd7_hw_mic_stop();
    mic_on = false;
    mic_ring = NULL;
    mic_applied = ipc->ctl.mic_seq;
    ipc->micstat.applied = mic_applied << 1;
    ipc->micstat.wr = 0;
    ipc->stat.magic = LNDS_IPC_MAGIC;       // last: the ARM9 waits for it
}

void snd7_vblank(void)
{
    if (ipc == NULL || ipc->stat.magic != LNDS_IPC_MAGIC)
        return;
    uint32_t master = ipc->ctl.master_volume;
    if (master != last_master)
    {
        last_master = master;
        snd7_hw_master_volume((int)(master > 127 ? 127 : master));
    }
    voices_pump();
    music_command();
    mic_command();
    music_pump();
    ipc->stat.pumps++;
}
