// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: the music decoder. Portable C (also built for the host
// tests): reads a WavPack file from a byte ring that the ARM9 fills, and
// produces 16-bit PCM.

#ifndef LNDS_ARM7_MSTREAM_H
#define LNDS_ARM7_MSTREAM_H

#include <stdbool.h>
#include <stdint.h>

#include "audio_ipc.h"

#define MSTREAM_CHUNK       256     // samples decoded per call at most
#define MSTREAM_MIN_INPUT   6144    // bytes that must be buffered before decoding

typedef struct
{
    const uint8_t *ring;            // LNDS_MUSIC_RING_BYTES, power of two
    volatile const uint32_t *wr;    // producer counter (ARM9)
    volatile const uint32_t *done;  // producer finished
    uint32_t rd;                    // consumer counter (here)

    bool open;
    uint8_t channels;               // 1 or 2 (what is decoded)
    uint8_t bytes;                  // bytes per sample in the file
    uint32_t rate;
    uint32_t total;                 // total samples, 0xFFFFFFFF unknown
    uint32_t pos;                   // samples decoded since mstream_open
    int error;                      // LNDS_MERR_*
} mstream_t;

// Point the stream at its input; rd starts at 0.
void mstream_init(mstream_t *m, const uint8_t *ring, volatile const uint32_t *wr,
                  volatile const uint32_t *done);

// Bytes the ARM9 has written that have not been consumed.
uint32_t mstream_avail(const mstream_t *m);

// True when decoding may proceed: enough input is buffered, or the producer
// has finished. (Decoding with less would make the decoder mistake a short
// read for corrupt data.)
bool mstream_input_ready(const mstream_t *m, uint32_t needed);

// Open the WavPack stream (reads the first block header). Returns 1 when
// opened, 0 when more input is needed first, -1 on error (m->error set).
int mstream_open(mstream_t *m);

// Decode up to n (<= MSTREAM_CHUNK) samples. Mono goes to L only. Returns the
// number produced; 0 means the end of the stream (or an error: m->error).
// The end is the length the file declares: when the ARM9 loops a file it
// feeds the next copy right behind it, and the decoder must not run on into
// that copy's first block (it would look for a block that continues the
// sample count, and skip the whole ring searching for one). Files that do
// not declare their length cannot be looped.
uint32_t mstream_decode(mstream_t *m, int16_t *left, int16_t *right, uint32_t n);

#endif // LNDS_ARM7_MSTREAM_H
