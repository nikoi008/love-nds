// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: the sound hardware, as used by snd7.c. The DS implementation
// is snd7_hw_ds.c; the host test build implements the same functions with a
// software model of the sound chip (runtime/host/snd7_hw_host.c).

#ifndef LNDS_ARM7_SND7_HW_H
#define LNDS_ARM7_SND7_HW_H

#include <stdbool.h>
#include <stdint.h>

#include "audio_ipc.h"

// --- sound effect voices (one hardware channel each) -------------------------

void snd7_hw_voice_start(int ch, lnds_addr_t data, uint32_t length_words,
                         uint32_t loop_start_words, int rate, int format,
                         int loop, int volume, int pan);
void snd7_hw_voice_stop(int ch);
void snd7_hw_voice_update(int ch, int rate, int volume, int pan);
bool snd7_hw_voice_busy(int ch);

void snd7_hw_master_volume(int volume);     // 0..127

// --- music: one or two channels looping over the PCM output rings ------------

// Starts the channel(s) and the sample counter together. For nch == 2 the left
// ring is panned hard left and the right ring hard right; for nch == 1 `pan`
// is used.
void snd7_hw_music_start(int nch, lnds_addr_t out_l, lnds_addr_t out_r,
                         uint32_t samples, int rate, int volume, int pan);
void snd7_hw_music_stop(void);
void snd7_hw_music_update(int nch, int rate, int volume, int pan);

// Samples played since snd7_hw_music_start, modulo 65536.
uint16_t snd7_hw_music_counter(void);

// --- microphone ---------------------------------------------------------------

// Power the microphone on and call snd7_mic_sample() `rate` times per second
// (DS: from a TIMER2 interrupt) until snd7_hw_mic_stop().
void snd7_hw_mic_start(int rate);
void snd7_hw_mic_stop(void);

#endif // LNDS_ARM7_SND7_HW_H
