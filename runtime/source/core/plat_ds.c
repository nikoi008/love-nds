// SPDX-License-Identifier: Zlib
//
// love-nds: platform services for the Nintendo DS (see core/plat.h).

#include <stdio.h>

#include <nds.h>
#include <fat.h>

#include "core/log.h"
#include "core/plat.h"
#include "gfx/cv_vram.h"

void lnds_plat_wait_vblank(void)
{
    swiWaitForVBlank();
    cv_vram_swap();             // canvases changed this frame show from now on
}

void lnds_plat_set_sleep_enabled(bool enabled)
{
    if (enabled)
        enableSleep();
    else
        disableSleep();
}

bool lnds_plat_is_dsi(void)
{
    return isDSiMode();
}

const char *lnds_plat_power(int *percent)
{
    u32 v = getBatteryLevel();
    unsigned level = v & BATTERY_LEVEL_MASK;
    bool charger = (v & BATTERY_CHARGER_CONNECTED) != 0;
    if (isDSiMode())
    {
        // DSi: 0..15 (15 = full).
        *percent = (int)(level * 100u / 15u);
    }
    else
    {
        // DS: only "high" or "low" is reported.
        *percent = level == BATTERY_LEVEL_DS_HIGH ? 100 : 15;
    }
    if (charger)
        return *percent >= 100 ? "charged" : "charging";
    return "battery";
}

void lnds_plat_set_main_screen(bool bottom)
{
    if (bottom)
        lcdMainOnBottom();
    else
        lcdMainOnTop();
}

void lnds_plat_console(const char *s, size_t len)
{
    // In dual-screen mode the sub engine shows a picture from the memory the
    // console lives in: writing text would corrupt it.
    if (lnds_plat_dual_active())
        return;
    fwrite(s, 1, len, stdout);
    fflush(stdout);
}

const char *lnds_plat_game_root(void)
{
    return "nitro:/";
}

const char *lnds_plat_save_root(void)
{
    static int state;                   // 0 = not tried, 1 = mounted, -1 = failed
    if (state == 0)
        state = fatInitDefault() ? 1 : -1;
    return state > 0 ? "fat:/love/data/" : NULL;
}

// --- dual-screen mode -------------------------------------------------------------

#define DUAL_BYTES      (256 * 192 * 2)
#define DUAL_DMA        2               // channel for the capture -> sub engine copy

static bool dual_on;
static int dual_prev_scene = -1;         // scene of the previous frame, -1 at the start
static PrintConsole *dual_console;

struct PrintConsole *lnds_plat_console_init(void)
{
    videoSetModeSub(MODE_0_2D);
    // The startup mapping has bank C as a sub background at the same address:
    // unmap it (banks C and D are the canvases' and dual-screen mode's).
    vramSetBankC(VRAM_C_LCD);
    vramSetBankD(VRAM_D_LCD);
    vramSetBankH(VRAM_H_SUB_BG);                // 32 KB at 0x06200000: font tiles, then the map
    return consoleInit(NULL, 3, BgType_Text4bpp, BgSize_T_256x256, 15, 0, false, true);
}

bool lnds_plat_dual_active(void)
{
    return dual_on;
}

bool lnds_plat_dual_enable(bool on)
{
    if (on == dual_on)
        return dual_on;

    if (on)
    {
        fflush(stdout);
        dual_console = lnds_log_get_console();
        lnds_log_set_console(NULL);             // nothing may print to the console now

        // C: the picture the sub engine shows (bitmap background). D: where
        // the 3D output is captured (LCD mapping, as capture requires). The
        // console (bank H, also a sub background) is unmapped meanwhile.
        vramSetBankH(VRAM_H_LCD);
        vramSetBankC(VRAM_C_SUB_BG);
        vramSetBankD(VRAM_D_LCD);
        dmaFillHalfWords(0x8000, BG_GFX_SUB, DUAL_BYTES);   // opaque black
        dmaFillHalfWords(0x8000, VRAM_D, DUAL_BYTES);

        videoSetModeSub(MODE_5_2D | DISPLAY_BG3_ACTIVE);
        REG_BG3CNT_SUB = BG_BMP16_256x256 | BG_BMP_BASE(0) | BG_PRIORITY(0);
        REG_BG3PA_SUB = 1 << 8;
        REG_BG3PB_SUB = 0;
        REG_BG3PC_SUB = 0;
        REG_BG3PD_SUB = 1 << 8;
        REG_BG3X_SUB = 0;
        REG_BG3Y_SUB = 0;

        dual_prev_scene = -1;
        dual_on = true;
    }
    else
    {
        REG_DISPCAPCNT = 0;
        while (dmaBusy(DUAL_DMA))
            ;
        dual_on = false;
        lcdMainOnTop();                         // the caller applies the game's own choice
        vramSetBankC(VRAM_C_LCD);               // the picture is gone, C is free again
        PrintConsole *con = lnds_plat_console_init();   // sub engine back to the text console
        lnds_log_set_console(dual_console != NULL ? dual_console : con);
    }
    return dual_on;
}

void lnds_plat_dual_flip(int scene)
{
    if (!dual_on)
        return;

    // When the scene changes, the capture of the previous frame is the other
    // screen's picture: copy it to the sub engine's bitmap. (When the same
    // scene is drawn twice in a row the bitmap already holds the other
    // screen's picture.) This runs in vblank (about 4.4 ms long) and the copy
    // is far shorter, so no half-copied picture is ever shown.
    while (dmaBusy(DUAL_DMA))
        ;
    if (dual_prev_scene >= 0 && dual_prev_scene != scene)
        dmaCopyWordsAsynch(DUAL_DMA, VRAM_D, BG_GFX_SUB, DUAL_BYTES);

    // The 3D engine shows this frame live on its own screen; the sub engine
    // is on the other one.
    if (scene == 0)
        lcdMainOnTop();
    else
        lcdMainOnBottom();

    // Capture the 3D output of the frame that starts now. The enable bit
    // clears itself when the frame is done.
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_3DONLY) |
                     DCAP_SIZE(DCAP_SIZE_256x192) | DCAP_BANK(DCAP_BANK_VRAM_D) |
                     DCAP_OFFSET(0) | DCAP_A(16);
    dual_prev_scene = scene;
}
