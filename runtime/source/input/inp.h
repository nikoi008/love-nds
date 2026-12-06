// SPDX-License-Identifier: Zlib
//
// love-nds: input state and DS -> LÖVE key mapping (portable).
//
// The hardware is read through input/inp_hw.h (DS: inp_hw_ds.c, host test
// build: scripted input). Everything else -- edges, key names, key repeat,
// the remappable key map -- is portable.
//
// Default mapping (docs/05-api.md), remappable with t.nds.keymap in
// conf.lua:
//
//   D-pad   -> up/down/left/right      START  -> return
//   A/B     -> x/z                     SELECT -> escape
//   X/Y     -> s/a
//   L/R     -> q/w

#ifndef LNDS_INPUT_INP_H
#define LNDS_INPUT_INP_H

#include <stdbool.h>
#include <stdint.h>

// Physical buttons. The bit positions are those of the DS KEYINPUT /
// libnds KEY_* masks, so the DS backend passes keysHeld() through.
#define LNDS_BTN_A          (1u << 0)
#define LNDS_BTN_B          (1u << 1)
#define LNDS_BTN_SELECT     (1u << 2)
#define LNDS_BTN_START      (1u << 3)
#define LNDS_BTN_RIGHT      (1u << 4)
#define LNDS_BTN_LEFT       (1u << 5)
#define LNDS_BTN_UP         (1u << 6)
#define LNDS_BTN_DOWN       (1u << 7)
#define LNDS_BTN_R          (1u << 8)
#define LNDS_BTN_L          (1u << 9)
#define LNDS_BTN_X          (1u << 10)
#define LNDS_BTN_Y          (1u << 11)
#define LNDS_BTN_TOUCH      (1u << 12)
#define LNDS_BTN_LID        (1u << 13)

#define LNDS_KEY_NAME_MAX   16      // longest LÖVE key name + NUL

typedef struct
{
    const char *key;        // LÖVE key name (static storage)
    bool pressed;           // false: released
    bool repeat;            // pressed again by key repeat
} lnds_key_event_t;

// Reset state and restore the default key map. Call at boot and on restart.
void lnds_inp_init(void);

// Read the hardware once and compute this frame's edges and key events.
void lnds_inp_scan(void);

// Key events of the last scan (releases first, then presses).
int lnds_inp_key_events(const lnds_key_event_t **events);

// Physical buttons held / pressed / released in the last scan (LNDS_BTN_*).
uint32_t lnds_inp_held(void);
uint32_t lnds_inp_pressed(void);
uint32_t lnds_inp_released(void);

// True if a button mapped to the LÖVE key `key` is held.
bool lnds_inp_key_down(const char *key);

// Physical button by name ("a", "start", "l", "up", ...). Returns the
// LNDS_BTN_* mask, or 0 for an unknown name.
uint32_t lnds_inp_button_mask(const char *button);

// True if `key` is one of LÖVE 11's KeyConstant names.
bool lnds_inp_is_love_key(const char *key);

// Map a physical button to a LÖVE key (or "" to unmap it). Returns false if
// the button name or the key name is invalid.
bool lnds_inp_map(const char *button, const char *key);

// LÖVE key currently mapped to a button, or NULL.
const char *lnds_inp_mapped_key(const char *button);

// Key repeat for keypressed (LÖVE's setKeyRepeat). Delay and interval are
// in frames.
void lnds_inp_set_key_repeat(bool enabled);
bool lnds_inp_get_key_repeat(void);

// Stylus: returns true while the screen is touched; the position is the last
// touched point in bottom-screen pixels (0..255, 0..191).
bool lnds_inp_touch(int *x, int *y);

// Lid closed (DS Lite/DSi/3DS report it through the ARM7).
bool lnds_inp_lid_closed(void);

#endif // LNDS_INPUT_INP_H
