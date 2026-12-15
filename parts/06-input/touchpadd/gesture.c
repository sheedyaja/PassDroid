/* SPDX-License-Identifier: GPL-3.0-or-later */
/* gesture.c -- pure gesture classification for passport-touchpadd.
 *
 * (state, input event, config) -> (new state, output actions).
 * No I/O, no clock reads: time comes from the evdev timestamps.
 */
#include "gesture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int64_t ev_ms(const struct input_event *ev)
{
    return (int64_t)ev->input_event_sec * 1000 + ev->input_event_usec / 1000;
}

/* Options by CLI name.  OPT_D: double field, OPT_I: int field. */
enum { OPT_D, OPT_I };
static const struct {
    const char *name;
    size_t off;
    int kind;
} opt_table[] = {
    { "scroll-start",      offsetof(gesture_config, scroll_start),      OPT_D },
    { "swipe-min-x",       offsetof(gesture_config, swipe_min_x),       OPT_D },
    { "swipe-max-ms",      offsetof(gesture_config, swipe_max_ms),      OPT_D },
    { "swipe-max-y",       offsetof(gesture_config, swipe_max_y),       OPT_D },
    { "swipe-speed",       offsetof(gesture_config, swipe_speed),       OPT_D },
    { "swipe-long-x",      offsetof(gesture_config, swipe_long_x),      OPT_D },
    { "swipe-long-speed",  offsetof(gesture_config, swipe_long_speed),  OPT_D },
    { "swipe-start-speed", offsetof(gesture_config, swipe_start_speed), OPT_D },
    { "swipe-lockout-ms",  offsetof(gesture_config, swipe_lockout_ms),  OPT_I },
    { "swipe-undo",        offsetof(gesture_config, swipe_undo),        OPT_I },
    { "swipe-typing-ms",   offsetof(gesture_config, swipe_typing_ms),   OPT_I },
    { "tap-max-ms",        offsetof(gesture_config, tap_max_ms),        OPT_D },
    { "tap-max-move",      offsetof(gesture_config, tap_max_move),      OPT_D },
    { "tap-gap-ms",        offsetof(gesture_config, tap_gap_ms),        OPT_D },
    { "tap-near",          offsetof(gesture_config, tap_near),          OPT_D },
    { "key-guard-ms",      offsetof(gesture_config, key_guard_ms),      OPT_I },
    { "tap-typing-ms",     offsetof(gesture_config, tap_typing_ms),     OPT_I },
    { "scroll-typing-ms",  offsetof(gesture_config, scroll_typing_ms),  OPT_I },
    { "key-cancels-tap",   offsetof(gesture_config, key_cancels_tap),   OPT_I },
    { "mode-tap",          offsetof(gesture_config, mode_tap),          OPT_I },
    { "caret-step",        offsetof(gesture_config, caret_step),        OPT_D },
    { "caret-taps",        offsetof(gesture_config, caret_taps),        OPT_I },
    { "scroll-scale",      offsetof(gesture_config, scroll_scale),      OPT_D },
    { "scroll-gain",       offsetof(gesture_config, scroll_gain),       OPT_D },
    { "horiz-bias",        offsetof(gesture_config, horiz_bias),        OPT_D },
    { "park-idle-ms",      offsetof(gesture_config, park_idle_ms),      OPT_I },
    { "drag-x",            offsetof(gesture_config, drag_x),            OPT_I },
    { "drag-h-y",          offsetof(gesture_config, drag_h_y),          OPT_I },
    { "drag-up-y",         offsetof(gesture_config, drag_up_y),         OPT_I },
    { "drag-down-y",       offsetof(gesture_config, drag_down_y),       OPT_I },
    { "gain",              offsetof(gesture_config, mouse_gain),        OPT_D },
};

/* Presets: each lists every option whose value differs between the two,
 * so applying one over the other gives exactly that preset.
 * Arithmetic: bb10 values in units / 3232 (X range), rounded up so the
 * truncation in the test gives the unit count exactly.  The tap time is
 * 249 because the test is dur <= tap-max-ms on whole milliseconds, which
 * is BB10's "dur < 250 ms". */
struct feel_set { const char *opt; double value; };
static const struct feel_set feel_bb10[] = {
    { "swipe-min-x",       0.1735768 },  /* 561 units, |dx| >= 561        */
    { "swipe-max-y",       0.1735768 },  /* 561 units, |dy| <= 561        */
    { "swipe-max-ms",      0 },          /* BB10 has no time limit        */
    { "swipe-speed",       3.93 },       /* units/ms, short tier          */
    { "swipe-long-x",      0.2472154 },  /* 799 units, long tier          */
    { "swipe-long-speed",  2.81 },       /* units/ms, long tier           */
    { "swipe-start-speed", 2.81 },       /* candidate floor: the lower tier speed */
    { "swipe-lockout-ms",  250 },
    { "tap-max-ms",        249 },        /* dur < 250 ms                  */
    { "tap-max-move",      0.029703 },   /* 96 units radius, both axes    */
    { "tap-gap-ms",        250 },
    { "tap-near",          0.0346535 },  /* 112 units                     */
    { "key-cancels-tap",   1 },
};
static const struct feel_set feel_loose[] = {
    { "swipe-min-x",       0.05 },       /* 161 units, the trace-tuned value */
    { "swipe-max-y",       0 },
    { "swipe-max-ms",      350 },
    { "swipe-speed",       0 },
    { "swipe-long-x",      0 },
    { "swipe-long-speed",  0 },
    { "swipe-start-speed", 0 },
    { "swipe-lockout-ms",  0 },
    { "tap-max-ms",        200 },
    { "tap-max-move",      0.03 },
    { "tap-gap-ms",        300 },
    { "tap-near",          0 },
    { "key-cancels-tap",   0 },
};
static const struct {
    const char *name;
    const struct feel_set *set;
    size_t n;
} presets[] = {
    { "bb10",  feel_bb10,  sizeof feel_bb10 / sizeof feel_bb10[0] },
    { "loose", feel_loose, sizeof feel_loose / sizeof feel_loose[0] },
};

int gesture_option_set(gesture_config *cfg, const char *name, double value)
{
    size_t i;
    for (i = 0; i < sizeof opt_table / sizeof opt_table[0]; i++) {
        if (strcmp(opt_table[i].name, name))
            continue;
        if (opt_table[i].kind == OPT_D)
            *(double *)((char *)cfg + opt_table[i].off) = value;
        else
            *(int *)((char *)cfg + opt_table[i].off) = (int)value;
        return 1;
    }
    return 0;
}

int gesture_feel_apply(gesture_config *cfg, const char *name)
{
    size_t p, k;
    for (p = 0; p < sizeof presets / sizeof presets[0]; p++) {
        if (strcmp(presets[p].name, name))
            continue;
        for (k = 0; k < presets[p].n; k++)
            gesture_option_set(cfg, presets[p].set[k].opt, presets[p].set[k].value);
        return 1;
    }
    return 0;
}

void gesture_config_defaults(gesture_config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->scroll_start = 0.02;
    cfg->dtap_x0      = 0.88;
    cfg->dtap_x1      = 1.00;
    cfg->dtap_y0      = 0.66;
    cfg->dtap_y1      = 1.00;
    cfg->caret_step   = 0.012;
    cfg->scroll_scale = 0.06;
    cfg->horiz_bias  = 1.5;
    cfg->park_idle_ms = 400;
    cfg->key_guard_ms = 1000;
    cfg->tap_typing_ms = 2000;
    cfg->scroll_typing_ms = 2000;
    cfg->mode_tap     = 1;
    cfg->mouse_gain   = 0.6;
    cfg->scroll_gain  = 0.8;
    cfg->scroll_natural = 1;
    cfg->swipe_undo = 1;
    cfg->swipe_typing_ms = 10000;
    cfg->caret_taps = 2;
    cfg->scroll_mode = SCROLL_DRAG;
    cfg->drag_x = 720;
    cfg->drag_h_y = 400;
    cfg->drag_up_y = 1250;
    cfg->drag_down_y = 900;
    gesture_feel_apply(cfg, "bb10");   /* the default preset */
}

void gesture_state_init(gesture_state *st, const gesture_config *cfg,
                        int32_t xmin, int32_t xmax,
                        int32_t ymin, int32_t ymax)
{
    (void)cfg;
    memset(st, 0, sizeof *st);
    st->xmin = xmin; st->xmax = xmax; st->ymin = ymin; st->ymax = ymax;
    st->mode = GM_PHONE;
    st->last_key_ms = -1000000000LL;
    st->swipe_t = -1000000000LL;
}

static void push(gesture_state *st, int type, uint16_t code, int32_t value)
{
    if (st->nout < GESTURE_MAX_ACTIONS) {
        st->out[st->nout].type = type;
        st->out[st->nout].code = code;
        st->out[st->nout].value = value;
        st->nout++;
    }
}

static bool guarded(const gesture_state *st, const gesture_config *cfg,
                    int64_t t)
{
    return st->keys_down > 0 ||
           (t - st->last_key_ms) < (int64_t)cfg->key_guard_ms;
}

/* --- virtual touchpad: two fingers moving together ------------------------ */

static void pad_abs(gesture_state *st, uint16_t code, int32_t v)
{
    push(st, ACT_PAD_ABS, code, v);
}

static int32_t clamp_i(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Finger i (0, 1) of the pair sits PAD_SEP apart in X around the centre. */
static int32_t pad_fx(const gesture_state *st, int i)
{
    return st->pad_x + (i ? PAD_SEP / 2 : -PAD_SEP / 2);
}

/* Both fingers land in one frame, so libinput never sees a lone finger
 * (which would move the pointer).  ABS_X/Y mirror finger 0, as the kernel's
 * pointer emulation does.  The pointer park waits for the first actual
 * scroll step (pad_move), so a stroke that never scrolls parks nothing. */
static void pad_land(gesture_state *st)
{
    int i;
    st->pad_x = PAD_W / 2;
    st->pad_y = PAD_H / 2;
    st->pad_down = true;
    st->pad_rx = st->pad_ry = 0.0;
    st->park_pending = true;
    for (i = 0; i < 2; i++) {
        pad_abs(st, ABS_MT_SLOT, i);
        pad_abs(st, ABS_MT_TRACKING_ID, st->pad_id++ & PAD_ID_MAX);
        pad_abs(st, ABS_MT_POSITION_X, pad_fx(st, i));
        pad_abs(st, ABS_MT_POSITION_Y, st->pad_y);
    }
    push(st, ACT_PAD_KEY, BTN_TOUCH, 1);
    push(st, ACT_PAD_KEY, BTN_TOOL_DOUBLETAP, 1);
    pad_abs(st, ABS_X, pad_fx(st, 0));
    pad_abs(st, ABS_Y, st->pad_y);
}

/* Move the pair by a surface-unit delta.  Natural scrolling moves the pair
 * against the finger: libinput reports fingers moving down as scrolling
 * down, i.e. content moving up. */
static void pad_move(gesture_state *st, const gesture_config *cfg,
                     int32_t dx, int32_t dy)
{
    double k = cfg->scroll_gain * (cfg->scroll_natural ? -1.0 : 1.0);
    /* The gain is fractional: the part of a move that is not a whole pad
     * unit is carried to the next frame.  Truncating each frame would lose
     * travel (3.3 x 1 unit = 3 every frame).  A clamp at the pad edge drops
     * the carry, so it cannot push back later. */
    double ex = st->pad_rx + dx * k, ey = st->pad_ry + dy * k;
    int32_t mx = (int32_t)ex, my = (int32_t)ey;
    int32_t nx = clamp_i(st->pad_x + mx, PAD_SEP, PAD_W - PAD_SEP);
    int32_t ny = clamp_i(st->pad_y + my, 0, PAD_H);
    int i;

    st->pad_rx = nx == st->pad_x + mx ? ex - mx : 0.0;
    st->pad_ry = ny == st->pad_y + my ? ey - my : 0.0;
    if (nx == st->pad_x && ny == st->pad_y)
        return;
    if (st->park_pending) {          /* the first scroll step: park now */
        st->park_pending = false;
        push(st, ACT_PARK, 0, 0);
    }
    st->pad_x = nx;
    st->pad_y = ny;
    for (i = 0; i < 2; i++) {
        pad_abs(st, ABS_MT_SLOT, i);
        pad_abs(st, ABS_MT_POSITION_X, pad_fx(st, i));
        pad_abs(st, ABS_MT_POSITION_Y, ny);
    }
    pad_abs(st, ABS_X, pad_fx(st, 0));
    pad_abs(st, ABS_Y, ny);
}

/* Lift both fingers: libinput ends the scroll with a zero event, and the
 * toolkit starts its glide. */
static void pad_lift(gesture_state *st)
{
    int i;
    if (!st->pad_down)
        return;
    st->pad_down = false;
    for (i = 0; i < 2; i++) {
        pad_abs(st, ABS_MT_SLOT, i);
        pad_abs(st, ABS_MT_TRACKING_ID, -1);
    }
    push(st, ACT_PAD_KEY, BTN_TOUCH, 0);
    push(st, ACT_PAD_KEY, BTN_TOOL_DOUBLETAP, 0);
}

/* --- virtual touchscreen: one finger dragged by the scroll (drag mode) ---- */

static void touch_abs(gesture_state *st, uint16_t code, int32_t v)
{
    push(st, ACT_TOUCH_ABS, code, v);
}

static void touch_key(gesture_state *st, uint16_t code, int32_t v)
{
    push(st, ACT_TOUCH_KEY, code, v);
}

/* One screen axis after a finger travel of delta screen units (already
 * scaled by the gain and direction).  The part that is not a whole unit is
 * carried in *carry; a clamp at the screen edge drops it. */
static int32_t drag_axis(int32_t pos, double *carry, double delta)
{
    double e = *carry + delta;
    int32_t m = (int32_t)e;
    int32_t n = clamp_i(pos + m, 0, DRAG_MAX);

    *carry = n == pos + m ? e - m : 0.0;
    return n;
}

/* Horizontal drag: the real finger's x on the surface, mapped linearly onto
 * the screen (the two have the same physical width).  Classic mirrors the
 * mapping about the screen centre. */
static int32_t drag_map(const gesture_state *st, const gesture_config *cfg,
                        int32_t x)
{
    int32_t xr = st->xmax - st->xmin;
    int32_t m;

    if (xr <= 0)
        return DRAG_MAX / 2;
    m = (int32_t)((int64_t)(clamp_i(x, st->xmin, st->xmax) - st->xmin)
                  * DRAG_MAX / xr);
    return cfg->scroll_natural ? m : DRAG_MAX - m;
}

/* The finger goes down.  A horizontal stroke lands at (mapped x, drag-h-y).
 * A vertical one lands at (drag-x, drag-up-y or drag-down-y), by the sign of
 * its first motion dy. */
static void drag_land(gesture_state *st, const gesture_config *cfg,
                      bool horiz, int32_t x, int32_t dy)
{
    if (horiz) {
        st->drag_x = drag_map(st, cfg, x);
        st->drag_y = clamp_i(cfg->drag_h_y, 0, DRAG_MAX);
    } else {
        st->drag_x = clamp_i(cfg->drag_x, 0, DRAG_MAX);
        st->drag_y = clamp_i(dy < 0 ? cfg->drag_up_y : cfg->drag_down_y,
                             0, DRAG_MAX);
    }
    st->drag_down = true;
    st->drag_ry = 0.0;
    touch_abs(st, ABS_MT_SLOT, 0);
    touch_abs(st, ABS_MT_TRACKING_ID, st->touch_id++ & PAD_ID_MAX);
    touch_abs(st, ABS_MT_POSITION_X, st->drag_x);
    touch_abs(st, ABS_MT_POSITION_Y, st->drag_y);
    touch_key(st, BTN_TOUCH, 1);
    touch_abs(st, ABS_X, st->drag_x);
    touch_abs(st, ABS_Y, st->drag_y);
}

/* Vertical drag: move the finger by the real finger's vertical travel times
 * scroll_gain.  Natural direction: the finger moves the way the real one
 * does (content follows it); classic: the other way. */
static void drag_move(gesture_state *st, const gesture_config *cfg, int32_t dy)
{
    double k = cfg->scroll_gain * (cfg->scroll_natural ? 1.0 : -1.0);
    int32_t ny = drag_axis(st->drag_y, &st->drag_ry, dy * k);

    if (ny == st->drag_y)
        return;
    st->drag_y = ny;
    touch_abs(st, ABS_MT_POSITION_Y, ny);
    touch_abs(st, ABS_Y, ny);
}

/* Horizontal drag: the finger follows the real x through drag_map.  No gain. */
static void drag_follow_x(gesture_state *st, const gesture_config *cfg,
                          int32_t x)
{
    int32_t nx = drag_map(st, cfg, x);

    if (nx == st->drag_x)
        return;
    st->drag_x = nx;
    touch_abs(st, ABS_MT_POSITION_X, nx);
    touch_abs(st, ABS_X, nx);
}

static void drag_lift(gesture_state *st)
{
    if (!st->drag_down)
        return;
    st->drag_down = false;
    touch_abs(st, ABS_MT_SLOT, 0);
    touch_abs(st, ABS_MT_TRACKING_ID, -1);
    touch_key(st, BTN_TOUCH, 0);
}

/* Phone-mode scroll begins at (x, y): land the pair (pad mode; the pointer
 * park follows on the first scroll step), or land the drag finger (drag
 * mode). */
static void scroll_begin(gesture_state *st, const gesture_config *cfg,
                         bool horiz, int32_t x, int32_t y)
{
    st->scrolling = true;
    st->scroll_axis_h = horiz;
    st->xp = x;
    st->yp = y;
    st->scroll_res = 0;
    if (cfg->scroll_mode == SCROLL_DRAG)
        drag_land(st, cfg, horiz, x, y - st->y0);
    else
        pad_land(st);
}

/* Every way a scroll ends (stroke end, typing guard, second finger, mode
 * toggle) comes here, so either kind of virtual finger is lifted. */
static void scroll_end(gesture_state *st)
{
    st->scrolling = false;
    pad_lift(st);
    drag_lift(st);
}

static void drop_stroke(gesture_state *st)
{
    st->down = false;
    scroll_end(st);
    st->del_armed = false;
    st->caret = false;
    st->dtap_armed = false;
}

void gesture_key_event(gesture_state *st, const struct input_event *ev)
{
    /* MSC_RAW: passport-keysd's report of a physical key going down (1) or up (0).  Its EV_KEY events are not enough:
     * a held Space, or a letter until it is released, sends none, and the guard would not see the finger press. */
    if (ev->type != EV_KEY && !(ev->type == EV_MSC && ev->code == MSC_RAW))
        return;
    if (ev->value == 1)
        st->keys_down++;
    else if (ev->value == 0 && st->keys_down > 0)
        st->keys_down--;
    st->last_key_ms = ev_ms(ev);
}

int gesture_set_mode(gesture_state *st, gesture_mode m)
{
    st->nout = 0;
    st->zone_pending = false;
    st->trace_ready = false;
    st->mode = m;
    drop_stroke(st);
    st->tap_pending = false;
    st->two = false;
    return st->nout;
}

static void tap_key(gesture_state *st, uint16_t key)
{
    push(st, ACT_KEY, key, 1);
    push(st, ACT_KEY, key, 0);
}

/* Mouse-mode wheel deltas (phone mode uses the virtual touchpad): a tick
 * is scroll_scale of the range.  The sign here is the classic one; the
 * shell flips it for natural scrolling. */
static void wheel_deltas(gesture_state *st, const gesture_config *cfg,
                         int32_t d, bool horiz)
{
    double range = horiz ? (double)(st->xmax - st->xmin)
                         : (double)(st->ymax - st->ymin);
    double tick = cfg->scroll_scale * range;
    if (tick < 1.0)
        tick = 1.0;
    st->scroll_res += d;
    while ((double)st->scroll_res >= tick ||
           (double)st->scroll_res <= -tick) {
        int dir;
        if (st->scroll_res > 0) {
            dir = -1;                /* content follows the finger */
            st->scroll_res -= (int64_t)tick;
        } else {
            dir = 1;
            st->scroll_res += (int64_t)tick;
        }
        if (horiz) {
            push(st, ACT_REL, REL_HWHEEL_HI_RES, 120 * dir);
            push(st, ACT_REL, REL_HWHEEL, dir);
        } else {
            push(st, ACT_REL, REL_WHEEL_HI_RES, 120 * dir);
            push(st, ACT_REL, REL_WHEEL, dir);
        }
    }
}

/* Taps before a held touch that enters caret mode, at least 1. */
static int tap_count(const gesture_config *cfg)
{
    return cfg->caret_taps < 1 ? 1 : cfg->caret_taps;
}

/* One arrow step, in raw units, the same on X and Y: caret_step of the X
 * range (X is 40.4 units per mm and Y 39.3 from the fallback ranges, so the
 * two steps differ by about 3%). */
static int32_t caret_step_units(const gesture_state *st,
                                const gesture_config *cfg)
{
    int32_t s = (int32_t)(cfg->caret_step * (st->xmax - st->xmin));
    return s < 1 ? 1 : s;
}

/* Arrow keys per frame at most.  Each arrow is two actions and a frame has
 * GESTURE_MAX_ACTIONS slots; push() drops what does not fit, and a dropped
 * key release would leave the arrow stuck.  The rest of a big jump is
 * emitted on the next frames, since cx/cy only advance by whole steps. */
#define CARET_MAX_PER_FRAME 8

/* Caret: the reference point (cx, cy) advances only by whole steps, so the
 * travel that is not yet a step is kept and no motion is lost.  Both axes
 * step freely, diagonals included; X steps are emitted first.  Travel under
 * one step emits nothing, which is the dead zone that keeps the second
 * tap's landing from moving the caret. */
static void caret_move(gesture_state *st, const gesture_config *cfg,
                       int32_t x, int32_t y)
{
    int32_t step = caret_step_units(st, cfg);
    int32_t nx = (x - st->cx) / step;   /* whole steps, toward zero */
    int32_t ny = (y - st->cy) / step;
    int budget = CARET_MAX_PER_FRAME;
    int32_t k;

    for (k = 0; k < abs(nx) && budget > 0; k++, budget--) {
        st->cx += nx > 0 ? step : -step;
        tap_key(st, nx > 0 ? KEY_RIGHT : KEY_LEFT);
        st->caret_steps++;
    }
    for (k = 0; k < abs(ny) && budget > 0; k++, budget--) {
        st->cy += ny > 0 ? step : -step;
        tap_key(st, ny > 0 ? KEY_DOWN : KEY_UP);
        st->caret_steps++;
    }
}

/* Is the point inside the command double-tap zone?  Compared in raw
 * units against fraction * range, so no division. */
static bool in_zone(const gesture_state *st, const gesture_config *cfg,
                    int32_t x, int32_t y)
{
    double xr = (double)(st->xmax - st->xmin);
    double yr = (double)(st->ymax - st->ymin);
    double fx = (double)(x - st->xmin), fy = (double)(y - st->ymin);
    return fx >= cfg->dtap_x0 * xr && fx <= cfg->dtap_x1 * xr &&
           fy >= cfg->dtap_y0 * yr && fy <= cfg->dtap_y1 * yr;
}

/* Is the point within the tap-near radius of the first tap's start?
 * Integer radius (truncated like the other fractions); 0 = any point. */
static bool near_first_tap(const gesture_state *st, const gesture_config *cfg,
                           int32_t x, int32_t y)
{
    int32_t r = (int32_t)(cfg->tap_near * (st->xmax - st->xmin));
    int64_t dx = x - st->tap1x, dy = y - st->tap1y;
    return r <= 0 || dx * dx + dy * dy <= (int64_t)r * r;
}

static void stroke_start(gesture_state *st, const gesture_config *cfg,
                         int64_t t)
{
    st->down = true;
    st->two = st->s[1].down;
    st->t0 = t;
    st->x0 = st->s[0].x;
    st->y0 = st->s[0].y;
    st->xp = st->x0;
    st->yp = st->y0;
    st->scrolling = false;
    st->del_armed = false;
    st->scroll_res = 0;
    st->two_last = st->s[0].y + (st->s[1].down ? st->s[1].y : st->s[0].y);
    st->dtap_armed = false;
    st->prior_taps = 0;
    if (st->tap_pending) {
        st->tap_pending = false;
        if (t - st->tap_t > (int64_t)cfg->tap_gap_ms)
            st->why = "gap since the previous tap > tap-gap-ms";
        else {
            /* a touch inside the gap continues the tap chain */
            st->prior_taps = st->taps;
            st->zone_pending = false;  /* a third touch cancels the bar toggle */
            if (st->prior_taps >= tap_count(cfg)) {
                st->caret = true;      /* held after enough taps: caret drag */
                st->cx = st->x0;
                st->cy = st->y0;
            }
            /* two touch points in the zone: a command if this one taps */
            st->dtap_armed = st->prior_taps == 1 &&
                             in_zone(st, cfg, st->tap1x, st->tap1y) &&
                             in_zone(st, cfg, st->x0, st->y0) &&
                             near_first_tap(st, cfg, st->x0, st->y0);
        }
    }
}

/* Run the bar toggle that waited for a possible third touch, once the gap
 * has passed with no touch. */
static void zone_expire(gesture_state *st, const gesture_config *cfg,
                        int64_t t)
{
    if (st->zone_pending && t - st->zone_t > (int64_t)cfg->tap_gap_ms) {
        /* a key event after the double tap cancels it (BB10) */
        if (!(cfg->key_cancels_tap && st->last_key_ms > st->zone_t))
            push(st, ACT_COMMAND, 1, 1);
        st->zone_pending = false;
        st->tap_pending = false;
    }
}

/* Fill st->trace for the contact that ends at time t. */
static void trace_done(gesture_state *st, const gesture_config *cfg,
                       int64_t t, const char *decision)
{
    gesture_trace *tr = &st->trace;
    tr->dur_ms = t - st->ct0;
    tr->x0 = st->cx0;
    tr->y0 = st->cy0;
    tr->dx = st->s[0].x - st->cx0;
    tr->dy = st->s[0].y - st->cy0;
    tr->path = st->path;
    tr->peak_v = st->peak;
    tr->mean_v = tr->dur_ms > 0 ? st->path / (double)tr->dur_ms : 0;
    tr->line = hypot((double)tr->dx, (double)tr->dy);
    tr->line_v = tr->line / (double)(tr->dur_ms > 0 ? tr->dur_ms : 1);
    tr->zone = in_zone(st, cfg, st->cx0, st->cy0);
    tr->gap_ms = st->gap_ms;
    tr->guarded = st->cguard;
    tr->caret_steps = st->caret_steps;
    tr->taps = st->prior_taps;
    tr->step_units = caret_step_units(st, cfg);
    tr->decision = decision;
    tr->why = st->why;
    st->trace_ready = true;
}

/* Tap radius: the straight line from touch-down to lift is under the
 * radius (tap-max-move of the X range, the same on both axes). */
static bool in_tap_radius(const gesture_config *cfg, int32_t mvx,
                          int32_t mvy, int32_t xr)
{
    int64_t r = (int32_t)(cfg->tap_max_move * xr);
    return (int64_t)mvx * mvx + (int64_t)mvy * mvy < r * r;
}

/* Why a contact was not a tap. */
static const char *not_tap_why(const gesture_config *cfg, int64_t dur,
                               int32_t mvx, int32_t mvy, int32_t xr)
{
    if (dur > (int64_t)cfg->tap_max_ms)
        return "too long for a tap (dur > tap-max-ms)";
    if (!in_tap_radius(cfg, mvx, mvy, xr))
        return "moved too far for a tap (tap-max-move radius)";
    return NULL;
}

/* Record a slot's contact-start position, once per contact. */
static void slot_start(gesture_state *st, int i)
{
    if (st->sseen & (1u << i))
        return;
    st->sseen |= (uint8_t)(1u << i);
    st->sx0[i] = st->s[i].x;
    st->sy0[i] = st->s[i].y;
}

/* The mode tap: three fingers were down together, every one of them still
 * inside the tap radius (the single-tap rule, per finger), all lifted within
 * tap-max-ms of the first touch-down. */
static bool is_mode_tap(const gesture_state *st, const gesture_config *cfg,
                        int64_t dur, int32_t xr)
{
    int i;
    if (!st->three || !cfg->mode_tap || dur > (int64_t)cfg->tap_max_ms)
        return false;
    for (i = 0; i < GESTURE_NSLOTS; i++)
        if ((st->sseen & (1u << i)) &&
            !in_tap_radius(cfg, st->s[i].x - st->sx0[i],
                           st->s[i].y - st->sy0[i], xr))
            return false;
    return true;
}

/* The swipe test at lift (BB10 rule): the straight line from the touch-down
 * point and the average speed over the whole touch.  Returns NULL and sets
 * *decision when a tier accepts, else the reason the test rejects. */
static const char *swipe_verdict(const gesture_config *cfg, int32_t xr,
                                 int dir, int32_t dx, int32_t dy,
                                 int64_t dur, const char **decision)
{
    int32_t adx = abs(dx), ady = abs(dy);
    int32_t min_x = (int32_t)(cfg->swipe_min_x * xr);
    int32_t max_y = (int32_t)(cfg->swipe_max_y * xr);
    int32_t long_x = (int32_t)(cfg->swipe_long_x * xr);
    double speed = hypot((double)dx, (double)dy) / (double)(dur > 0 ? dur : 1);
    bool dir_ok = dir < 0 ? dx < 0 : dx > 0;
    bool short_dist = adx >= min_x, long_dist = long_x > 0 && adx >= long_x;

    if (!dir_ok)
        return "wrong direction";
    if (short_dist && (max_y <= 0 || ady <= max_y) &&
        (cfg->swipe_max_ms <= 0 || dur <= (int64_t)cfg->swipe_max_ms) &&
        speed >= cfg->swipe_speed) {
        *decision = dir < 0 ? "delete-word swipe (tier 1)"
                            : "undo swipe (tier 1)";
        return NULL;
    }
    if (long_dist && speed >= cfg->swipe_long_speed) {
        *decision = dir < 0 ? "delete-word swipe (tier 2)"
                            : "undo swipe (tier 2)";
        return NULL;
    }
    if (!short_dist && !long_dist)
        return "shorter than swipe-min-x / swipe-long-x";
    if (max_y > 0 && ady > max_y)
        return "too far off the line (swipe-max-y)";
    if (cfg->swipe_max_ms > 0 && dur > (int64_t)cfg->swipe_max_ms)
        return "slower than swipe-max-ms";
    return "average speed too low (swipe-speed / swipe-long-speed)";
}

/* The stroke started within window_ms of the last key event (0 = off).  The
 * tap window and the scroll window both use this test. */
static bool typing_recent(const gesture_state *st, int window_ms)
{
    return window_ms > 0 && st->t0 - st->last_key_ms < (int64_t)window_ms;
}

/* A scroll stroke that started within scroll-typing-ms of a key is not a
 * scroll: no scroll actions and no park.  Swipes are decided before this
 * check, so they still count while typing. */
static bool typed_scroll_drop(gesture_state *st, const gesture_config *cfg)
{
    if (!typing_recent(st, cfg->scroll_typing_ms))
        return false;
    st->why = "scroll stroke within scroll-typing-ms of the last key event";
    return true;
}

static void stroke_end(gesture_state *st, const gesture_config *cfg,
                       int64_t t)
{
    int32_t xr = st->xmax - st->xmin;
    int64_t dur = t - st->t0;
    int32_t mvx = st->s[0].x - st->x0, mvy = st->s[0].y - st->y0;
    bool tap = !st->scrolling && dur <= (int64_t)cfg->tap_max_ms &&
               in_tap_radius(cfg, mvx, mvy, xr);
    const char *dec = "none";
    bool mtap = is_mode_tap(st, cfg, dur, xr);

    /* tap-typing-ms: a tap or click whose stroke starts within
     * tap-typing-ms of the last key event is dropped.  The key guard alone
     * is shorter than real typing rhythm, and a resting finger that lifts
     * reads as a tap that would move focus off the field. */
    if (typing_recent(st, cfg->tap_typing_ms)) {
        if (tap || mtap) {
            tap = false;
            mtap = false;
            st->why = "tap or click within tap-typing-ms of the last key event";
        }
    }

    st->down = false;
    if (mtap) {
        /* one action; main.c runs the same toggle as SIGUSR1.  The chain
         * state is left alone: this tap starts nothing. */
        push(st, ACT_COMMAND, 2, 1);
        dec = "three-finger tap: mode toggle";
    } else if (st->mode == GM_MOUSE) {
        if (tap) {
            uint16_t btn = st->two ? BTN_RIGHT : BTN_LEFT;
            push(st, ACT_BTN, btn, 1);
            push(st, ACT_BTN, btn, 0);
            dec = st->two ? "mouse right click" : "mouse left click";
        } else {
            dec = "mouse move/scroll";
        }
    } else {
        if (st->del_armed) {
            const char *win = NULL;
            const char *why = swipe_verdict(cfg, xr, st->swipe_dir, mvx, mvy,
                                            dur, &win);
            bool locked = !why && cfg->swipe_lockout_ms > 0 &&
                          t - st->swipe_t <= (int64_t)cfg->swipe_lockout_ms;
            if (why) {
                dec = st->swipe_dir < 0 ? "delete swipe rejected"
                                        : "undo swipe rejected";
                st->why = why;
            } else if (locked) {
                dec = st->swipe_dir < 0 ? "delete swipe dropped"
                                        : "undo swipe dropped";
                st->why = "within swipe-lockout-ms of the last swipe";
            } else {
                push(st, ACT_KEY, KEY_LEFTCTRL, 1);
                tap_key(st, st->swipe_dir < 0 ? KEY_BACKSPACE : KEY_Z);
                push(st, ACT_KEY, KEY_LEFTCTRL, 0);
                st->swipe_t = t;
                dec = win;
            }
        } else if (tap && st->dtap_armed && tap_count(cfg) == 1) {
            push(st, ACT_COMMAND, 1, 1);  /* in-zone double-tap: key bar */
            st->tap_pending = false;      /* a third tap starts afresh */
            dec = "zone double-tap command";
        } else if (tap) {
            st->taps = st->prior_taps + 1;  /* this tap extends the chain */
            st->tap_pending = true;  /* maybe the next tap of a chain */
            st->tap_t = t;
            st->tap1x = st->x0;
            st->tap1y = st->y0;
            if (st->dtap_armed) {
                /* a zone double-tap with caret-taps > 1: the bar toggle
                 * waits one tap-gap-ms for a third touch (caret mode) */
                st->zone_pending = true;
                st->zone_t = t;
                dec = "zone double-tap (toggle waits for tap-gap-ms)";
            } else {
                dec = st->caret ? "second tap (caret mode, no slide)" : "tap";
            }
        } else if (st->caret) {
            dec = "caret slide";
        } else if (st->scrolling) {
            dec = "scroll";
        } else {
            const char *w = not_tap_why(cfg, dur, mvx, mvy, xr);
            if (!st->why)
                st->why = w ? w : "below the scroll start threshold";
        }
    }
    trace_done(st, cfg, t, dec);
    scroll_end(st);
    st->del_armed = false;
    st->caret = false;
    st->dtap_armed = false;
    st->two = false;
    st->three = false;
    st->sseen = 0;
}

static void motion(gesture_state *st, const gesture_config *cfg, int64_t t)
{
    int32_t x, y, dx, dy;

    if (!st->down)
        return;
    x = st->s[0].x;
    y = st->s[0].y;
    if (st->s[1].down)
        st->two = true;

    if (st->mode == GM_MOUSE) {
        if (st->s[1].down) {         /* two-finger slide: scroll */
            if (typed_scroll_drop(st, cfg))
                return;
            int32_t sum = st->s[0].y + st->s[1].y;
            if (!st->second_prev)
                st->two_last = sum;  /* second finger just landed: no jump */
            dy = sum - st->two_last;
            st->two_last = sum;
            wheel_deltas(st, cfg, dy, false);
            return;
        }
        dx = x - st->xp;
        dy = y - st->yp;
        st->xp = x;
        st->yp = y;
        if (dx || dy) {
            push(st, ACT_REL, REL_X, (int32_t)(dx * cfg->mouse_gain));
            push(st, ACT_REL, REL_Y, (int32_t)(dy * cfg->mouse_gain));
        }
        return;
    }

    /* phone mode */
    if (st->s[1].down) {             /* multi-finger strokes do nothing */
        scroll_end(st);
        return;
    }
    if (st->caret) {
        caret_move(st, cfg, x, y);
        return;
    }
    if (st->del_armed) {
        if (cfg->swipe_max_ms > 0 && (t - st->t0) > (int64_t)cfg->swipe_max_ms) {
            st->del_armed = false;   /* too slow after all: scroll instead */
            if (typed_scroll_drop(st, cfg))
                return;
            scroll_begin(st, cfg, true, x, y);
        } else {
            return;                  /* committed to a delete swipe */
        }
    }
    dx = x - st->x0;
    dy = y - st->y0;
    if (!st->scrolling) {
        int32_t xr = st->xmax - st->xmin, yr = st->ymax - st->ymin;
        int32_t adx = abs(dx), ady = abs(dy);
        bool horiz, fast, sideways_swipe;
        if (adx < cfg->scroll_start * xr && ady < cfg->scroll_start * yr)
            return;                  /* start threshold not reached */
        horiz = adx > cfg->horiz_bias * ady;   /* mostly sideways? */
        /* Candidate: fast enough at some frame so far (peak speed), and
         * within swipe-max-ms when that is on.  Held until lift: no scroll
         * is sent for a candidate, and lift decides (swipe_verdict). */
        fast = (cfg->swipe_max_ms <= 0 ||
                (t - st->t0) <= (int64_t)cfg->swipe_max_ms) &&
               st->peak >= cfg->swipe_start_speed;
        /* a leftward stroke is a delete candidate, a rightward one an undo
         * candidate (if enabled).  Both edit text, so they count only while
         * typing: within swipe-typing-ms of the last key event.  Any other
         * time a fast sideways stroke scrolls like a slow one. */
        sideways_swipe = (dx < 0 || (dx > 0 && cfg->swipe_undo)) &&
                         (cfg->swipe_typing_ms <= 0 ||
                          (t - st->last_key_ms) <= (int64_t)cfg->swipe_typing_ms);
        if (horiz && fast && sideways_swipe) {
            st->del_armed = true;    /* fast sideways stroke */
            st->swipe_dir = dx < 0 ? -1 : 1;
            return;
        }
        if (typed_scroll_drop(st, cfg))
            return;                  /* typing: this stroke scrolls nothing */
        if (sideways_swipe && !horiz)
            st->why = "not sideways enough at the scroll start (horiz-bias)";
        else if (sideways_swipe && !fast)
            st->why = "too slow at the scroll start (swipe-start-speed / swipe-max-ms)";
        scroll_begin(st, cfg, horiz, x, y);
        return;                      /* the pair lands; it moves next frame */
    }
    dx = x - st->xp;
    dy = y - st->yp;
    st->xp = x;
    st->yp = y;
    if (cfg->scroll_mode == SCROLL_DRAG) {
        if (st->scroll_axis_h)       /* the axis lock: horizontal follows x only */
            drag_follow_x(st, cfg, x);
        else
            drag_move(st, cfg, dy);
    } else if (st->scroll_axis_h) {
        pad_move(st, cfg, dx, 0);
    } else {
        pad_move(st, cfg, 0, dy);
    }
}

/* One frame ends at SYN_REPORT.  Touch-down and touch-up come from the
 * slot down flags; BTN_TOUCH is not used.  While the typing guard is
 * active the stroke is dropped and none starts.  The slot state is
 * still tracked (touching), so a finger that is down when the guard
 * expires stays ignored until it lifts. */
static void frame(gesture_state *st, const gesture_config *cfg, int64_t t)
{
    bool now = st->s[0].down || st->s[1].down;
    bool g = guarded(st, cfg, t);
    zone_expire(st, cfg, t);

    if (now && !st->touching) {          /* a contact begins: trace numbers */
        st->ct0 = t;
        st->cx0 = st->lx = st->s[0].x;
        st->cy0 = st->ly = st->s[0].y;
        st->lt = t;
        st->path = st->peak = 0;
        st->cguard = false;
        st->why = NULL;
        st->caret_steps = 0;
        st->gap_ms = st->tap_pending ? t - st->tap_t : -1;
        st->three = false;
        st->sseen = 0;
        /* A contact that lands inside the guard window waits: it starts as
         * a normal stroke when the window ends, if it is still down then. */
        st->waiting = g;
    }
    if (now) {
        int i;
        for (i = 0; i < GESTURE_NSLOTS; i++)
            if (st->s[i].down)
                slot_start(st, i);
        if (st->s[0].down && st->s[1].down && st->s[2].down)
            st->three = true;
        double d = hypot((double)(st->s[0].x - st->lx),
                         (double)(st->s[0].y - st->ly));
        if (t > st->lt && d / (double)(t - st->lt) > st->peak)
            st->peak = d / (double)(t - st->lt);
        st->path += d;
        st->lx = st->s[0].x;
        st->ly = st->s[0].y;
        st->lt = t;
        if (g)
            st->cguard = true;
    }
    if (!now && st->touching && !st->down && st->cguard) {
        st->why = "typing guard (key down or within key-guard-ms)";
        trace_done(st, cfg, t, "ignored");
    }
    /* A key held down, or a key pressed during a live stroke, drops it. */
    if (g && (st->down || st->keys_down > 0))
        drop_stroke(st);
    /* A contact that landed inside the window starts once the window has
     * passed, from the point it is at then; a stroke that lifts inside the
     * window never starts (it stays "ignored" in the trace). */
    else if (!g && now && (st->waiting || !st->touching)) {
        st->waiting = false;
        stroke_start(st, cfg, t);
    } else if (!now && st->touching && st->down)
        stroke_end(st, cfg, t);
    if (!now)
        st->waiting = false;
    st->touching = now;
    motion(st, cfg, t);
    st->second_prev = st->s[1].down;
}

int gesture_touch_event(gesture_state *st, const gesture_config *cfg,
                        const struct input_event *ev)
{
    int64_t t = ev_ms(ev);

    st->nout = 0;
    st->trace_ready = false;
    if (ev->type == EV_SYN) {
        if (ev->code == SYN_REPORT && st->dirty) {
            st->dirty = false;
            frame(st, cfg, t);
        }
        return st->nout;
    }
    if (ev->type != EV_ABS)
        return 0;                    /* BTN_TOUCH is ignored: slots say it */
    switch (ev->code) {
    case ABS_MT_SLOT:
        st->slot = ev->value;
        if (st->slot < 0)
            st->slot = 0;
        if (st->slot >= GESTURE_NSLOTS)
            st->slot = GESTURE_NSLOTS - 1;
        break;
    case ABS_MT_TRACKING_ID:
        st->s[st->slot].down = (ev->value >= 0);
        break;
    case ABS_MT_POSITION_X:
        st->s[st->slot].x = ev->value;
        break;
    case ABS_MT_POSITION_Y:
        st->s[st->slot].y = ev->value;
        break;
    default:
        return 0;
    }
    st->dirty = true;
    return 0;
}

int gesture_tick(gesture_state *st, const gesture_config *cfg, int64_t now)
{
    st->nout = 0;
    zone_expire(st, cfg, now);
    return st->nout;
}
