// SPDX-License-Identifier: Zlib
//
// love-nds ARM7 program: the usual DS housekeeping (touch screen, buttons,
// clock, power, sleep) plus the sound driver. The ARM9 runtime talks to it
// through one shared structure (common/audio_ipc.h).

#include <nds.h>

#include "audio_ipc.h"
#include "snd7.h"

// The ARM9 sends the address of its lnds_ipc_t once, at boot.
static void ipc_handler(u32 value, void *user)
{
    (void)user;
    snd7_init((lnds_ipc_t *)value);
}

static void vblank_handler(void)
{
    inputGetAndSend();      // buttons, touch screen and lid state for the ARM9
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    enableSound();
    readUserSettings();
    ledBlink(0);
    touchInit();

    irqInit();
    fifoInit();
    installSystemFIFO();    // power, sleep, battery, DSi SD card, firmware
    if (isDSiMode())
        installCameraFIFO();    // the ARM9's cameraInit/cameraSelect (love.nds.camera)

    fifoSetValue32Handler(LNDS_FIFO_CHANNEL, ipc_handler, NULL);

    irqSet(IRQ_VBLANK, vblank_handler);
    irqEnable(IRQ_VBLANK);
    initClockIRQTimer(3);

    while (1)
    {
        swiWaitForVBlank();
        snd7_vblank();

        // L + R + START + SELECT: leave (the usual DS soft reset combination)
        if (!(REG_KEYINPUT & (KEY_SELECT | KEY_START | KEY_L | KEY_R)))
            break;
    }
    return 0;
}
