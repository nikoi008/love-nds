// SPDX-License-Identifier: Zlib
//
// love-nds: audio protocol shared by the ARM9 (Lua, game) and the ARM7
// (sound driver, WavPack decoder).
//
// One lnds_ipc_t lives in ARM9 main RAM; the ARM9 sends its address to the
// ARM7 once (FIFO). Rules that keep two CPUs and a data cache consistent:
//
// * Every member below starts on a 32-byte cache line and is padded to whole
//   lines, and each line has exactly ONE writer. The ARM9 flushes the lines
//   it writes (DC_FlushRange) and invalidates the lines the ARM7 writes
//   (DC_InvalidateRange) before reading them. The ARM7 has no data cache.
// * Voice and music parameters are protected by sequence numbers: the ARM9
//   writes the parameters, flushes them, and only then increments the
//   sequence number (and flushes that). The ARM7 applies the parameters when
//   the sequence number differs from the last one it applied, and then
//   reports the number back inside its status word.
// * Anything the ARM9 must read together is packed into ONE 32-bit word
//   (a sequence number and the busy bit, for example), so it can never see a
//   half-updated pair.
//
// The structures are also used by the host test build (64-bit pointers), so
// addresses are lnds_addr_t and the cache-line asserts only apply on the DS.

#ifndef LNDS_AUDIO_IPC_H
#define LNDS_AUDIO_IPC_H

#include <stdint.h>

typedef uintptr_t lnds_addr_t;      // main RAM address (32 bits on the DS)

#define LNDS_FIFO_CHANNEL       14  // FIFO_USER_07: ARM9 -> ARM7, carries &ipc

#define LNDS_SND_CHANNELS       16  // hardware channels
#define LNDS_MUSIC_CH_L         0   // reserved for the music stream
#define LNDS_MUSIC_CH_R         1
#define LNDS_SFX_FIRST          2   // sound effects use channels 2..15
#define LNDS_SFX_VOICES         (LNDS_SND_CHANNELS - LNDS_SFX_FIRST)

#define LNDS_IPC_MAGIC          0x4C4E4453u     // "LNDS"
#define LNDS_IPC_VERSION        2u              // 2: microphone

#define LNDS_MIC_RATE_MIN       4000            // Hz
#define LNDS_MIC_RATE_MAX       32768

#define LNDS_MUSIC_RING_BYTES   32768           // input ring (power of two)
#define LNDS_MUSIC_OUT_SAMPLES  4096            // output ring, per channel (power of two)

#define LNDS_ALIGN32            __attribute__((aligned(32)))

enum { LNDS_FMT_PCM8 = 0, LNDS_FMT_PCM16 = 1 };

// Music request (ARM9 -> ARM7) and state (ARM7 -> ARM9).
enum { LNDS_MREQ_STOP = 0, LNDS_MREQ_PLAY = 1, LNDS_MREQ_PAUSE = 2 };
enum { LNDS_MST_STOPPED = 0, LNDS_MST_PLAYING = 1, LNDS_MST_PAUSED = 2,
       LNDS_MST_ENDED = 3, LNDS_MST_ERROR = 4 };
enum { LNDS_MERR_NONE = 0, LNDS_MERR_OPEN = 1, LNDS_MERR_FORMAT = 2,
       LNDS_MERR_DECODE = 3 };

// ---------------------------------------------------------------------------
// ARM9 -> ARM7

// A sound effect on one hardware channel. `gen` changes when the voice must
// (re)start from the beginning; other changes only update volume / pan /
// rate of the running voice.
typedef struct LNDS_ALIGN32
{
    lnds_addr_t data;           // samples (word aligned)
    uint32_t length_words;      // total length in 32-bit words
    uint32_t loop_start_words;
    uint32_t gen;
    uint16_t rate;              // Hz
    uint8_t format;             // LNDS_FMT_*
    uint8_t loop;
    uint8_t volume;             // 0..127
    uint8_t pan;                // 0 left .. 64 centre .. 127 right
    uint8_t active;             // 0: stopped / silent, 1: playing
    uint8_t _pad;
} lnds_voice_cmd_t;

// The music stream (one WavPack file decoded by the ARM7).
typedef struct LNDS_ALIGN32
{
    lnds_addr_t ring;           // input byte ring, LNDS_MUSIC_RING_BYTES
    lnds_addr_t out;            // PCM output: L[LNDS_MUSIC_OUT_SAMPLES], then R[...]
    uint32_t gen;               // a new value starts the stream from the beginning
    uint32_t file_bytes;        // size of the .wv file (informational)
    uint16_t pitch;             // rate multiplier in 1/1024 (1024 = normal)
    uint8_t request;            // LNDS_MREQ_*
    uint8_t loop;
    uint8_t volume;             // 0..127
    uint8_t pan;                // 0..127 (mono streams only)
} lnds_music_cmd_t;

// The microphone. The ARM7 samples it from a timer interrupt into a ring of
// signed 16-bit samples in ARM9 main RAM (DS: 12-bit touch screen controller
// value scaled up; DSi mode: the DSi microphone, 16-bit). Applied when
// ctl.mic_seq changes.
typedef struct LNDS_ALIGN32
{
    lnds_addr_t ring;           // int16_t[ring_samples], 32-byte aligned
    uint32_t ring_samples;      // power of two
    uint32_t rate;              // Hz, LNDS_MIC_RATE_MIN..LNDS_MIC_RATE_MAX
    uint8_t on;                 // 1: record, 0: stop
} lnds_mic_cmd_t;

// Always-live ARM9 -> ARM7 words (single-word writes, idempotent).
typedef struct LNDS_ALIGN32
{
    uint32_t seq[LNDS_SND_CHANNELS];    // voice parameter sequence numbers
    uint32_t music_seq;
    uint32_t ring_wr;           // bytes written into the input ring so far
    uint32_t input_done;        // 1: no more input will arrive (end of file)
    uint32_t master_volume;     // 0..127
    uint32_t mic_seq;           // a new value applies lnds_ipc_t.mic
} lnds_ctl_t;

// ---------------------------------------------------------------------------
// ARM7 -> ARM9

typedef struct LNDS_ALIGN32
{
    uint32_t magic;             // LNDS_IPC_MAGIC once the ARM7 driver runs
    uint32_t version;
    uint32_t pumps;             // vblanks handled (a heartbeat)
    // (applied sequence number << 1) | busy, one word per hardware channel
    uint32_t voice[LNDS_SND_CHANNELS];
    // (applied music_seq << 8) | LNDS_MST_*
    uint32_t music;
} lnds_stat_t;

typedef struct LNDS_ALIGN32
{
    uint32_t ring_rd;           // bytes consumed from the input ring so far
    uint32_t played;            // samples played since the stream started
    uint32_t underruns;         // decoder too slow: the output ring ran dry
    uint32_t starved;           // ARM9 too slow: the input ring ran dry
    uint32_t rate;              // sample rate of the open stream
    uint32_t total_samples;     // 0xFFFFFFFF if unknown
    uint8_t channels;
    uint8_t error;              // LNDS_MERR_*
} lnds_music_stat_t;

typedef struct LNDS_ALIGN32
{
    uint32_t applied;           // (applied mic_seq << 1) | recording
    uint32_t wr;                // samples written into the ring since the start
} lnds_mic_stat_t;

typedef struct
{
    lnds_voice_cmd_t voice[LNDS_SND_CHANNELS];
    lnds_music_cmd_t music;
    lnds_ctl_t ctl;
    lnds_stat_t stat;
    lnds_music_stat_t mstat;
    lnds_mic_cmd_t mic;
    lnds_mic_stat_t micstat;
} lnds_ipc_t;

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
_Static_assert(sizeof(lnds_voice_cmd_t) == 32, "voice command must be one cache line");
_Static_assert(sizeof(lnds_music_cmd_t) % 32 == 0, "music command must be whole cache lines");
_Static_assert(sizeof(lnds_ctl_t) % 32 == 0, "ctl must be whole cache lines");
_Static_assert(sizeof(lnds_stat_t) % 32 == 0, "stat must be whole cache lines");
_Static_assert(sizeof(lnds_music_stat_t) % 32 == 0, "mstat must be whole cache lines");
_Static_assert(sizeof(lnds_mic_cmd_t) % 32 == 0, "mic command must be whole cache lines");
_Static_assert(sizeof(lnds_mic_stat_t) % 32 == 0, "mic status must be whole cache lines");
#endif

#endif // LNDS_AUDIO_IPC_H
