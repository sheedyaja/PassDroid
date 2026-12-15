/* SPDX-License-Identifier: GPL-3.0-or-later */
/* gesture.h -- pure gesture classification for passport-touchpadd.
 *
 * (state, input event, config) -> (new state, list of output actions).
 * No I/O and no clock reads: time comes from the evdev event timestamps.
 * The I/O shell (main.c) feeds events in and applies the actions out.
 */
#ifndef GESTURE_H
#define GESTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <linux/input.h>

#define GESTURE_MAX_ACTIONS 24
#define GESTURE_NSLOTS 3

typedef enum { GM_PHONE = 0, GM_MOUSE = 1 } gesture_mode;

typedef enum {
    ACT_KEY = 1,        /* EV_KEY: code KEY_*, value 1 press / 0 release */
    ACT_BTN = 2,        /* EV_KEY: code BTN_*, value 1 press / 0 release */
    ACT_REL = 3,        /* EV_REL: code REL_*, value delta */
    ACT_COMMAND = 4,    /* no evdev event: code 1 = show/hide the key bar,
                           code 2 = toggle phone/mouse mode (three-finger tap) */
    ACT_PAD_ABS = 5,    /* EV_ABS on the virtual touchpad: code ABS_*, value */
    ACT_PAD_KEY = 6,    /* EV_KEY on the virtual touchpad: BTN_*, 1 / 0 */
    ACT_PARK = 7,       /* no evdev event: park the pointer before a scroll */
    ACT_TOUCH_ABS = 8,  /* EV_ABS on the virtual touchscreen (drag mode): code ABS_*, value */
    ACT_TOUCH_KEY = 9,  /* EV_KEY on the virtual touchscreen: BTN_TOUCH, 1 / 0 */
} action_type;

/* The virtual touchpad that carries phone-mode scrolling: libinput sees two
 * fingers moving together and reports finger-source scrolling (smooth, with
 * a terminating zero event that starts kinetic scrolling in GTK).  Geometry
 * is in device units; PAD_RES units per mm.  The pad is far larger than the
 * real surface so a whole stroke fits without hitting an edge; the fingers
 * start in its middle, PAD_SEP apart along X. */
#define PAD_RES   40
#define PAD_W     32000   /* 800 mm: a full-width stroke at scroll_gain 2.0 fits */
#define PAD_H     16000   /* 400 mm: a full-height stroke at scroll_gain 2.0 fits */
#define PAD_SEP   800
#define PAD_ID_MAX 65535

/* Drag mode: a one-finger stroke that becomes a scroll drags ONE virtual
 * finger on the virtual touchscreen, from a fixed point on the screen.  The
 * screen is 1440 x 1440 (screen units 0..DRAG_MAX).  The pointer is not
 * parked and the pad is not used. */
#define DRAG_MAX  1439

/* Phone-mode scroll: the virtual touchpad (pad, two fingers) or the virtual
 * touchscreen (drag, one finger).  Drag is the default. */
typedef enum { SCROLL_DRAG = 0, SCROLL_PAD = 1 } scroll_mode;

/* One finished contact, as the classifier saw it (--trace).  Distances
 * are raw surface units, speeds raw units per ms. */
typedef struct {
    int64_t dur_ms;
    int32_t x0, y0, dx, dy;   /* start point and net travel */
    double  path, peak_v, mean_v;
    bool    zone;             /* started inside the command double-tap zone */
    int64_t gap_ms;           /* ms since the previous tap ended, -1 if none */
    bool    guarded;          /* the typing guard was active during the contact */
    const char *decision;     /* what it became */
    const char *why;          /* the threshold that rejected a gesture, or NULL */
    int     taps;             /* taps before this contact in its chain */
    int     caret_steps;      /* arrow keys emitted in this contact */
    int32_t step_units;       /* raw units per arrow step, both axes */
    double  line;             /* straight line from the touch-down point to the lift */
    double  line_v;           /* line / duration: the average speed the swipe test uses */
} gesture_trace;

typedef struct {
    int      type;      /* action_type */
    uint16_t code;
    int32_t  value;
} gesture_action;

/* All thresholds in one struct.  Distances are fractions of the X range
 * (the same fraction on both axes), speeds are raw units per ms, times are
 * milliseconds.  A new test whose value is 0 is off.  The preset values
 * (bb10, loose) are in gesture.c, table feel_*. */
typedef struct {
    double scroll_start;   /* frac of range before scroll starts    (0.02) */
    double swipe_min_x;    /* frac of X: short-tier swipe distance  (0.05) */
    double swipe_max_ms;   /* max stroke ms for a swipe; 0 = none   (350)  */
    double swipe_max_y;    /* frac of X: max sideways part; 0 = none (0)   */
    double swipe_speed;    /* units/ms: average speed, short tier   (0)    */
    double swipe_long_x;   /* frac of X: long-tier distance; 0 = off (0)   */
    double swipe_long_speed; /* units/ms: average speed, long tier  (0)    */
    double swipe_start_speed; /* units/ms: peak speed that makes a stroke a swipe candidate (0) */
    int    swipe_lockout_ms; /* a swipe this soon after the last one is dropped (0) */
    double tap_max_ms;     /* max stroke ms of a tap                (200)  */
    double tap_max_move;   /* tap radius, frac of X, both axes      (0.03) */
    double tap_gap_ms;     /* max gap ms between taps of a double   (300)  */
    double tap_near;       /* frac of X: zone double tap's second tap this near the first's start; 0 = any (0) */
    int    key_cancels_tap; /* 1: a key event cancels a pending zone double tap's bar toggle (0) */
    int    mode_tap;       /* 1: a three-finger tap toggles phone/mouse mode (1) */
    /* command double-tap zone, fractions of the range (Enter key area) */
    double dtap_x0, dtap_x1; /* X fraction range of the zone (0.88..1.00)   */
    double dtap_y0, dtap_y1; /* Y fraction range of the zone (0.66..1.00)   */
    double caret_step;     /* frac of X range per arrow step, both axes (0.012) */
    double scroll_scale;   /* frac of range per wheel tick          (0.06) */
    double horiz_bias;     /* mostly-sideways if adx > bias * ady    (1.5) */
    int    park_idle_ms;   /* ms idle before a wheel batch re-parks  (400)  */
    int    key_guard_ms;   /* ms after last key event w/o gestures  (1000) */
    int    tap_typing_ms;  /* taps and clicks only this long after a key event; 0 = off (2000) */
    int    scroll_typing_ms; /* scroll strokes only this long after a key event; 0 = off (2000) */
    double mouse_gain;     /* mouse-mode motion multiplier          (0.6)  */
    double scroll_gain;    /* phone scroll: pad units per surface unit (2.0) */
    int    scroll_natural; /* 1: content follows the finger, 0: classic (1) */
    int    swipe_undo;     /* 1: fast left-to-right swipe = Ctrl+Z    (1)  */
    int    swipe_typing_ms; /* swipes count only this long after a key event; 0 = always (10000) */
    int    caret_taps;     /* taps before a held touch that enters caret mode (2) */
    int    scroll_mode;    /* SCROLL_DRAG (default) or SCROLL_PAD */
    int    drag_x, drag_h_y, drag_up_y, drag_down_y; /* drag landing spots, screen units (720, 400, 1250, 900) */
} gesture_config;

typedef struct {
    gesture_mode mode;
    /* typing guard (fed from the physical keyboard device) */
    int32_t keys_down;     /* physical keys currently down */
    int64_t last_key_ms;   /* time of last key event, event clock */
    /* device ranges, from EVIOCGABS (never hardcoded) */
    int32_t xmin, xmax, ymin, ymax;
    /* protocol-B slot tracking, updated by every touch event */
    int slot;
    struct { bool down; int32_t x, y; } s[GESTURE_NSLOTS];
    bool   dirty;          /* slot state changed since the last SYN_REPORT */
    bool   touching;       /* some slot was down at the last SYN_REPORT */
    bool   second_prev;    /* slot 1 was down at the last SYN_REPORT */
    /* current stroke */
    bool   down;           /* a stroke is in progress (not guarded) */
    bool   two;            /* a second finger was seen this stroke */
    bool   three;          /* three fingers were down together this contact */
    uint8_t sseen;         /* slots whose contact-start position is recorded */
    int32_t sx0[GESTURE_NSLOTS], sy0[GESTURE_NSLOTS]; /* per-slot contact start */
    bool   scrolling;      /* scroll deltas flowing */
    bool   scroll_axis_h;  /* false: vertical, true: horizontal */
    bool   pad_down;       /* the two virtual fingers are down */
    bool   park_pending;   /* the pair landed; the pointer park waits for the first scroll step */
    int32_t pad_x, pad_y;  /* virtual finger pair centre, pad units */
    int32_t pad_id;        /* next tracking id for the virtual fingers */
    double pad_rx, pad_ry; /* scroll travel not yet whole pad units, carried */
    bool   drag_down;      /* the drag-mode virtual finger is down */
    int32_t drag_x, drag_y; /* virtual finger position, screen units */
    int32_t touch_id;      /* next tracking id for the virtual finger */
    double drag_ry;        /* vertical drag travel not yet whole screen units, carried */
    int64_t scroll_res;    /* residual movement, in wheel-tick units */
    int32_t two_last;      /* last sum of both slot Ys (mouse 2-finger scroll) */
    int64_t t0;            /* stroke start, ms */
    int32_t x0, y0;        /* primary finger start position */
    int32_t xp, yp;        /* primary finger previous position */
    bool   del_armed;      /* classified as a fast sideways swipe */
    int    swipe_dir;      /* with del_armed: -1 leftward (delete), +1 undo */
    /* per-contact numbers for --trace */
    int64_t ct0, lt;       /* contact start, previous frame time, ms */
    int32_t cx0, cy0;      /* contact start position */
    int32_t lx, ly;        /* previous frame position of the primary finger */
    double path, peak;     /* path length, peak speed (units/ms) */
    int64_t gap_ms;        /* gap to the previous tap, -1 none */
    bool   cguard;         /* typing guard seen during this contact */
    int    caret_steps;    /* arrow steps emitted in this contact */
    const char *why;       /* last rejection reason of this contact */
    gesture_trace trace;   /* filled when a contact ends */
    bool   trace_ready;    /* trace holds a record not yet read */
    /* tap / caret */
    bool   tap_pending;    /* a tap seen, the chain may continue */
    int    taps;           /* taps in the current chain */
    int    prior_taps;     /* taps before the current contact */
    bool   zone_pending;   /* zone double-tap waits for a third touch */
    int64_t zone_t;        /* end time of the zone double-tap */
    int64_t tap_t;         /* end time of the last tap */
    int64_t swipe_t;       /* lift time of the last accepted swipe (lockout) */
    int32_t tap1x, tap1y;  /* touch point of that tap */
    bool   dtap_armed;     /* second tap of an in-zone double-tap is down */
    bool   caret;          /* double-tap-and-hold caret drag active */
    bool   waiting;        /* contact began inside the typing guard: not started yet */
    int32_t cx, cy;        /* caret reference position */
    /* output queue, filled by gesture_touch_event() */
    gesture_action out[GESTURE_MAX_ACTIONS];
    int nout;
} gesture_state;

void gesture_config_defaults(gesture_config *cfg);   /* non-feel defaults, then preset "bb10" */

/* Named preset ("bb10" or "loose"): sets every option the preset lists.
 * Returns 0 for an unknown name.  Apply it before explicit options.  */
int  gesture_feel_apply(gesture_config *cfg, const char *name);

/* Set one option by its CLI name without the dashes (e.g. "tap-max-ms").
 * Integer options take the value truncated.  Returns 0 for an unknown name. */
int  gesture_option_set(gesture_config *cfg, const char *name, double value);

void gesture_state_init(gesture_state *st, const gesture_config *cfg,
                        int32_t xmin, int32_t xmax,
                        int32_t ymin, int32_t ymax);

/* Feed one event from the physical keyboard (drives the typing guard). */
void gesture_key_event(gesture_state *st, const struct input_event *ev);

/* Feed one evdev event from the touch surface.  Non-SYN events only
 * update the slot state.  At SYN_REPORT the frame is processed once and
 * the actions are written to st->out[]; the return value is their count.
 * The caller emits them on uinput and then sends SYN_REPORT. */
int  gesture_touch_event(gesture_state *st, const gesture_config *cfg,
                         const struct input_event *ev);

/* Switch mode; drops any in-flight stroke so no key or button sticks.
 * Returns the number of actions left in st->out[] (lifting the virtual
 * fingers); the caller applies them like those of gesture_touch_event(). */
int  gesture_set_mode(gesture_state *st, gesture_mode m);

/* Clock tick with no touch event (now in ms, the event clock): runs a bar
 * toggle whose third-touch window has passed.  Returns the action count. */
int  gesture_tick(gesture_state *st, const gesture_config *cfg, int64_t now);

#endif /* GESTURE_H */
