// SPDX-License-Identifier: Zlib
//
// love-nds: input state and key mapping (portable). See inp.h.

#include <stdlib.h>
#include <string.h>

#include "input/inp.h"
#include "input/inp_hw.h"

#define REPEAT_DELAY    25      // frames before the first repeat (~0.42 s)
#define REPEAT_EVERY    3       // frames between repeats (~20 Hz)

typedef struct
{
    uint32_t bit;
    const char *button;             // physical name, for love.nds.isDown
    const char *default_key;
} button_t;

static const button_t buttons[] = {
    { LNDS_BTN_UP,     "up",     "up"     },
    { LNDS_BTN_DOWN,   "down",   "down"   },
    { LNDS_BTN_LEFT,   "left",   "left"   },
    { LNDS_BTN_RIGHT,  "right",  "right"  },
    { LNDS_BTN_A,      "a",      "x"      },
    { LNDS_BTN_B,      "b",      "z"      },
    { LNDS_BTN_X,      "x",      "s"      },
    { LNDS_BTN_Y,      "y",      "a"      },
    { LNDS_BTN_L,      "l",      "q"      },
    { LNDS_BTN_R,      "r",      "w"      },
    { LNDS_BTN_START,  "start",  "return" },
    { LNDS_BTN_SELECT, "select", "escape" },
};

#define NBUTTONS ((int)(sizeof(buttons) / sizeof(buttons[0])))

// LÖVE 11 KeyConstant names, sorted in strcmp order (generated).
static const char *const love_keys[] = {
    "!", "\"", "#", "$", "&", "'", "(", ")", "*", "+", ",", "-", ".", "/",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ":", ";", "<", "=", ">",
    "?", "@", "[", "\\", "]", "^", "_", "`", "a", "appback", "appbookmarks",
    "appforward", "apphome", "application", "apprefresh", "appsearch", "b",
    "backspace", "c", "calculator", "capslock", "clear", "computer",
    "currencyunit", "d", "delete", "down", "e", "end", "escape", "f", "f1",
    "f10", "f11", "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f2", "f3",
    "f4", "f5", "f6", "f7", "f8", "f9", "g", "h", "help", "home", "i",
    "insert", "j", "k", "kp*", "kp+", "kp,", "kp-", "kp.", "kp/", "kp0",
    "kp1", "kp2", "kp3", "kp4", "kp5", "kp6", "kp7", "kp8", "kp9", "kp=",
    "kpenter", "l", "lalt", "lctrl", "left", "lgui", "lshift", "m", "mail",
    "menu", "mode", "n", "numlock", "o", "p", "pagedown", "pageup", "pause",
    "power", "printscreen", "q", "r", "ralt", "rctrl", "return", "rgui",
    "right", "rshift", "s", "scrolllock", "space", "sysreq", "t", "tab", "u",
    "undo", "unknown", "up", "v", "w", "www", "x", "y", "z",
};

#define NLOVE_KEYS ((int)(sizeof(love_keys) / sizeof(love_keys[0])))

// Current key per button (empty string: unmapped).
static char keymap[NBUTTONS][LNDS_KEY_NAME_MAX];

static uint32_t held, pressed, released;
static int touch_x, touch_y;
static bool key_repeat;
static int repeat_timer[NBUTTONS];

// Up to one release and one press (or repeat) per button per scan.
static lnds_key_event_t events[2 * NBUTTONS];
static int nevents;

static int cmp_key(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

bool lnds_inp_is_love_key(const char *key)
{
    return bsearch(&key, love_keys, NLOVE_KEYS, sizeof(love_keys[0]),
                   cmp_key) != NULL;
}

// The static copy of a key name in love_keys (event keys must outlive the
// keymap entry, which can be remapped at any time).
static const char *intern_key(const char *key)
{
    const char *const *p = bsearch(&key, love_keys, NLOVE_KEYS,
                                   sizeof(love_keys[0]), cmp_key);
    return p ? *p : NULL;
}

static int button_index(const char *button)
{
    for (int i = 0; i < NBUTTONS; i++)
    {
        if (strcmp(buttons[i].button, button) == 0)
            return i;
    }
    return -1;
}

void lnds_inp_init(void)
{
    for (int i = 0; i < NBUTTONS; i++)
    {
        strncpy(keymap[i], buttons[i].default_key, LNDS_KEY_NAME_MAX - 1);
        keymap[i][LNDS_KEY_NAME_MAX - 1] = '\0';
        repeat_timer[i] = 0;
    }
    lnds_inp_hw_init();
    lnds_inp_raw_t raw = { 0, 0, 0 };
    lnds_inp_hw_read(&raw);
    // Buttons held at boot (e.g. START from the previous run) do not
    // produce a keypressed.
    held = raw.held;
    pressed = released = 0;
    touch_x = touch_y = 0;
    key_repeat = false;
    nevents = 0;
}

static void add_event(int i, bool down, bool repeat)
{
    const char *key = intern_key(keymap[i]);
    if (key == NULL)
        return;                     // unmapped
    lnds_key_event_t *e = &events[nevents++];
    e->key = key;
    e->pressed = down;
    e->repeat = repeat;
}

void lnds_inp_scan(void)
{
    lnds_inp_raw_t raw = { 0, touch_x, touch_y };
    lnds_inp_hw_read(&raw);

    uint32_t now = raw.held;
    pressed = now & ~held;
    released = held & ~now;
    held = now;
    if (now & LNDS_BTN_TOUCH)
    {
        touch_x = raw.touch_x;
        touch_y = raw.touch_y;
    }

    nevents = 0;
    for (int i = 0; i < NBUTTONS; i++)
    {
        if (released & buttons[i].bit)
            add_event(i, false, false);
    }
    for (int i = 0; i < NBUTTONS; i++)
    {
        uint32_t b = buttons[i].bit;
        if (pressed & b)
        {
            add_event(i, true, false);
            repeat_timer[i] = REPEAT_DELAY;
        }
        else if (key_repeat && (held & b) && --repeat_timer[i] <= 0)
        {
            add_event(i, true, true);
            repeat_timer[i] = REPEAT_EVERY;
        }
    }
}

int lnds_inp_key_events(const lnds_key_event_t **ev)
{
    *ev = events;
    return nevents;
}

uint32_t lnds_inp_held(void)     { return held; }
uint32_t lnds_inp_pressed(void)  { return pressed; }
uint32_t lnds_inp_released(void) { return released; }

bool lnds_inp_key_down(const char *key)
{
    for (int i = 0; i < NBUTTONS; i++)
    {
        if ((held & buttons[i].bit) && strcmp(keymap[i], key) == 0)
            return true;
    }
    return false;
}

uint32_t lnds_inp_button_mask(const char *button)
{
    if (strcmp(button, "touch") == 0)
        return LNDS_BTN_TOUCH;
    if (strcmp(button, "lid") == 0)
        return LNDS_BTN_LID;
    int i = button_index(button);
    return i < 0 ? 0 : buttons[i].bit;
}

bool lnds_inp_map(const char *button, const char *key)
{
    int i = button_index(button);
    if (i < 0)
        return false;
    if (key[0] != '\0' && !lnds_inp_is_love_key(key))
        return false;
    strncpy(keymap[i], key, LNDS_KEY_NAME_MAX - 1);
    keymap[i][LNDS_KEY_NAME_MAX - 1] = '\0';
    return true;
}

const char *lnds_inp_mapped_key(const char *button)
{
    int i = button_index(button);
    if (i < 0 || keymap[i][0] == '\0')
        return NULL;
    return intern_key(keymap[i]);
}

void lnds_inp_set_key_repeat(bool enabled) { key_repeat = enabled; }
bool lnds_inp_get_key_repeat(void)         { return key_repeat; }

bool lnds_inp_touch(int *x, int *y)
{
    if (x) *x = touch_x;
    if (y) *y = touch_y;
    return (held & LNDS_BTN_TOUCH) != 0;
}

bool lnds_inp_lid_closed(void)
{
    return (held & LNDS_BTN_LID) != 0;
}
