/* SPDX-License-Identifier: GPL-3.0-or-later */
/* keylogic.h -- pure key-timing logic for passport-keysd (Android, BlackBerry Passport).
 *
 * (state, key event or clock tick, config) -> (new state, output events).
 * No I/O and no clock reads: the caller passes the time of every call in
 * milliseconds on one monotonic clock. main.c does the evdev/uinput side.
 *
 * Behaviour follows the Passport Debian image's keyd configuration
 * (upstream image/files/etc/keyd/default.conf, GPL-3.0-or-later):
 *   letter keys  timeout(tap, 300, hold): tap = the letter, hold = a number/symbol
 *   Space        overload(shift, space)
 *   Enter        overload(control, enter)
 *   Backspace    overload(meta, backspace)
 * plus an Android-only action layer on Backspace (see kl_default_config).
 */
#ifndef PASSPORT_KEYLOGIC_H
#define PASSPORT_KEYLOGIC_H

#include <stdint.h>

/* Linux key codes used here (values from <linux/input-event-codes.h>; kept
 * as plain numbers so this file and its test build on a host without Linux
 * headers). keylogic_codes_check() in main.c asserts they match the real
 * header at compile time. */
enum {
    KC_ESC = 1, KC_1 = 2, KC_2 = 3, KC_3 = 4, KC_4 = 5, KC_5 = 6, KC_6 = 7,
    KC_7 = 8, KC_8 = 9, KC_9 = 10, KC_0 = 11, KC_MINUS = 12, KC_EQUAL = 13,
    KC_BACKSPACE = 14,
    KC_Q = 16, KC_W = 17, KC_E = 18, KC_R = 19, KC_T = 20, KC_Y = 21, KC_U = 22,
    KC_I = 23, KC_O = 24, KC_P = 25, KC_ENTER = 28, KC_LEFTCTRL = 29,
    KC_A = 30, KC_S = 31, KC_D = 32, KC_F = 33, KC_G = 34, KC_H = 35, KC_J = 36,
    KC_K = 37, KC_L = 38, KC_SEMICOLON = 39, KC_APOSTROPHE = 40,
    KC_LEFTSHIFT = 42, KC_Z = 44, KC_X = 45, KC_C = 46, KC_V = 47, KC_B = 48,
    KC_N = 49, KC_M = 50, KC_COMMA = 51, KC_DOT = 52, KC_SLASH = 53,
    KC_SPACE = 57, KC_SYSRQ = 99, KC_HOMEPAGE = 172, KC_LEFTMETA = 125,
    KC_VOLUMEDOWN = 114, KC_VOLUMEUP = 115, KC_POWER = 116, KC_BACK = 158,
    KC_MAX = 0x2ff
};

#define KL_MAX_KEYS   (KC_MAX + 1)
#define KL_MAX_OUT    32

/* What one physical key is bound to. */
typedef enum {
    KB_NONE = 0,      /* not bound: passed through unchanged */
    KB_TIMEOUT,       /* tap -> tap_code; held >= hold_ms alone -> hold_code (+shift) */
    KB_OVERLOAD       /* tap -> tap_code; held with another key -> modifier mod_code */
} kl_bind_kind;

typedef struct {
    kl_bind_kind kind;
    uint16_t tap_code;
    uint16_t hold_code;   /* KB_TIMEOUT */
    uint8_t hold_shift;   /* KB_TIMEOUT: hold sends Shift+hold_code */
    uint16_t mod_code;    /* KB_OVERLOAD: KC_LEFTSHIFT, KC_LEFTCTRL or KC_LEFTMETA */
} kl_binding;

/* Android action layer: while the overload key whose mod_code is
 * KC_LEFTMETA is held, these keys do not send Meta+key. */
typedef enum {
    KA_NONE = 0,
    KA_KEY,           /* send action_code instead; its down/up follow the physical key */
    KA_TOUCHPAD_MODE  /* report KO_CMD_TOUCHPAD_MODE once on press */
} kl_action_kind;

typedef struct {
    kl_action_kind kind;
    uint16_t code;
} kl_action;

typedef struct {
    uint32_t hold_ms;                 /* default 300, as keyd's timeout(…, 300, …) */
    kl_binding bind[KL_MAX_KEYS];
    kl_action meta_action[KL_MAX_KEYS];
} kl_config;

typedef enum { KO_KEY = 0, KO_CMD_TOUCHPAD_MODE } kl_out_kind;

typedef struct {
    kl_out_kind kind;
    uint16_t code;     /* KO_KEY: Linux key code */
    int32_t value;     /* KO_KEY: 1 down, 0 up */
} kl_out;

/* Per physical key state. */
typedef enum {
    KS_UP = 0,
    KS_PENDING,        /* KB_TIMEOUT pressed, not yet decided */
    KS_TAP_DOWN,       /* KB_TIMEOUT decided as tap: tap_code is down */
    KS_DONE,           /* decided and fully sent (hold symbol); release sends nothing */
    KS_OV_PENDING,     /* KB_OVERLOAD pressed, no other key yet */
    KS_OV_HELD,        /* KB_OVERLOAD used as a modifier */
    KS_PASS_DOWN,      /* KB_NONE key: sent through, down */
    KS_ACTION_DOWN     /* meta action key: action code is down */
} kl_key_state;

typedef struct {
    const kl_config *cfg;
    uint8_t ks[KL_MAX_KEYS];          /* kl_key_state per physical key */
    uint16_t action_sent[KL_MAX_KEYS];/* KS_ACTION_DOWN: which code went down */
    int pending;                      /* physical code in KS_PENDING, or -1 */
    uint64_t pending_deadline;        /* ms */
    uint8_t out_down[KL_MAX_KEYS];    /* 1 when this module has the output code down */
    uint8_t mod_users[KL_MAX_KEYS];   /* holders of each modifier output code */
    uint8_t ov_mod_on[KL_MAX_KEYS];   /* KS_OV_HELD key whose modifier has been sent */
} kl_state;

void kl_default_config(kl_config *cfg);
void kl_init(kl_state *st, const kl_config *cfg);

/* A key event from the keypad. value 1 = down, 0 = up, 2 = repeat (ignored).
 * Returns the number of outputs written to out (at most max). */
int kl_key(kl_state *st, uint16_t code, int value, uint64_t now_ms,
           kl_out *out, int max);

/* Called when the clock reaches the deadline (or any time later). */
int kl_tick(kl_state *st, uint64_t now_ms, kl_out *out, int max);

/* Time of the next kl_tick that would do something, or UINT64_MAX if none. */
uint64_t kl_next_deadline(const kl_state *st);

/* Release everything this module holds down (for shutdown). */
int kl_release_all(kl_state *st, kl_out *out, int max);

/* Every output code the config can send, for the uinput capability list.
 * Writes up to max codes, returns the count. */
int kl_output_codes(const kl_config *cfg, uint16_t *codes, int max);

#endif
