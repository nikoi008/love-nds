// SPDX-License-Identifier: Zlib
//
// love-nds host test build: run a game directory headlessly.
//
//   lnds-host [options] <gamedir>
//     -n N         run N frames (default 60)
//     -i FILE      input script (see inp_host.c)
//     -s LIST      save screenshots of these frames (comma-separated, or
//                  "last") to the output directory
//     -o DIR       output directory (default .)
//     -r           restart check: run, close, run again; verify that
//                  lua_close returns every byte of the Lua heap
//     -A FILE.wav  write the stereo mix of all audio played (32768 Hz)
//     -T PREFIX    write the raw samples each hardware channel played as
//                  PREFIX_chN.raw (16-bit, before volume and pan)
//     -q           quiet: no per-run summary
//
// Exit status: 0 = ran all frames (or the game quit), 1 = Lua error,
// 2 = usage / setup error, 3 = renderer accounting mismatch, 4 = leak.

#include <malloc.h>
#include <stdio.h>
#if defined(__SANITIZE_ADDRESS__)
// From the ASan runtime (its header is not always installed).
size_t __sanitizer_get_current_allocated_bytes(void);
#endif
#include <stdlib.h>
#include <string.h>

#include "core/clock.h"
#include "core/lheap.h"
#include "core/plat.h"
#include "gfx/r3d.h"
#include "host.h"
#include "input/inp.h"
#include "lnds/vm.h"

static int nframes = 60;
static const char *outdir = ".";
static bool shot_last;
static int shots[256];
static int nshots;
static bool quiet;
static const char *audio_wav, *audio_taps;

// Bytes currently allocated by malloc (ASan replaces malloc, so ask it).
static size_t heap_in_use(void)
{
#if defined(__SANITIZE_ADDRESS__)
    return __sanitizer_get_current_allocated_bytes();
#else
    return (size_t)mallinfo2().uordblks;
#endif
}

static bool want_shot(int frame)
{
    for (int i = 0; i < nshots; i++)
    {
        if (shots[i] == frame)
            return true;
    }
    return false;
}

static void save_shot(int frame)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/frame_%04d.png", outdir, frame);
    if (!host_write_png(path, host_framebuffer(), R3D_SCREEN_W, R3D_SCREEN_H))
        fprintf(stderr, "[host] cannot write %s\n", path);
    if (lnds_plat_dual_active())
    {
        // Both screens as the DS shows them: <frame>_top.png, <frame>_bottom.png
        static const char *const names[2] = { "top", "bottom" };
        for (int s = 0; s < 2; s++)
        {
            const uint16_t *img = host_screen_image(s);
            snprintf(path, sizeof(path), "%s/frame_%04d_%s.png", outdir, frame, names[s]);
            if (img != NULL && !host_write_png(path, img, R3D_SCREEN_W, R3D_SCREEN_H))
                fprintf(stderr, "[host] cannot write %s\n", path);
        }
    }
    snprintf(path, sizeof(path), "%s/frame_%04d_console.txt", outdir, frame);
    FILE *f = fopen(path, "w");
    if (f)
    {
        fputs(host_console_text(), f);
        fclose(f);
    }
}

// One boot-to-close run. Returns the exit status.
static int run(int *frames_run)
{
    host_console_reset();
    host_input_set_frame(-1);       // no scripted input during init
    lnds_clock_init();
    r3d_init();
    lnds_inp_init();

    int status = 0;
    int frame = 0;
    lnds_vm_status_t st = lnds_vm_boot();
    bool eh_tried = false;
    while (frame < nframes)
    {
        if (st == LNDS_VM_ERROR && !eh_tried)
        {
            eh_tried = true;
            if (lnds_vm_errorhandler_loop())
            {
                printf("[host] error, running love.errorhandler's loop:\n%s\n", lnds_vm_error());
                st = LNDS_VM_RUNNING;
            }
        }
        if (st != LNDS_VM_RUNNING)
            break;
        host_input_set_frame(frame);
        st = lnds_vm_frame();
        if (st == LNDS_VM_ERROR)
        {
            if (!eh_tried)
                continue;           // love.errorhandler gets a chance first
            break;
        }

        // The renderer's own accounting must match what the "hardware" got,
        // or the DS limits are not really enforced.
        const r3d_stats_t *rs = r3d_get_stats();
        const host_frame_stats_t *hs = host_frame_stats();
        if (rs->polys != hs->polys || rs->verts != hs->verts || hs->overflow)
        {
            fprintf(stderr, "[host] frame %d: accounting mismatch: r3d %d polys / %d verts, "
                            "hardware got %d / %ld%s\n", frame, rs->polys, rs->verts,
                    hs->polys, hs->verts, hs->overflow ? " (OVERFLOW)" : "");
            status = 3;
        }
        if (want_shot(frame))
            save_shot(frame);
        frame++;
    }
    if (shot_last && frame > 0)
        save_shot(frame - 1);
    *frames_run = frame;

    if (st == LNDS_VM_ERROR)
    {
        fprintf(stderr, "=== Lua error (frame %d) ===\n%s\n", frame, lnds_vm_error());
        status = 1;
    }
    const lnds_lheap_stats_t *hs = lnds_lheap_stats();
    if (!quiet)
    {
        const r3d_stats_t *rs = r3d_get_stats();
        printf("[host] %s after %d frames; lua heap %zu B (peak %zu B, 64-bit host); "
               "last frame %d draws, %d polys, %d verts, %d dropped\n",
               st == LNDS_VM_QUIT ? "quit" : st == LNDS_VM_ERROR ? "error" :
               st == LNDS_VM_RESTART ? "restart" : "ran",
               frame, hs->used, hs->peak, rs->draws, rs->polys, rs->verts, rs->dropped);
    }
    lnds_vm_close();
    if (lnds_lheap_stats()->used != 0)
    {
        fprintf(stderr, "[host] lua_close left %zu B allocated\n", lnds_lheap_stats()->used);
        status = 4;
    }
    return status;
}

int main(int argc, char **argv)
{
    const char *input = NULL;
    bool restart_check = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++)
    {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            nframes = atoi(argv[++i]);
        else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc)
            input = argv[++i];
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            outdir = argv[++i];
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
        {
            char *list = argv[++i];
            for (char *t = strtok(list, ","); t; t = strtok(NULL, ","))
            {
                if (strcmp(t, "last") == 0)
                    shot_last = true;
                else if (nshots < 256)
                    shots[nshots++] = atoi(t);
            }
        }
        else if (strcmp(argv[i], "-A") == 0 && i + 1 < argc)
            audio_wav = argv[++i];
        else if (strcmp(argv[i], "-T") == 0 && i + 1 < argc)
            audio_taps = argv[++i];
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc)
            host_set_save_root(argv[++i]);          // simulated SD card
        else if (strcmp(argv[i], "-r") == 0)
            restart_check = true;
        else if (strcmp(argv[i], "-q") == 0)
            quiet = true;
        else
        {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (i >= argc)
    {
        fprintf(stderr, "usage: lnds-host [-n frames] [-i input] [-s f1,f2|last] [-o dir] [-w savedir] [-r] [-q] <gamedir>\n");
        return 2;
    }
    host_set_game_root(argv[i]);
    if (input != NULL && !host_input_load(input))
    {
        fprintf(stderr, "cannot read input script %s\n", input);
        return 2;
    }

    host_audio_capture(audio_wav, audio_taps);
    int frames;
    int status = run(&frames);
    if (restart_check && (status == 0 || status == 1))
    {
        // Like the DS error screen's restart: a second run with a fresh state.
        size_t before = heap_in_use();
        int s2 = run(&frames);
        int s3 = run(&frames);
        size_t after = heap_in_use();
        printf("[host] restart check: malloc in use %zu B -> %zu B\n", before, after);
        if (after > before + 4096)
        {
            fprintf(stderr, "[host] malloc usage grew across restarts\n");
            status = 4;
        }
        if (s2 > status) status = s2;
        if (s3 > status) status = s3;
    }
    host_audio_finish();
    return status;
}
