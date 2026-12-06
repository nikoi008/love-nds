// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: sound hardware (see snd7_hw.h). Nintendo DS only.
//
// Sample rates: a channel's timer is loaded with 0x10000 - 0x1000000 / rate
// (the timer ticks at half the bus clock, 16.76 MHz). TIMER0 runs at the bus
// clock and is loaded with twice that period, so one TIMER0 overflow equals
// one sample played; TIMER1, cascaded from it, therefore counts the samples
// the music channels have played.

#include <nds.h>

#include "snd7.h"
#include "snd7_hw.h"

static inline uint16_t chan_timer(int rate)
{
    return (uint16_t)(0x10000 - 0x1000000 / (uint32_t)rate);
}

void snd7_hw_voice_start(int ch, lnds_addr_t data, uint32_t length_words,
                         uint32_t loop_start_words, int rate, int format,
                         int loop, int volume, int pan)
{
    SCHANNEL_CR(ch) = 0;
    SCHANNEL_SOURCE(ch) = (u32)data;
    SCHANNEL_TIMER(ch) = chan_timer(rate);
    SCHANNEL_REPEAT_POINT(ch) = loop_start_words;
    SCHANNEL_LENGTH(ch) = length_words - loop_start_words;
    SCHANNEL_CR(ch) = SCHANNEL_ENABLE | (loop ? SOUND_REPEAT : SOUNDXCNT_ONE_SHOT) |
                      (format == LNDS_FMT_PCM16 ? SOUNDXCNT_FORMAT_16BIT : SOUNDXCNT_FORMAT_8BIT) |
                      SOUND_VOL(volume) | SOUND_PAN(pan);
}

void snd7_hw_voice_stop(int ch)
{
    SCHANNEL_CR(ch) = 0;
}

void snd7_hw_voice_update(int ch, int rate, int volume, int pan)
{
    SCHANNEL_VOL(ch) = (u8)volume;
    SCHANNEL_PAN(ch) = (u8)pan;
    SCHANNEL_TIMER(ch) = chan_timer(rate);
}

bool snd7_hw_voice_busy(int ch)
{
    return (SCHANNEL_CR(ch) & SCHANNEL_ENABLE) != 0;
}

void snd7_hw_master_volume(int volume)
{
    REG_MASTER_VOLUME = (u8)volume;
}

static void music_channel(int ch, lnds_addr_t ring, uint32_t samples, int rate,
                          int volume, int pan)
{
    SCHANNEL_CR(ch) = 0;
    SCHANNEL_SOURCE(ch) = (u32)ring;
    SCHANNEL_TIMER(ch) = chan_timer(rate);
    SCHANNEL_REPEAT_POINT(ch) = 0;
    SCHANNEL_LENGTH(ch) = (samples * 2) >> 2;       // 16-bit samples -> words
    SCHANNEL_CR(ch) = SCHANNEL_ENABLE | SOUND_REPEAT | SOUNDXCNT_FORMAT_16BIT |
                      SOUND_VOL(volume) | SOUND_PAN(pan);
}

void snd7_hw_music_start(int nch, lnds_addr_t out_l, lnds_addr_t out_r,
                         uint32_t samples, int rate, int volume, int pan)
{
    TIMER_CR(0) = 0;
    TIMER_CR(1) = 0;
    TIMER_DATA(0) = (u16)(0x10000 - (0x1000000 / (uint32_t)rate) * 2);
    TIMER_DATA(1) = 0;

    // Start both channels and the counter together.
    int old = enterCriticalSection();
    if (nch == 2)
    {
        music_channel(LNDS_MUSIC_CH_L, out_l, samples, rate, volume, 0);
        music_channel(LNDS_MUSIC_CH_R, out_r, samples, rate, volume, 127);
    }
    else
    {
        music_channel(LNDS_MUSIC_CH_L, out_l, samples, rate, volume, pan);
    }
    TIMER_CR(1) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(0) = TIMER_ENABLE | TIMER_DIV_1;
    leaveCriticalSection(old);
}

void snd7_hw_music_stop(void)
{
    SCHANNEL_CR(LNDS_MUSIC_CH_L) = 0;
    SCHANNEL_CR(LNDS_MUSIC_CH_R) = 0;
    TIMER_CR(0) = 0;
    TIMER_CR(1) = 0;
}

void snd7_hw_music_update(int nch, int rate, int volume, int pan)
{
    SCHANNEL_VOL(LNDS_MUSIC_CH_L) = (u8)volume;
    SCHANNEL_TIMER(LNDS_MUSIC_CH_L) = chan_timer(rate);
    if (nch == 2)
    {
        SCHANNEL_VOL(LNDS_MUSIC_CH_R) = (u8)volume;
        SCHANNEL_TIMER(LNDS_MUSIC_CH_R) = chan_timer(rate);
    }
    else
    {
        SCHANNEL_PAN(LNDS_MUSIC_CH_L) = (u8)pan;
    }
    // Reloading TIMER0 takes effect at its next overflow; TIMER1 keeps counting.
    TIMER_DATA(0) = (u16)(0x10000 - (0x1000000 / (uint32_t)rate) * 2);
}

uint16_t snd7_hw_music_counter(void)
{
    return TIMER_DATA(1);
}

// --- microphone ------------------------------------------------------------------
//
// TIMER2 (TIMER0/1 count the music, TIMER3 is libnds' clock) interrupts once
// per sample. micReadData16() reads the touch screen controller in DS mode
// (12 bit, scaled to 16) and the DSi microphone in DSi mode; libnds picks.

#define MIC_TIMER   2

static void mic_irq(void)
{
    snd7_mic_sample(micReadData16());
}

void snd7_hw_mic_start(int rate)
{
    TIMER_CR(MIC_TIMER) = 0;
    micOn();
    irqSet(IRQ_TIMER(MIC_TIMER), mic_irq);
    irqEnable(IRQ_TIMER(MIC_TIMER));
    TIMER_DATA(MIC_TIMER) = TIMER_FREQ(rate);
    TIMER_CR(MIC_TIMER) = TIMER_ENABLE | TIMER_IRQ_REQ | TIMER_DIV_1;
}

void snd7_hw_mic_stop(void)
{
    TIMER_CR(MIC_TIMER) = 0;
    irqDisable(IRQ_TIMER(MIC_TIMER));
    micOff();
}
