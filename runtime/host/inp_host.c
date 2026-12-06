// SPDX-License-Identifier: Zlib
//
// love-nds host test build: scripted input (input/inp_hw.h).
//
// Script lines (frame numbers count love.run frames from 0; state persists
// until changed; '#' starts a comment):
//
//   10 press a          hold a button (a b x y l r start select up down left right)
//   20 release a
//   30 tap start        press for exactly one frame
//   40 touch 120 80     stylus down / moved to (x, y)
//   50 untouch
//   60 lid close        / lid open

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "input/inp.h"
#include "input/inp_hw.h"

#define MAX_CMDS 1024

typedef enum { C_PRESS, C_RELEASE, C_TOUCH, C_UNTOUCH } cmd_kind_t;

typedef struct
{
    int frame;
    cmd_kind_t kind;
    uint32_t mask;
    int x, y;
} cmd_t;

static cmd_t cmds[MAX_CMDS];
static int ncmds;
static int cur_frame;

static uint32_t held;
static int tx, ty;

static uint32_t button_mask(const char *name)
{
    uint32_t m = lnds_inp_button_mask(name);
    if (m == 0)
        fprintf(stderr, "[host] input script: unknown button '%s'\n", name);
    return m;
}

static void add(int frame, cmd_kind_t k, uint32_t mask, int x, int y)
{
    if (ncmds >= MAX_CMDS)
        return;
    cmds[ncmds++] = (cmd_t){ frame, k, mask, x, y };
}

bool host_input_load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return false;
    char line[256];
    int lineno = 0;
    while (fgets(line, sizeof(line), f))
    {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash)
            *hash = '\0';
        int frame, x, y;
        char verb[32], arg[32];
        int n = sscanf(line, "%d %31s %31s", &frame, verb, arg);
        if (n <= 0)
            continue;
        if (n >= 3 && strcmp(verb, "press") == 0)
            add(frame, C_PRESS, button_mask(arg), 0, 0);
        else if (n >= 3 && strcmp(verb, "release") == 0)
            add(frame, C_RELEASE, button_mask(arg), 0, 0);
        else if (n >= 3 && strcmp(verb, "tap") == 0)
        {
            add(frame, C_PRESS, button_mask(arg), 0, 0);
            add(frame + 1, C_RELEASE, button_mask(arg), 0, 0);
        }
        else if (n >= 3 && strcmp(verb, "lid") == 0)
            add(frame, strcmp(arg, "close") == 0 ? C_PRESS : C_RELEASE, LNDS_BTN_LID, 0, 0);
        else if (n >= 2 && strcmp(verb, "touch") == 0 &&
                 sscanf(line, "%d %*s %d %d", &frame, &x, &y) == 3)
            add(frame, C_TOUCH, 0, x, y);
        else if (n >= 2 && strcmp(verb, "untouch") == 0)
            add(frame, C_UNTOUCH, 0, 0, 0);
        else
            fprintf(stderr, "[host] %s:%d: cannot parse '%s'\n", path, lineno, line);
    }
    fclose(f);
    return true;
}

void host_input_set_frame(int frame)
{
    cur_frame = frame;
}

void lnds_inp_hw_init(void)
{
    held = 0;
    tx = ty = 0;
}

void lnds_inp_hw_read(lnds_inp_raw_t *raw)
{
    for (int i = 0; i < ncmds; i++)
    {
        if (cmds[i].frame != cur_frame)
            continue;
        switch (cmds[i].kind)
        {
            case C_PRESS:   held |= cmds[i].mask; break;
            case C_RELEASE: held &= ~cmds[i].mask; break;
            case C_TOUCH:   held |= LNDS_BTN_TOUCH; tx = cmds[i].x; ty = cmds[i].y; break;
            case C_UNTOUCH: held &= ~LNDS_BTN_TOUCH; break;
        }
    }
    raw->held = held;
    raw->touch_x = tx;
    raw->touch_y = ty;
}
