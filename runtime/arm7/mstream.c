// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: music decoder (see mstream.h).

#include <string.h>

#include "mstream.h"
#include "wavpack.h"

// wputils.c keeps one static context on the ARM7 (no malloc there).
extern WavpackContext wavpackContext;

static char wv_error[80];
static int32_t pcm32[MSTREAM_CHUNK * 2];

// The decoder pulls its input through this callback. It never sees a short
// read in practice, because mstream_input_ready() keeps it from being called
// with less than a block's worth buffered.
static int32_t ring_read(void *userdata, void *dst, int32_t n)
{
    mstream_t *m = (mstream_t *)userdata;
    uint32_t avail = *m->wr - m->rd;
    if ((uint32_t)n > avail)
        n = (int32_t)avail;
    uint8_t *d = (uint8_t *)dst;
    uint32_t pos = m->rd & (LNDS_MUSIC_RING_BYTES - 1);
    uint32_t first = LNDS_MUSIC_RING_BYTES - pos;
    if ((uint32_t)n <= first)
    {
        memcpy(d, m->ring + pos, (size_t)n);
    }
    else
    {
        memcpy(d, m->ring + pos, first);
        memcpy(d + first, m->ring, (size_t)n - first);
    }
    m->rd += (uint32_t)n;
    return n;
}

void mstream_init(mstream_t *m, const uint8_t *ring, volatile const uint32_t *wr,
                  volatile const uint32_t *done)
{
    memset(m, 0, sizeof(*m));
    m->ring = ring;
    m->wr = wr;
    m->done = done;
}

uint32_t mstream_avail(const mstream_t *m)
{
    return *m->wr - m->rd;
}

bool mstream_input_ready(const mstream_t *m, uint32_t needed)
{
    return mstream_avail(m) >= needed || *m->done != 0;
}

int mstream_open(mstream_t *m)
{
    if (!mstream_input_ready(m, MSTREAM_MIN_INPUT))
        return 0;
    WavpackContext *w = WavpackOpenFileInput(ring_read, m, wv_error);
    if (w == NULL)
    {
        m->error = LNDS_MERR_OPEN;
        return -1;
    }
    int nch = WavpackGetReducedChannels(w);
    if (nch < 1 || nch > 2)
    {
        m->error = LNDS_MERR_FORMAT;
        return -1;
    }
    m->channels = (uint8_t)nch;
    m->bytes = (uint8_t)WavpackGetBytesPerSample(w);
    m->rate = WavpackGetSampleRate(w);
    m->total = WavpackGetNumSamples(w);
    m->pos = 0;
    if (m->rate < 4000 || m->rate > 48000)
    {
        m->error = LNDS_MERR_FORMAT;
        return -1;
    }
    m->open = true;
    return 1;
}

static inline int16_t to16(int32_t v, int shift)
{
    // shift > 0: drop low bits (24/32-bit files); < 0: scale up (8-bit files)
    if (shift > 0)
        v >>= shift;
    else if (shift < 0)
        v = (int32_t)((uint32_t)v << (-shift));
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

uint32_t mstream_decode(mstream_t *m, int16_t *left, int16_t *right, uint32_t n)
{
    if (!m->open)
        return 0;
    if (n > MSTREAM_CHUNK)
        n = MSTREAM_CHUNK;
    if (m->total != 0xFFFFFFFFu)
    {
        if (m->pos >= m->total)
            return 0;
        if (n > m->total - m->pos)
            n = m->total - m->pos;
    }
    uint32_t got = WavpackUnpackSamples(&wavpackContext, pcm32, n);
    if (got == 0)
        return 0;
    m->pos += got;

    int shift = ((int)m->bytes - 2) * 8;
    if (m->channels == 2)
    {
        for (uint32_t i = 0; i < got; i++)
        {
            left[i] = to16(pcm32[2 * i], shift);
            right[i] = to16(pcm32[2 * i + 1], shift);
        }
    }
    else
    {
        for (uint32_t i = 0; i < got; i++)
            left[i] = to16(pcm32[i], shift);
    }
    return got;
}
