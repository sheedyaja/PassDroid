/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_gesture.c -- host-side tests for the pure gesture classifier.
 *
 * Feeds synthetic evdev event sequences to gesture.c and checks the
 * emitted actions.  Every frame ends with SYN_REPORT, as on the device.
 * Device X range 0..3232, Y range 41..906 (Passport).
 */
#include <stdio.h>
#include <string.h>
#include "gesture.h"

static int n_pass, n_fail;

#define CHECK(name, cond) do {                                        \
        if (cond) { n_pass++; printf("PASS: %s\n", name); }            \
        else { n_fail++; printf("FAIL: %s\n", name); }                 \
    } while (0)

static struct input_event MK(int type, int code, int val, int ms)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = (uint16_t)type;
    ev.code = (uint16_t)code;
    ev.value = val;
    ev.input_event_sec = ms / 1000;
    ev.input_event_usec = (ms % 1000) * 1000;
    return ev;
}

static gesture_action all[512];
static int nall;

/* The last --trace record the classifier produced, and how many. */
static gesture_trace ltr;
static int ntr;

static void setup(gesture_state *st, gesture_config *cfg)
{
    gesture_config_defaults(cfg);
    cfg->scroll_mode = SCROLL_PAD;            /* the pad tests; drag tests switch */
    cfg->swipe_typing_ms = 0;                 /* swipes always count; the typing window is tested apart */
    cfg->scroll_typing_ms = 0;                /* scrolls always count; the scroll window is tested apart */
    gesture_state_init(st, cfg, 0, 3232, 41, 906);
    nall = 0;
    ntr = 0;
}

static void setup_loose(gesture_state *st, gesture_config *cfg);

static void run(gesture_state *st, const gesture_config *cfg,
                struct input_event ev)
{
    int n = gesture_touch_event(st, cfg, &ev);
    int i;
    if (st->trace_ready) {
        ltr = st->trace;
        ntr++;
    }
    for (i = 0; i < n && nall < (int)(sizeof all / sizeof all[0]); i++)
        all[nall++] = st->out[i];
}

/* End of one frame. */
static void syn(gesture_state *st, const gesture_config *cfg, int ms)
{
    run(st, cfg, MK(EV_SYN, SYN_REPORT, 0, ms));
}

/* Put a finger in slot 0 (id >= 0) or lift it (id -1). */
static void track0(gesture_state *st, const gesture_config *cfg, int id,
                   int ms)
{
    run(st, cfg, MK(EV_ABS, ABS_MT_SLOT, 0, ms));
    run(st, cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, id, ms));
}

static int count_act(int type, int code, int val)
{
    int c = 0, i;
    for (i = 0; i < nall; i++)
        if (all[i].type == type && all[i].code == code &&
            (val < 0 || all[i].value == val))
            c++;
    return c;
}

static int count_type(int type)
{
    int c = 0, i;
    for (i = 0; i < nall; i++)
        if (all[i].type == type)
            c++;
    return c;
}

/* --- phone mode ----------------------------------------------------------- */

static void test_vertical_slide_scrolls(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 8; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
        syn(&st, &cfg, i * 10);
    }
    track0(&st, &cfg, -1, 100);
    syn(&st, &cfg, 100);
    CHECK("phone: vertical slide -> virtual touchpad scroll, no wheel",
          count_act(ACT_PARK, 0, -1) == 1 &&
          count_type(ACT_REL) == 0 &&
          count_type(ACT_KEY) == 0 && count_type(ACT_BTN) == 0);
}

/* --- virtual touchpad scroll stream ---------------------------------------- */

/* One-finger slide down the surface: Y 450 -> 930 in 8 steps of 60. */
static void slide_down(gesture_state *st, const gesture_config *cfg, int t0)
{
    int i;
    track0(st, cfg, 0, t0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, t0));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, t0));
    syn(st, cfg, t0);
    for (i = 1; i <= 8; i++) {
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, t0 + i * 10));
        syn(st, cfg, t0 + i * 10);
    }
    track0(st, cfg, -1, t0 + 100);
    syn(st, cfg, t0 + 100);
}

/* Index of the first action of a kind, -1 if none. */
static int first_act(int type, int code)
{
    int i;
    for (i = 0; i < nall; i++)
        if (all[i].type == type && all[i].code == code)
            return i;
    return -1;
}

static void test_pad_stream(void)
{
    gesture_state st; gesture_config cfg;
    int i, tids_down = 0, tids_up = 0, prev = 1 << 30;
    int first_y = -1, last_y = -1, mono = 1, land_end, x0 = -1, x1 = -1;

    setup(&st, &cfg);
    cfg.scroll_gain = 1.0;                    /* exact units; the default is tested apart */
    slide_down(&st, &cfg, 0);
    for (i = 0; i < nall; i++) {
        if (all[i].type != ACT_PAD_ABS)
            continue;
        if (all[i].code == ABS_MT_TRACKING_ID)
            all[i].value >= 0 ? tids_down++ : tids_up++;
        if (all[i].code == ABS_MT_POSITION_X) {
            if (x0 < 0) x0 = all[i].value; else if (x1 < 0) x1 = all[i].value;
        }
        if (all[i].code == ABS_MT_POSITION_Y) {
            if (first_y < 0) first_y = all[i].value;
            if (all[i].value > prev) mono = 0;
            prev = all[i].value;
            last_y = all[i].value;
        }
    }
    /* land frame: both tracking ids, BTN_TOUCH and DOUBLETAP down, all
     * before the first position change (no motion with a lone finger).
     * The park waits for the first actual scroll step. */
    land_end = first_act(ACT_PAD_KEY, BTN_TOOL_DOUBLETAP);
    CHECK("pad: two contacts land in the first frame, the park not yet",
          all[0].type == ACT_PAD_ABS && tids_down == 2 &&
          first_act(ACT_PAD_ABS, ABS_MT_TRACKING_ID) < land_end &&
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1 &&
          count_act(ACT_PAD_KEY, BTN_TOOL_DOUBLETAP, 1) == 1 &&
          first_act(ACT_PARK, 0) > land_end);
    CHECK("pad: the two fingers sit PAD_SEP apart", x1 - x0 == PAD_SEP);
    CHECK("pad: natural by default: fingers move up while the real one goes down",
          first_y == PAD_H / 2 && mono && last_y == PAD_H / 2 - 7 * 60);
    CHECK("pad: both fingers lift at the end",
          tids_up == 2 && count_act(ACT_PAD_KEY, BTN_TOUCH, 0) == 1 &&
          count_act(ACT_PAD_KEY, BTN_TOOL_DOUBLETAP, 0) == 1 &&
          !st.pad_down && !st.scrolling);
    CHECK("pad: the lift is the last action",
          all[nall - 1].type == ACT_PAD_KEY &&
          all[nall - 1].code == BTN_TOOL_DOUBLETAP && all[nall - 1].value == 0);
}

static void test_pad_direction_and_gain(void)
{
    gesture_state st; gesture_config cfg;
    int k;
    int want[3] = { PAD_H / 2 + 420, PAD_H / 2 - 840, PAD_H / 2 + 840 };

    for (k = 0; k < 3; k++) {
        setup(&st, &cfg);
        cfg.scroll_gain = 1.0;                /* exact units; the default is tested apart */
        if (k == 0)
            cfg.scroll_natural = 0;           /* classic */
        if (k == 1)
            cfg.scroll_gain = 2.0;
        if (k == 2) {
            cfg.scroll_natural = 0;
            cfg.scroll_gain = 2.0;
        }
        slide_down(&st, &cfg, 0);
        CHECK(k == 0 ? "pad: classic direction follows the finger's sign" :
              k == 1 ? "pad: scroll_gain 2 doubles the travel (natural)" :
                       "pad: classic and gain 2 together",
              st.pad_y == want[k]);
    }
}

static void test_pad_horizontal(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    cfg.scroll_gain = 1.0;                    /* exact units; the default is tested apart */
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1000, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 10; i++) {               /* slow: not a swipe */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1000 + i * 20, i * 100));
        syn(&st, &cfg, i * 100);
    }
    CHECK("pad: sideways slide moves the pair in X only (natural: against)",
          st.pad_down && st.pad_x == PAD_W / 2 - 120 && st.pad_y == PAD_H / 2);
}

static void test_pad_guard_mid_stroke(void)
{
    gesture_state st; gesture_config cfg; int i;
    struct input_event key_down = MK(EV_KEY, KEY_A, 1, 55);
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 4; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
        syn(&st, &cfg, i * 10);
    }
    gesture_key_event(&st, &key_down);        /* a key goes down mid-scroll */
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 800, 60));
    syn(&st, &cfg, 60);
    CHECK("pad: key mid-scroll lifts the virtual fingers",
          !st.pad_down && count_act(ACT_PAD_KEY, BTN_TOUCH, 0) == 1);
    nall = 0;
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 850, 70));
    syn(&st, &cfg, 70);
    CHECK("pad: nothing more while guarded", nall == 0);
}

static void test_pad_mode_switch_lifts(void)
{
    gesture_state st; gesture_config cfg; int i, n;
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 4; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
        syn(&st, &cfg, i * 10);
    }
    n = gesture_set_mode(&st, GM_MOUSE);
    CHECK("pad: mode switch mid-scroll returns the lift actions",
          n >= 4 && !st.pad_down && st.out[n - 1].type == ACT_PAD_KEY);
}

static void test_resting_finger_does_nothing(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 100; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + (i % 2), i * 20));
        syn(&st, &cfg, i * 20);
    }
    track0(&st, &cfg, -1, 2100);
    syn(&st, &cfg, 2100);
    CHECK("phone: resting finger -> nothing", nall == 0);
}

static void test_fast_left_swipe_deletes(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 15; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000 - i * 200, i * 10));
        syn(&st, &cfg, i * 10);
    }
    track0(&st, &cfg, -1, 150);
    syn(&st, &cfg, 150);
    CHECK("phone: fast left swipe -> ctrl+backspace",
          count_act(ACT_KEY, KEY_LEFTCTRL, 1) == 1 &&
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1 &&
          count_act(ACT_KEY, KEY_BACKSPACE, 0) == 1 &&
          count_act(ACT_KEY, KEY_LEFTCTRL, 0) == 1 &&
          count_act(ACT_REL, REL_WHEEL, -1) == 0);
}

static void test_slow_left_slide_not_delete(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 30; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000 - i * 100, i * 50));
        syn(&st, &cfg, i * 50);
    }
    track0(&st, &cfg, -1, 1500);
    syn(&st, &cfg, 1500);
    CHECK("phone: slow left slide -> hscroll, not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, -1) == 0 &&
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1);
}

static void test_double_tap_slide_caret(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    track0(&st, &cfg, 0, 0);                     /* tap 1 */
    syn(&st, &cfg, 0);
    track0(&st, &cfg, -1, 80);
    syn(&st, &cfg, 80);
    track0(&st, &cfg, 1, 200);                   /* tap 2 */
    syn(&st, &cfg, 200);
    track0(&st, &cfg, -1, 280);
    syn(&st, &cfg, 280);
    track0(&st, &cfg, 2, 450);                   /* hold and slide */
    syn(&st, &cfg, 450);
    for (i = 1; i <= 6; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i * 100, 450 + i * 20));
        syn(&st, &cfg, 450 + i * 20);
    }
    track0(&st, &cfg, -1, 600);
    syn(&st, &cfg, 600);
    CHECK("phone: double-tap + slide -> arrow keys",
          count_act(ACT_KEY, KEY_RIGHT, 1) >= 1 &&
          count_act(ACT_KEY, KEY_RIGHT, 0) == count_act(ACT_KEY, KEY_RIGHT, 1));
}

static void test_typing_guard(void)
{
    gesture_state st; gesture_config cfg;
    struct input_event key_down = MK(EV_KEY, KEY_A, 1, 0);
    struct input_event key_up = MK(EV_KEY, KEY_A, 0, 50);
    int i;
    setup(&st, &cfg);
    gesture_key_event(&st, &key_down);
    gesture_key_event(&st, &key_up);
    track0(&st, &cfg, 0, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 100));
    syn(&st, &cfg, 100);
    for (i = 1; i <= 8; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, 100 + i * 10));
        syn(&st, &cfg, 100 + i * 10);
    }
    track0(&st, &cfg, -1, 200);
    syn(&st, &cfg, 200);
    CHECK("phone: gesture during typing guard -> nothing", nall == 0);
}

/* Android: a held Space sends no EV_KEY, only passport-keysd's MSC_RAW. The guard must hold until its release. */
static void test_typing_guard_raw(void)
{
    gesture_state st; gesture_config cfg;
    struct input_event down = MK(EV_MSC, MSC_RAW, 1, 0);
    struct input_event up = MK(EV_MSC, MSC_RAW, 0, 5000);
    struct input_event other = MK(EV_MSC, MSC_SCAN, 1, 9000);
    int i;
    setup(&st, &cfg);
    gesture_key_event(&st, &down);
    for (i = 0; i <= 8; i++) {
        if (!i)
            track0(&st, &cfg, 0, 3000);
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 3000 + i * 10));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, 3000 + i * 10));
        syn(&st, &cfg, 3000 + i * 10);
    }
    track0(&st, &cfg, -1, 3200);
    syn(&st, &cfg, 3200);
    CHECK("guard: key held for 3 s (MSC_RAW only), a stroke does nothing", nall == 0 && st.keys_down == 1);
    gesture_key_event(&st, &up);
    CHECK("guard: MSC_RAW up releases the key", st.keys_down == 0 && st.last_key_ms == 5000);
    gesture_key_event(&st, &other);
    CHECK("guard: other EV_MSC events are not keys", st.keys_down == 0 && st.last_key_ms == 5000);
}

/* Guard active while slot 1 lands and lifts and slot 0 lifts; after the
 * guard a new one-finger vertical slide must scroll. */
static void test_guard_slot_changes_then_slide(void)
{
    gesture_state st; gesture_config cfg; int i;
    struct input_event key_down = MK(EV_KEY, KEY_A, 1, 0);
    struct input_event key_up = MK(EV_KEY, KEY_A, 0, 50);
    setup(&st, &cfg);
    gesture_key_event(&st, &key_down);
    gesture_key_event(&st, &key_up);             /* guard until 1050 ms */

    track0(&st, &cfg, 0, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 100));
    syn(&st, &cfg, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 110));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 1, 110));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 2000, 110));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 600, 110));
    syn(&st, &cfg, 110);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 120));
    syn(&st, &cfg, 120);
    track0(&st, &cfg, -1, 130);
    syn(&st, &cfg, 130);

    nall = 0;
    track0(&st, &cfg, 2, 1500);                  /* after the guard */
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 1500));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 1500));
    syn(&st, &cfg, 1500);
    for (i = 1; i <= 8; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, 1500 + i * 10));
        syn(&st, &cfg, 1500 + i * 10);
    }
    track0(&st, &cfg, -1, 1600);
    syn(&st, &cfg, 1600);
    CHECK("guard: slot change + lifts during guard, then slide scrolls",
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1 &&
          count_type(ACT_KEY) == 0 && count_type(ACT_BTN) == 0);
}

/* BTN_TOUCH before the positions, after them, or absent: same actions.
 * btn: 0 absent, 1 before the positions, 2 after them. */
static gesture_action rec[3][512];
static int nrec[3];

static void play_stroke(int btn)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    if (btn == 1)
        run(&st, &cfg, MK(EV_KEY, BTN_TOUCH, 1, 0));
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    if (btn == 2)
        run(&st, &cfg, MK(EV_KEY, BTN_TOUCH, 1, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 8; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
        syn(&st, &cfg, i * 10);
    }
    if (btn == 1)
        run(&st, &cfg, MK(EV_KEY, BTN_TOUCH, 0, 100));
    track0(&st, &cfg, -1, 100);
    if (btn == 2)
        run(&st, &cfg, MK(EV_KEY, BTN_TOUCH, 0, 100));
    syn(&st, &cfg, 100);
    memcpy(rec[btn], all, (size_t)nall * sizeof all[0]);
    nrec[btn] = nall;
}

static bool same_actions(int a, int b)
{
    int i;
    if (nrec[a] != nrec[b])
        return false;
    for (i = 0; i < nrec[a]; i++)
        if (rec[a][i].type != rec[b][i].type ||
            rec[a][i].code != rec[b][i].code ||
            rec[a][i].value != rec[b][i].value)
            return false;
    return true;
}

static void test_btn_touch_placement_ignored(void)
{
    play_stroke(0);
    play_stroke(1);
    play_stroke(2);
    CHECK("BTN_TOUCH before / after / absent: identical actions",
          same_actions(0, 1) && same_actions(0, 2));
    CHECK("BTN_TOUCH-free slide still scrolls", nrec[0] > 0);
}

/* --- mouse mode ----------------------------------------------------------- */

static void test_mouse_mode_motion_tap_scroll(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    cfg.mouse_gain = 1.0;                    /* exact units; the default is tested apart */

    /* one finger motion with gain 1.0, then a tap = left click */
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1620, 10));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 470, 10));
    syn(&st, &cfg, 10);
    track0(&st, &cfg, -1, 60);                   /* tap = left click */
    syn(&st, &cfg, 60);
    CHECK("mouse: one-finger motion + tap",
          count_act(ACT_REL, REL_X, 20) == 1 &&
          count_act(ACT_REL, REL_Y, 20) == 1 &&
          count_act(ACT_BTN, BTN_LEFT, 1) == 1 &&
          count_act(ACT_BTN, BTN_LEFT, 0) == 1);

    /* two-finger tap = right click */
    nall = 0;
    track0(&st, &cfg, 0, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 100));
    syn(&st, &cfg, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 1, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 100));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 100));
    syn(&st, &cfg, 100);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 150));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 150));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 150));
    syn(&st, &cfg, 150);
    CHECK("mouse: two-finger tap -> right click",
          count_act(ACT_BTN, BTN_RIGHT, 1) == 1 &&
          count_act(ACT_BTN, BTN_RIGHT, 0) == 1 &&
          count_act(ACT_BTN, BTN_LEFT, -1) == 0);

    /* two-finger slide = scroll */
    nall = 0;
    track0(&st, &cfg, 2, 200);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 3, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(&st, &cfg, 200);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 350, 210));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 210));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 350, 210));
    syn(&st, &cfg, 210);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 300));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 300));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 300));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 300));
    syn(&st, &cfg, 300);
    CHECK("mouse: two-finger slide -> scroll",
          count_act(ACT_REL, REL_WHEEL, 1) >= 1);
}

/* One frame with X and Y both changed: exactly one motion step. */
static void test_xy_in_one_frame_one_step(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    cfg.mouse_gain = 1.0;                    /* exact units; the default is tested apart */
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    nall = 0;
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1620, 10));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 470, 10));
    syn(&st, &cfg, 10);
    CHECK("mouse: X and Y in one frame -> one motion step",
          count_act(ACT_REL, REL_X, -1) == 1 &&
          count_act(ACT_REL, REL_X, 20) == 1 &&
          count_act(ACT_REL, REL_Y, -1) == 1 &&
          count_act(ACT_REL, REL_Y, 20) == 1);
}

static void test_mode_toggle_no_stuck_key(void)
{
    gesture_state st; gesture_config cfg; int i;
    int down_keys = 0, down_btns = 0;
    setup(&st, &cfg);
    cfg.mouse_gain = 1.0;                    /* exact units; the default is tested apart */
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 4; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
        syn(&st, &cfg, i * 10);
    }
    CHECK("phone: scroll before toggle", count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1);
    /* toggle mode in the middle of the touch; the finger lifts after */
    {
        int n = gesture_set_mode(&st, GM_MOUSE);
        for (i = 0; i < n; i++)
            all[nall++] = st.out[i];
    }
    CHECK("toggle mid-scroll: virtual fingers lifted",
          count_act(ACT_PAD_KEY, BTN_TOUCH, 0) == 1);
    track0(&st, &cfg, -1, 100);
    syn(&st, &cfg, 100);
    /* fresh stroke in mouse mode */
    track0(&st, &cfg, 0, 150);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 150));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 150));
    syn(&st, &cfg, 150);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1620, 160));
    syn(&st, &cfg, 160);
    track0(&st, &cfg, -1, 300);
    syn(&st, &cfg, 300);
    for (i = 0; i < nall; i++) {
        if (all[i].type == ACT_KEY && all[i].value == 1) down_keys++;
        if (all[i].type == ACT_KEY && all[i].value == 0) down_keys--;
        if (all[i].type == ACT_BTN && all[i].value == 1) down_btns++;
        if (all[i].type == ACT_BTN && all[i].value == 0) down_btns--;
    }
    CHECK("toggle mid-touch: no stuck key/button",
          down_keys == 0 && down_btns == 0 &&
          count_act(ACT_REL, REL_X, 20) == 1);
}

/* One clean tap at (x, y): down at ms, lifted dur ms later. */
static void tap_at(gesture_state *st, const gesture_config *cfg,
                   int32_t x, int32_t y, int ms, int dur)
{
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x, ms));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y, ms));
    track0(st, cfg, 0, ms);
    syn(st, cfg, ms);
    track0(st, cfg, -1, ms + dur);
    syn(st, cfg, ms + dur);
}

/* Zone is x 0.88..1.00, y 0.66..1.00 of the range: (3000, 800) is in. */
/* Clock tick with no touch (gesture_tick), its actions recorded like run(). */
static void tick_at(gesture_state *st, const gesture_config *cfg, int64_t now)
{
    int n = gesture_tick(st, cfg, now);
    int i;
    for (i = 0; i < n && nall < (int)(sizeof all / sizeof all[0]); i++)
        all[nall++] = st->out[i];
}

/* Default caret-taps 2: the zone double-tap waits one tap-gap-ms (300 ms
 * after the second tap ends at 280) for a third touch, then fires once. */
static void test_dtap_zone_command(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3000, 800, 200, 80);
    CHECK("phone: zone double-tap waits for the third-touch window",
          count_type(ACT_COMMAND) == 0);
    tick_at(&st, &cfg, 280 + 300 + 1);
    CHECK("phone: zone double-tap fires one ACT_COMMAND after tap-gap-ms",
          count_act(ACT_COMMAND, 1, -1) == 1 && count_type(ACT_KEY) == 0);
    tick_at(&st, &cfg, 2000);
    CHECK("phone: the bar toggle fires once, not again on later ticks",
          count_act(ACT_COMMAND, 1, -1) == 1);
    setup(&st, &cfg);
    cfg.caret_taps = 1;                          /* the old, immediate form */
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3000, 800, 200, 80);
    CHECK("phone: --caret-taps 1: zone double-tap fires at once",
          count_act(ACT_COMMAND, 1, -1) == 1 && count_type(ACT_KEY) == 0);
}

static void test_dtap_outside_zone(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 200, 80);
    tap_at(&st, &cfg, 3000, 800, 400, 80);      /* in-zone 1st, out 2nd */
    tap_at(&st, &cfg, 1600, 450, 600, 80);
    CHECK("phone: double-tap outside zone -> nothing",
          count_type(ACT_COMMAND) == 0);
}

/* In-zone double-tap then hold and slide: arrows, no command. */
static void test_dtap_zone_slide_arrows_only(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);        /* tap 1 */
    tap_at(&st, &cfg, 3000, 800, 200, 80);      /* tap 2, in zone */
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000, 400));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 800, 400));
    track0(&st, &cfg, 1, 400);                  /* third touch, held */
    syn(&st, &cfg, 400);
    for (i = 1; i <= 6; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 3000 - i * 100, 400 + i * 20));
        syn(&st, &cfg, 400 + i * 20);
    }
    track0(&st, &cfg, -1, 560);
    syn(&st, &cfg, 560);
    CHECK("phone: in-zone double-tap + held third touch -> arrows, no command",
          count_act(ACT_KEY, KEY_LEFT, 1) >= 1 && count_type(ACT_COMMAND) == 0);
}

static void test_dtap_zone_typing_guard(void)
{
    gesture_state st; gesture_config cfg;
    struct input_event key_down = MK(EV_KEY, KEY_A, 1, 0);
    struct input_event key_up = MK(EV_KEY, KEY_A, 0, 50);
    setup(&st, &cfg);
    gesture_key_event(&st, &key_down);
    gesture_key_event(&st, &key_up);
    tap_at(&st, &cfg, 3000, 800, 100, 60);
    tap_at(&st, &cfg, 3000, 800, 200, 60);
    CHECK("phone: in-zone double-tap during typing guard -> nothing",
          nall == 0);
}

static void test_dtap_zone_slow_second_tap(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3000, 800, 200, 250);     /* 250 ms > tap_max_ms */
    CHECK("phone: in-zone second tap too slow -> nothing",
          count_type(ACT_COMMAND) == 0);
}

/* Non-default feel options must change the behaviour.  The same vertical
 * slide with scroll_scale 0.06 (one tick per ~52 raw units) and 0.12
 * (one per ~104): the larger gain must give fewer wheel ticks. */
static void test_scroll_scale_option(void)
{
    gesture_state st; gesture_config cfg; int i;
    int def_ticks = 0, big_ticks = 0, k;

    for (k = 0; k < 2; k++) {                 /* mouse-mode wheel ticks */
        setup(&st, &cfg);
        if (k == 1)
            cfg.scroll_scale = 0.12;
        gesture_set_mode(&st, GM_MOUSE);
        track0(&st, &cfg, 0, 0);
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 1, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 2000, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
        syn(&st, &cfg, 0);
        for (i = 1; i <= 8; i++) {
            run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, i * 10));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, i * 10));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 60, i * 10));
            syn(&st, &cfg, i * 10);
        }
        if (k == 0)
            def_ticks = count_act(ACT_REL, REL_WHEEL, -1);
        else
            big_ticks = count_act(ACT_REL, REL_WHEEL, -1);
    }
    CHECK("mouse mode: --scroll-scale 0.12 changes the wheel amount",
          def_ticks > big_ticks && big_ticks >= 1);
}

/* A fast left swipe of ~0.22 of the width is not a delete at the default
 * swipe_min_x 0.45, but becomes one with --swipe-min-x 0.20. */
static void swipe_x(gesture_state *st, const gesture_config *cfg,
                    int x0, int step, int n);

/* Default swipe_min_x 0.05 = 161 units of 3232: a 705-unit fast swipe
 * deletes, a 120-unit one does not; 0.5 makes the 705 one too short. */
static void test_swipe_min_x_option(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    swipe_x(&st, &cfg, 3000, -47, 15);
    CHECK("swipe: default 0.05: a 705-unit fast left swipe deletes",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1);
    setup(&st, &cfg);
    swipe_x(&st, &cfg, 3000, -8, 15);
    CHECK("swipe: default 0.05: a 120-unit fast left swipe does not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
    setup(&st, &cfg);
    cfg.swipe_min_x = 0.5;
    swipe_x(&st, &cfg, 3000, -47, 15);
    CHECK("swipe: --swipe-min-x 0.5: the 705-unit swipe does not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
}

/* Fast horizontal swipe: x0 + i*step for i = 1..n, 10 ms apart. */
/* One finger sideways from time t0: n frames of 10 ms, step units each. */
static void swipe_x_at(gesture_state *st, const gesture_config *cfg, int t0,
                       int x0, int step, int n)
{
    int i;
    track0(st, cfg, 0, t0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x0, t0));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, t0));
    syn(st, cfg, t0);
    for (i = 1; i <= n; i++) {
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x0 + i * step, t0 + i * 10));
        syn(st, cfg, t0 + i * 10);
    }
    track0(st, cfg, -1, t0 + n * 10 + 10);
    syn(st, cfg, t0 + n * 10 + 10);
}

static void swipe_x(gesture_state *st, const gesture_config *cfg,
                    int x0, int step, int n)
{
    swipe_x_at(st, cfg, 0, x0, step, n);
}

static void test_right_swipe_undoes(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    swipe_x(&st, &cfg, 100, 200, 15);
    CHECK("phone: fast left-to-right swipe -> ctrl+z",
          count_act(ACT_KEY, KEY_LEFTCTRL, 1) == 1 &&
          count_act(ACT_KEY, KEY_Z, 1) == 1 &&
          count_act(ACT_KEY, KEY_Z, 0) == 1 &&
          count_act(ACT_KEY, KEY_LEFTCTRL, 0) == 1 &&
          count_act(ACT_KEY, KEY_BACKSPACE, -1) == 0 &&
          count_type(ACT_PAD_ABS) == 0);
    CHECK("trace: undo swipe record", ntr == 1 &&
          strstr(ltr.decision, "undo swipe") && ltr.dx == 3000 &&
          ltr.dur_ms == 160 && ltr.peak_v > 19.0 && ltr.why == NULL);
    setup(&st, &cfg);
    cfg.swipe_undo = 0;
    swipe_x(&st, &cfg, 100, 200, 15);
    CHECK("phone: --swipe-undo 0: no ctrl+z, the stroke scrolls",
          count_act(ACT_KEY, KEY_Z, -1) == 0 &&
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1);
    setup_loose(&st, &cfg);                   /* loose: this checks the swipe-min-x reason */
    swipe_x(&st, &cfg, 100, 8, 15);           /* 120 units: 0.037 of width, under the 0.05 default */
    CHECK("undo swipe too short: rejected with the reason",
          count_act(ACT_KEY, KEY_Z, -1) == 0 &&
          !strcmp(ltr.decision, "undo swipe rejected") &&
          ltr.why && strstr(ltr.why, "swipe-min-x"));
}

static void test_trace_records(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    CHECK("trace: tap record", ntr == 1 && !strcmp(ltr.decision, "tap") &&
          ltr.dur_ms == 80 && ltr.gap_ms == -1 && !ltr.zone && !ltr.guarded);
    tap_at(&st, &cfg, 1600, 450, 200, 80);
    CHECK("trace: second tap carries the gap to the first (120 ms)",
          ntr == 2 && ltr.gap_ms == 120);
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 400);
    CHECK("trace: long touch says too long for a tap",
          ltr.why && strstr(ltr.why, "tap-max-ms"));
    setup(&st, &cfg);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    track0(&st, &cfg, 0, 0);
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 480, 50));   /* 30 > 25 */
    syn(&st, &cfg, 50);
    track0(&st, &cfg, -1, 100);
    syn(&st, &cfg, 100);
    CHECK("trace: a 30-unit Y drift is a scroll, not a tap",
          !strcmp(ltr.decision, "scroll"));
    /* scroll_start (17 units of Y) is below tap_max_move (25): a drift in
     * between scrolls, and its lift must not count as the first tap of a
     * double-tap */
    setup(&st, &cfg);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    track0(&st, &cfg, 0, 0);
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 470, 50));   /* 20 */
    syn(&st, &cfg, 50);
    track0(&st, &cfg, -1, 100);
    syn(&st, &cfg, 100);
    CHECK("trace: scrolled contact is not a tap", !st.tap_pending);
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 600, 80);
    CHECK("trace: late second tap names tap-gap-ms",
          ltr.why && strstr(ltr.why, "tap-gap-ms") && ltr.gap_ms == 520);
    {
        struct input_event kd = MK(EV_KEY, KEY_A, 1, 0);
        setup(&st, &cfg);
        gesture_key_event(&st, &kd);
        tap_at(&st, &cfg, 1600, 450, 100, 80);
        CHECK("trace: contact during the typing guard is ignored with that reason",
              ltr.guarded && !strcmp(ltr.decision, "ignored") &&
              ltr.why && strstr(ltr.why, "typing guard"));
    }
}

static void test_caret_sideways_no_updown(void)
{
    gesture_state st; gesture_config cfg; int i;
    /* two taps, then the held third touch (caret-taps 2 default) */
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 100, 80);
    track0(&st, &cfg, 1, 200);                   /* hold and slide */
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(&st, &cfg, 200);
    for (i = 1; i <= 12; i++) {                  /* 1200 right, 180 down */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i * 100, 200 + i * 20));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 15, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    track0(&st, &cfg, -1, 460);                  /* lift: the trace record */
    syn(&st, &cfg, 460);
    /* one step = 0.012 * 3232 = 38 units on both axes: 1200/38 = 31 RIGHT,
     * 180/38 = 4 DOWN; the diagonal is not cut to one axis any more */
    CHECK("caret: diagonal slide: 31 RIGHT and 4 DOWN, no UP",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 31 &&
          count_act(ACT_KEY, KEY_DOWN, 1) == 4 &&
          count_act(ACT_KEY, KEY_UP, 1) == 0);
    CHECK("trace: caret line counts 35 arrows at step 38, taps 2",
          ltr.caret_steps == 35 && ltr.step_units == 38 &&
          ltr.taps == 2 && !strcmp(ltr.decision, "caret slide"));
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 100, 80);
    track0(&st, &cfg, 1, 200);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(&st, &cfg, 200);
    for (i = 1; i <= 8; i++) {                   /* 400 down, 10 sideways */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i, 200 + i * 20));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 50, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    CHECK("caret: vertical slide: DOWN steps only",
          count_act(ACT_KEY, KEY_DOWN, 1) >= 5 &&
          count_act(ACT_KEY, KEY_RIGHT, 1) == 0 &&
          count_act(ACT_KEY, KEY_LEFT, 1) == 0);
}

/* --caret-taps: the held touch enters caret mode only after that many taps. */
static void test_caret_taps(void)
{
    gesture_state st; gesture_config cfg;
    int i;

    setup(&st, &cfg);                       /* default caret-taps 2 */
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 100, 80);
    track0(&st, &cfg, 1, 200);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(&st, &cfg, 200);
    for (i = 1; i <= 8; i++) {              /* 400 right in 160 ms */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i * 50, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    track0(&st, &cfg, -1, 400);
    syn(&st, &cfg, 400);
    CHECK("caret-taps 2: tap, tap, hold + slide -> 10 RIGHT (400/38)",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 10 && ltr.taps == 2);

    setup(&st, &cfg);                       /* one tap, then hold: a scroll */
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    track0(&st, &cfg, 1, 200);
    for (i = 1; i <= 8; i++) {              /* 400 down in 160 ms */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + i * 50, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    track0(&st, &cfg, -1, 400);
    syn(&st, &cfg, 400);
    CHECK("caret-taps 2: tap, hold + slide -> no arrows, a scroll",
          count_type(ACT_KEY) == 0 && count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1 &&
          ltr.taps == 1);

    setup(&st, &cfg);
    cfg.caret_taps = 1;                     /* the old sequence */
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    track0(&st, &cfg, 1, 200);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(&st, &cfg, 200);
    for (i = 1; i <= 8; i++) {
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i * 50, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    track0(&st, &cfg, -1, 400);
    syn(&st, &cfg, 400);
    CHECK("caret-taps 1: tap, hold + slide -> 10 RIGHT (old behaviour)",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 10);
}

/* Diagonals, slow travel, wobble and the per-frame cap of the caret. */
static void caret_start(gesture_state *st, const gesture_config *cfg)
{
    tap_at(st, cfg, 1600, 450, 0, 80);
    tap_at(st, cfg, 1600, 450, 100, 80);
    track0(st, cfg, 1, 200);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 200));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 200));
    syn(st, cfg, 200);
}

static void test_caret_slow_and_wobble(void)
{
    gesture_state st; gesture_config cfg; int i;

    setup(&st, &cfg);
    caret_start(&st, &cfg);
    for (i = 1; i <= 500; i++) {            /* 1 unit per frame, 500 total */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i, 200 + i));
        syn(&st, &cfg, 200 + i);
    }
    CHECK("caret: slow 500 units in 1-unit frames -> 13 RIGHT, nothing lost",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 13);

    setup(&st, &cfg);
    caret_start(&st, &cfg);
    for (i = 1; i <= 40; i++) {             /* +-20 units: under one step */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + (i % 2 ? 20 : -20), 200 + i * 5));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 + (i % 2 ? -20 : 20), 200 + i * 5));
        syn(&st, &cfg, 200 + i * 5);
    }
    CHECK("caret: wobble of 20 units in both axes emits nothing",
          count_type(ACT_KEY) == 0);

    setup(&st, &cfg);
    caret_start(&st, &cfg);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 4600, 210));   /* 3000 in one frame */
    syn(&st, &cfg, 210);
    CHECK("caret: one 3000-unit frame emits 8 RIGHT presses, each released",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 8 &&
          count_act(ACT_KEY, KEY_RIGHT, 0) == 8);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 4600, 220));
    syn(&st, &cfg, 220);
    CHECK("caret: the rest of the jump follows on the next frame (16 total)",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 16);
}

/* Diagonal and vertical steps: one step per axis, proportional. */
static void test_caret_diagonal_both_axes(void)
{
    gesture_state st; gesture_config cfg; int i;

    setup(&st, &cfg);
    caret_start(&st, &cfg);
    for (i = 1; i <= 10; i++) {             /* 380 right, 190 up: 10 and 5 */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + i * 38, 200 + i * 20));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450 - i * 19, 200 + i * 20));
        syn(&st, &cfg, 200 + i * 20);
    }
    CHECK("caret: diagonal up-right: 10 RIGHT and 10 UP (Y 190 = 5 steps)",
          count_act(ACT_KEY, KEY_RIGHT, 1) == 10 &&
          count_act(ACT_KEY, KEY_UP, 1) == 5);
}

/* Replay of the owner's trace strokes: one contact per row, linear motion,
 * the stroke's dur and net travel.  guard rows get a key up 50 ms before the
 * contact at 100 ms (guard until 1050 ms).  want NULL: not asserted (caret
 * slides need the taps before them; the rest are listed in the report). */
struct trow { int x0, y0, dx, dy, dur, guard; const char *want; };
static const struct trow trace_rows[] = {
    { 2933, 724, 132, 167, 112, 0, "scroll" },
    { 1712,   0, -22,   0, 128, 0, "tap" },
    { 1635,   0,   0,   0,  43, 0, "tap" },
    { 3030, 906,   0,   0,  69, 0, "tap" },
    { 3232, 906,   0,   0,  95, 0, "tap" },
    { 3232, 906,   0,   0, 164, 0, "tap" },
    { 1429, 309, 568, 288, 1889, 1, NULL },      /* guard: unclear */
    { 3232, 473, -10, 135, 1071, 1, NULL },      /* guard: unclear */
    { 1786, 488, 305, 123, 2952, 1, NULL },      /* guard: unclear, v_peak 131 */
    { 2035, 536,   5, -13,  87, 0, "tap" },
    { 2067, 602, 657,  33, 1897, 0, NULL },      /* caret slide */
    { 3070, 569, -26,  47, 1680, 1, NULL },      /* guard: unclear */
    { 2957, 551,  10,  -8,  60, 0, "tap" },
    {  534, 452,  42,  12,  78, 0, "tap" },
    { 1765, 567,  -4, -10,  95, 0, "tap" },
    { 1778, 711, -14,-106, 975, 0, NULL },      /* caret slide */
    { 2175, 609,-223,   6, 234, 0, "delete-word swipe" },
    { 2020, 564,   0,   0,  79, 0, "tap" },
    { 1967, 642,-505, -69, 1550, 0, NULL },     /* caret slide */
    { 2146, 461, -11,  -3,  95, 0, "tap" },
    { 2107, 474,-1059, -6, 1227, 0, NULL },     /* caret slide */
    { 2110, 557,  -4, -10,  86, 0, "tap" },
    { 2086, 560,-1052, -3, 2229, 0, NULL },     /* caret slide */
    { 1454, 576,   0,   0,  78, 0, "tap" },
    { 1512, 582,  -2, -32, 252, 0, "scroll" },
    { 1770, 481,   0,   0, 104, 0, "tap" },
    { 1793, 497, -26, -25, 1122, 0, NULL },     /* caret slide */
    { 1751, 610,  -9, -11,  70, 0, "tap" },
    { 1707, 571,   0, -11,  78, 0, NULL },      /* second tap, caret chain */
    { 1679, 565, -15, -24,  87, 0, NULL },      /* second tap, caret chain */
    { 2064, 566,  -1, -14,  87, 0, "tap" },
    { 2074, 611,  -7, -35,  78, 0, NULL },      /* caret slide */
    { 2069, 562, -10, -23,  87, 0, NULL },      /* 23 units: scroll or tap? */
    { 2047, 584,  -7, -12,  95, 0, "tap" },
    { 1651, 262,  90, 537, 662, 0, "scroll" },
    { 1544, 534,  42,  48, 591, 0, "scroll" },
    { 1640, 217,  24, 550, 235, 0, "scroll" },
    { 1750, 352,  55,-131, 539, 0, "scroll" },
    { 1805, 182, -19, 542, 252, 0, "scroll" },
    { 1784, 199, -15, 495, 244, 0, "scroll" },
    { 1895, 356, -28, 476, 835, 0, "scroll" },
    { 1664,  27,   0,   0,  42, 0, "tap" },
    { 1762, 792, -90,-616, 426, 0, "scroll" },
    { 1506, 622, 234,-549, 243, 0, "scroll" },
    { 1586, 265, -96, 612, 313, 0, "scroll" },
};

static void feed_guard(gesture_state *st)
{
    struct input_event kd = MK(EV_KEY, KEY_A, 1, 0);
    struct input_event ku = MK(EV_KEY, KEY_A, 0, 50);
    gesture_key_event(st, &kd);
    gesture_key_event(st, &ku);
}

/* Caller sets up and feeds the guard keys; this replays one contact. */
static void replay_stroke(gesture_state *st, const gesture_config *cfg,
                          const struct trow *r)
{
    int t0 = r->guard ? 100 : 0, i, n = r->dur / 10;
    if (n < 2)
        n = 2;
    track0(st, cfg, 0, t0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, r->x0, t0));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, r->y0, t0));
    syn(st, cfg, t0);
    for (i = 1; i < n; i++) {
        int t = t0 + i * r->dur / n;
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, r->x0 + r->dx * i / n, t));
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, r->y0 + r->dy * i / n, t));
        syn(st, cfg, t);
    }
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, r->x0 + r->dx, t0 + r->dur));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, r->y0 + r->dy, t0 + r->dur));
    track0(st, cfg, -1, t0 + r->dur);
    syn(st, cfg, t0 + r->dur);
}

static void test_trace_table(void)
{
    gesture_state st; gesture_config cfg;
    size_t k;
    int asserted = 0, bad = 0;

    for (k = 0; k < sizeof trace_rows / sizeof trace_rows[0]; k++) {
        const struct trow *r = &trace_rows[k];
        if (!r->want)
            continue;
        asserted++;
        setup_loose(&st, &cfg);   /* the owner's strokes were tuned on loose values */
        if (r->guard)
            feed_guard(&st);
        replay_stroke(&st, &cfg, r);
        if (ntr != 1 || strncmp(ltr.decision, r->want, strlen(r->want))) {
            bad++;
            printf("  table row %zu (start %d,%d d=%d,%d dur %d): want %s, got %s\n",
                   k, r->x0, r->y0, r->dx, r->dy, r->dur, r->want,
                   ntr == 1 ? ltr.decision : "no trace");
        }
    }
    CHECK("trace table: every asserted owner stroke gets its decision",
          bad == 0 && asserted == 31);
}

/* Pad gain: the travel carried between frames, and the long-stroke range. */
static void test_pad_gain_carry_and_range(void)
{
    gesture_state st; gesture_config cfg; int i;

    setup(&st, &cfg);                       /* the pre-2026 default gain, under test */
    cfg.scroll_gain = 3.3;
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 520, 10));   /* scroll begins */
    syn(&st, &cfg, 10);
    for (i = 1; i <= 30; i++) {             /* 1 unit per frame */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 520 + i, 10 + i * 10));
        syn(&st, &cfg, 10 + i * 10);
    }
    CHECK("pad: 30 frames of 1 unit at gain 3.3 move the pad 99 (carry; 90 without)",
          PAD_H / 2 - st.pad_y >= 98 && PAD_H / 2 - st.pad_y <= 100);

    /* loose: its 350 ms swipe window, after which the stroke scrolls; under
     * bb10 the stroke scrolls from the start, so the pad position differs. */
    setup_loose(&st, &cfg);                 /* full-width slow stroke */
    cfg.scroll_gain = 3.3;                  /* the pre-2026 default, under test */
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 100, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 31; i++) {             /* 3100 units in 1550 ms: slow */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 100 + i * 100, i * 50));
        syn(&st, &cfg, i * 50);
    }
    CHECK("pad: a full-width horizontal stroke (3100 units) is not clamped at the pad edge",
          st.pad_x >= 8400 && st.pad_x <= 8420);
}

static void test_guard_late_start(void)
{
    gesture_state st; gesture_config cfg;

    /* A key up at 50 ms: the window ends at 1050.  A contact landing at
     * 100 and still moving after 1050 (2500 units over 1000 ms leaves 125
     * past the window) outlives it: it becomes a scroll. */
    setup(&st, &cfg);
    feed_guard(&st);
    replay_stroke(&st, &cfg, &(struct trow){ 1600, 450, 0, 2500, 1000, 1, NULL });
    CHECK("guard: a long stroke that starts in the window scrolls after it (guarded in trace)",
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 1 && ntr == 1 &&
          !strcmp(ltr.decision, "scroll") && ltr.guarded);

    /* 150 ms, lifted inside the window: stays ignored. */
    setup(&st, &cfg);
    feed_guard(&st);
    replay_stroke(&st, &cfg, &(struct trow){ 1600, 450, 0, 200, 150, 1, NULL });
    CHECK("guard: a short stroke inside the window stays ignored",
          nall == 0 && ntr == 1 && !strcmp(ltr.decision, "ignored"));

    /* A key held down the whole time: a long stroke stays ignored. */
    setup(&st, &cfg);
    { struct input_event kd = MK(EV_KEY, KEY_A, 1, 0); gesture_key_event(&st, &kd); }
    replay_stroke(&st, &cfg, &(struct trow){ 1600, 450, 0, 300, 600, 1, NULL });
    CHECK("guard: key physically held down: a long stroke is still ignored",
          count_act(ACT_PAD_KEY, BTN_TOUCH, 1) == 0);
}

/* --- presets and the BB10 rules (see SCROLL-DESIGN.md) -------------------- */

/* Loose preset: the values the owner's trace was tuned on. */
static void setup_loose(gesture_state *st, gesture_config *cfg)
{
    setup(st, cfg);
    gesture_feel_apply(cfg, "loose");
}

/* One finger from (x0,y0) at ms t0 to (x1,y1) at t0 + dur, a frame every
 * 10 ms, then lift. */
static void stroke_line(gesture_state *st, const gesture_config *cfg,
                        int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                        int t0, int dur)
{
    int k;
    track0(st, cfg, 0, t0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x0, t0));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y0, t0));
    syn(st, cfg, t0);
    for (k = 10; k < dur; k += 10) {
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x0 + (x1 - x0) * k / dur, t0 + k));
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y0 + (y1 - y0) * k / dur, t0 + k));
        syn(st, cfg, t0 + k);
    }
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x1, t0 + dur));   /* the end point */
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y1, t0 + dur));
    syn(st, cfg, t0 + dur);
    track0(st, cfg, -1, t0 + dur);
    syn(st, cfg, t0 + dur);
}

static int no_pad_events(void)
{
    return count_type(ACT_PAD_ABS) == 0 && count_type(ACT_PAD_KEY) == 0 &&
           count_type(ACT_PARK) == 0;
}

static void test_presets(void)
{
    gesture_config cfg;

    gesture_config_defaults(&cfg);
    CHECK("preset: default is bb10 (swipe time off, tap 249 ms, gap 250 ms)",
          cfg.swipe_max_ms == 0 && cfg.tap_max_ms == 249 && cfg.tap_gap_ms == 250);
    CHECK("preset: bb10 tap radius 96 and double-tap range 112 units of 3232",
          (int)(cfg.tap_max_move * 3232) == 96 && (int)(cfg.tap_near * 3232) == 112);
    CHECK("preset: bb10 swipe tiers 561 / 799 units, speeds 3.93 / 2.81, perpendicular 561",
          (int)(cfg.swipe_min_x * 3232) == 561 && (int)(cfg.swipe_max_y * 3232) == 561 &&
          (int)(cfg.swipe_long_x * 3232) == 799 &&
          cfg.swipe_speed == 3.93 && cfg.swipe_long_speed == 2.81);
    CHECK("preset: bb10 lockout 250 ms, key cancels the zone double tap",
          cfg.swipe_lockout_ms == 250 && cfg.key_cancels_tap == 1);
    CHECK("preset: options outside the presets keep their defaults",
          cfg.scroll_gain == 0.8 && cfg.mouse_gain == 0.6 && cfg.mode_tap == 1 &&
          cfg.caret_step == 0.012 && cfg.swipe_undo == 1 &&
          cfg.caret_taps == 2 && cfg.scroll_start == 0.02);

    gesture_feel_apply(&cfg, "loose");
    CHECK("preset: loose restores the trace-tuned values",
          cfg.swipe_min_x == 0.05 && cfg.swipe_max_ms == 350 &&
          cfg.tap_max_ms == 200 && cfg.tap_max_move == 0.03 &&
          cfg.tap_gap_ms == 300 && cfg.swipe_speed == 0 &&
          cfg.swipe_long_x == 0 && cfg.swipe_lockout_ms == 0 &&
          cfg.tap_near == 0 && cfg.key_cancels_tap == 0 &&
          cfg.swipe_max_y == 0 && cfg.swipe_start_speed == 0);
    CHECK("preset: unknown preset name is refused", gesture_feel_apply(&cfg, "nope") == 0);
    CHECK("preset: unknown option name is refused", gesture_option_set(&cfg, "nope", 1) == 0);
    gesture_option_set(&cfg, "tap-max-ms", 300);
    CHECK("preset: an explicit option set after the preset wins", cfg.tap_max_ms == 300);
    gesture_feel_apply(&cfg, "bb10");
    CHECK("preset: applied after an explicit option, the preset overwrites it (main applies it first)",
          cfg.tap_max_ms == 249);
}

static void test_bb10_swipe_vectors(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 120);   /* 600 units, 5.0 units/ms */
    CHECK("bb10: 600-unit swipe in 120 ms deletes a word",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1 &&
          count_act(ACT_KEY, KEY_LEFTCTRL, 1) == 1);
    CHECK("bb10: the 600-unit swipe emits no pad events", no_pad_events());
    CHECK("bb10: trace shows tier 1, straight line 600, average 5.0",
          ntr == 1 && strstr(ltr.decision, "tier 1") &&
          ltr.line > 599.9 && ltr.line < 600.1 &&
          ltr.line_v > 4.99 && ltr.line_v < 5.01);

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 600);   /* 600 units, 1.0 units/ms */
    CHECK("bb10: a 600-unit slide in 600 ms does not delete and scrolls",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0 && count_type(ACT_PAD_KEY) > 0);

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2300, 450, 0, 60);    /* 300 units, 5.0 units/ms */
    CHECK("bb10: a 300-unit flick in 60 ms does not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);

    setup_loose(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2300, 450, 0, 60);
    CHECK("loose: the same 300-unit flick in 60 ms deletes",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1);

}

static void test_bb10_boundaries(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2600, 450, 2039, 450, 0, 142);   /* 561 units, 3.95 */
    CHECK("bb10 boundary: 561 units at 3.95 units/ms deletes",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1);
    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2600, 450, 2039, 450, 0, 143);   /* 561 units, 3.92 */
    CHECK("bb10 boundary: 561 units at 3.92 units/ms does not delete (short tier speed)",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2600, 450, 2040, 450, 0, 100);   /* 560 units, 5.6 */
    CHECK("bb10 boundary: 560 units at 5.6 units/ms does not delete (one unit under 561)",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2800, 450, 2001, 450, 0, 284);   /* 799 units, 2.813 */
    CHECK("bb10 boundary: 799 units at 2.813 units/ms deletes (long tier)",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1);
    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2800, 450, 2001, 450, 0, 285);   /* 799 units, 2.803 */
    CHECK("bb10 boundary: 799 units at 2.803 units/ms does not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
    setup(&st, &cfg);
    cfg.swipe_start_speed = 0;   /* candidacy off: these tests check the lift rule alone */
    stroke_line(&st, &cfg, 2800, 450, 2002, 450, 0, 284);   /* 798 units, 2.810 */
    CHECK("bb10 boundary: 798 units (one under the long tier) does not delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0);
}

static void test_bb10_lockout(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 120);     /* lifts at 120 */
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 200, 120);   /* lift 320: 200 after */
    CHECK("bb10 lockout: a swipe 200 ms after the last swipe's lift is dropped",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1 &&
          strstr(ltr.decision, "dropped") != NULL);

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 120);     /* lifts at 120 */
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 250, 120);   /* lift 370: exactly 250 */
    CHECK("bb10 lockout: exactly 250 ms after the last lift is still dropped",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1);

    setup(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 120);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 251, 120);   /* lift 371: 251 after */
    CHECK("bb10 lockout: 251 ms after the last lift deletes",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 2);

    setup_loose(&st, &cfg);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 0, 120);
    stroke_line(&st, &cfg, 2600, 450, 2000, 450, 200, 120);
    CHECK("loose: no lockout, both swipes delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 2);
}

static void test_bb10_taps(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 249);
    CHECK("bb10 tap: 249 ms is a tap", !strcmp(ltr.decision, "tap"));
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 250);
    CHECK("bb10 tap: 250 ms is not a tap", strcmp(ltr.decision, "tap") != 0);

    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 330, 80);    /* 250 ms after the first lift */
    CHECK("bb10 tap gap: a second tap 250 ms after the first lift chains",
          ltr.why == NULL && ltr.gap_ms == 250);
    setup(&st, &cfg);
    tap_at(&st, &cfg, 1600, 450, 0, 80);
    tap_at(&st, &cfg, 1600, 450, 331, 80);    /* 251 ms */
    CHECK("bb10 tap gap: 251 ms does not chain",
          ltr.why && strstr(ltr.why, "tap-gap-ms"));

    /* Tap radius, in mouse mode where no scroll can take the tap away. */
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    stroke_line(&st, &cfg, 1600, 450, 1660, 520, 0, 100);    /* 60,70: 92 units */
    CHECK("bb10 tap radius: 92 units (60,70) clicks", count_act(ACT_BTN, BTN_LEFT, 1) == 1);
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    stroke_line(&st, &cfg, 1600, 450, 1670, 520, 0, 100);    /* 70,70: 99 units */
    CHECK("bb10 tap radius: 99 units (70,70) does not click", count_act(ACT_BTN, BTN_LEFT, 1) == 0);
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    stroke_line(&st, &cfg, 1600, 450, 1696, 450, 0, 100);    /* 96 units on X */
    CHECK("bb10 tap radius: exactly 96 units does not click", count_act(ACT_BTN, BTN_LEFT, 1) == 0);
}

static void test_bb10_zone_double_tap(void)
{
    gesture_state st; gesture_config cfg;

    setup(&st, &cfg);
    cfg.caret_taps = 1;
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3112, 800, 200, 80);    /* 112 units from the first start */
    CHECK("bb10 double tap: second tap 112 units away in the zone runs the bar command",
          count_act(ACT_COMMAND, 1, 1) == 1);

    setup(&st, &cfg);
    cfg.caret_taps = 1;
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3113, 800, 200, 80);    /* 113 units */
    CHECK("bb10 double tap: 113 units away does not",
          count_act(ACT_COMMAND, 1, 1) == 0);

    setup(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3000, 800, 200, 80);    /* zone double tap waits: toggle at 280 + 250 */
    { struct input_event kd = MK(EV_KEY, KEY_A, 1, 300); gesture_key_event(&st, &kd); }
    tick_at(&st, &cfg, 600);
    CHECK("bb10 key-cancels-tap: a key press after the double tap cancels its bar toggle",
          count_act(ACT_COMMAND, 1, 1) == 0);

    setup_loose(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    tap_at(&st, &cfg, 3000, 800, 200, 80);
    { struct input_event kd = MK(EV_KEY, KEY_A, 1, 300); gesture_key_event(&st, &kd); }
    tick_at(&st, &cfg, 600);
    CHECK("loose: the same key press does not cancel the toggle",
          count_act(ACT_COMMAND, 1, 1) == 1);
}

/* --- three-finger tap toggles the mode ------------------------------------- */

/* Three fingers down together (finger s at x + s*spread, y), all lifted
 * dur ms later. */
static void three_tap(gesture_state *st, const gesture_config *cfg,
                      int x, int y, int spread, int ms, int dur)
{
    int s;
    for (s = 0; s < 3; s++) {
        run(st, cfg, MK(EV_ABS, ABS_MT_SLOT, s, ms));
        run(st, cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, s, ms));
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x + s * spread, ms));
        run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y, ms));
    }
    run(st, cfg, MK(EV_ABS, ABS_MT_SLOT, 0, ms));
    syn(st, cfg, ms);
    for (s = 0; s < 3; s++) {
        run(st, cfg, MK(EV_ABS, ABS_MT_SLOT, s, ms + dur));
        run(st, cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, ms + dur));
    }
    run(st, cfg, MK(EV_ABS, ABS_MT_SLOT, 0, ms + dur));
    syn(st, cfg, ms + dur);
}

static void test_mode_tap(void)
{
    gesture_state st; gesture_config cfg;
    struct input_event kd;

    /* phone mode: one command, nothing else */
    setup(&st, &cfg);
    three_tap(&st, &cfg, 1600, 450, 30, 0, 80);
    CHECK("mode tap: phone: one ACT_COMMAND 2, no other action",
          count_act(ACT_COMMAND, 2, 1) == 1 && nall == 1);

    /* mouse mode: the same, with no click, motion, wheel or key */
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    three_tap(&st, &cfg, 1600, 450, 30, 0, 80);
    CHECK("mode tap: mouse: one ACT_COMMAND 2, no click/motion/scroll/key",
          count_act(ACT_COMMAND, 2, 1) == 1 && nall == 1 &&
          count_type(ACT_BTN) == 0 && count_type(ACT_REL) == 0 &&
          count_type(ACT_KEY) == 0 && no_pad_events());

    /* off with mode_tap 0: exactly as before, nothing at all */
    setup(&st, &cfg);
    cfg.mode_tap = 0;
    three_tap(&st, &cfg, 1600, 450, 30, 0, 80);
    CHECK("mode tap: --mode-tap 0: no toggle",
          nall == 0 && count_act(ACT_COMMAND, 2, 1) == 0);

    /* the typing guard suppresses it: a key lands during the contact */
    setup(&st, &cfg);
    kd = MK(EV_KEY, KEY_A, 1, 40);
    gesture_key_event(&st, &kd);
    three_tap(&st, &cfg, 1600, 450, 30, 0, 80);
    CHECK("mode tap: key event during the contact: no toggle",
          count_act(ACT_COMMAND, 2, 1) == 0);

    /* too long: no toggle */
    setup(&st, &cfg);
    three_tap(&st, &cfg, 1600, 450, 30, 0, 400);
    CHECK("mode tap: a slow three-finger contact does not toggle",
          count_act(ACT_COMMAND, 2, 1) == 0);

    /* a finger moved farther than the tap radius: no toggle */
    setup(&st, &cfg);
    {
        int s;
        for (s = 0; s < 3; s++) {
            run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, s, 0));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, s, 0));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + s * 30, 0));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
        }
        run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 0));
        syn(&st, &cfg, 0);
        run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 2, 10));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600 + 300, 10));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 10));
        syn(&st, &cfg, 10);
        for (s = 0; s < 3; s++) {
            run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, s, 80));
            run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 80));
        }
        run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 80));
        syn(&st, &cfg, 80);
    }
    CHECK("mode tap: a moved three-finger contact does not toggle",
          count_act(ACT_COMMAND, 2, 1) == 0);

    /* no tap chain: an in-zone tap, then the mode tap, then a second in-zone
     * tap must not arm the zone double-tap (the bar toggle never fires) */
    setup(&st, &cfg);
    tap_at(&st, &cfg, 3000, 800, 0, 80);
    three_tap(&st, &cfg, 1200, 450, 30, 120, 80);
    tap_at(&st, &cfg, 3000, 800, 400, 80);
    tick_at(&st, &cfg, 1200);
    CHECK("mode tap: the mode tap starts no tap chain",
          count_act(ACT_COMMAND, 2, 1) == 1 && count_type(ACT_COMMAND) == 1);

    /* the two-finger tap still right-clicks in mouse mode */
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 1, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 50));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 50));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 50));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, -1, 50));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 0, 50));
    syn(&st, &cfg, 50);
    CHECK("mode tap: two-finger tap in mouse mode still right-clicks",
          count_act(ACT_BTN, BTN_RIGHT, 1) == 1 &&
          count_act(ACT_COMMAND, 2, 1) == 0);
}

/* --- drag mode (the default scroll) --------------------------------------- */

/* Screen x of a surface x in setup()'s range 0..3232, natural or classic. */
static int32_t map_x(int32_t x, bool natural)
{
    int32_t m = x * DRAG_MAX / 3232;
    return natural ? m : DRAG_MAX - m;
}

/* Finger down at (x0, 450); the frame at ms 10 is at y1 and starts the
 * scroll (the first motion's sign decides the landing); a frame at y_end
 * at ms 20.  The finger stays down. */
static void drag_begin(gesture_state *st, const gesture_config *cfg,
                       int32_t x0, int32_t y1, int32_t y_end)
{
    track0(st, cfg, 0, 0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_X, x0, 0));
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(st, cfg, 0);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y1, 10));
    syn(st, cfg, 10);
    run(st, cfg, MK(EV_ABS, ABS_MT_POSITION_Y, y_end, 20));
    syn(st, cfg, 20);
}

/* First motion downward (450 -> 480). */
static void drag_begin_y(gesture_state *st, const gesture_config *cfg,
                         int32_t x0, int32_t y_end)
{
    drag_begin(st, cfg, x0, 480, y_end);
}

static void drag_lift_stroke(gesture_state *st, const gesture_config *cfg,
                             int ms)
{
    track0(st, cfg, -1, ms);
    syn(st, cfg, ms);
}

static void setup_drag(gesture_state *st, gesture_config *cfg)
{
    setup(st, cfg);
    cfg->scroll_mode = SCROLL_DRAG;
    cfg->scroll_gain = 1.0;                   /* exact units; the default is tested apart */
}

static void test_drag_land_downward(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    CHECK("drag: a downward vertical stroke lands at drag-x 720, drag-down-y 900 with BTN_TOUCH",
          count_act(ACT_TOUCH_KEY, BTN_TOUCH, 1) == 1 &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_X)].value == 720 &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 900);
    CHECK("drag: no park and no pad events in drag mode",
          no_pad_events() && count_act(ACT_PARK, 0, -1) == 0);
    CHECK("drag: the finger is down after the landing", st.drag_down);
    drag_lift_stroke(&st, &cfg, 30);
}

/* Delete and undo swipes edit text, so they count only while typing. */
static void test_swipe_needs_recent_typing(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    cfg.swipe_typing_ms = 10000;
    swipe_x(&st, &cfg, 3000, -47, 15);
    CHECK("swipe: no key event lately: a fast left stroke scrolls sideways, no delete",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 0 &&
          count_act(ACT_TOUCH_KEY, BTN_TOUCH, 1) == 1 &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 400);
    setup_drag(&st, &cfg);
    cfg.swipe_typing_ms = 10000;
    cfg.key_guard_ms = 300;   /* the swipe window is under test, not the guard */
    st.last_key_ms = -500;
    swipe_x(&st, &cfg, 3000, -47, 15);
    CHECK("swipe: a key event 0.5 s ago: the same stroke deletes a word, no touch",
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1 &&
          count_act(ACT_TOUCH_KEY, BTN_TOUCH, 1) == 0);
}

static void test_drag_land_upward(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin(&st, &cfg, 1600, 420, 600);    /* first motion 450 -> 420: upward */
    CHECK("drag: an upward vertical stroke lands at drag-x 720, drag-up-y 1250",
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_X)].value == 720 &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 1250);
    drag_lift_stroke(&st, &cfg, 30);
}

static void test_drag_lands_at_options(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    cfg.drag_x = 300;
    cfg.drag_down_y = 1000;
    drag_begin_y(&st, &cfg, 1600, 480);
    CHECK("drag: --drag-x and --drag-down-y set the downward landing point",
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_X)].value == 300 &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 1000);
    drag_lift_stroke(&st, &cfg, 30);
}

static void test_drag_follows_with_gain(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);       /* 120 units of travel after the start */
    CHECK("drag: natural, gain 1: the finger moves with the real finger (900 -> 1020)",
          st.drag_y == 1020 && st.drag_x == 720);
    drag_lift_stroke(&st, &cfg, 30);

    setup_drag(&st, &cfg);
    cfg.scroll_gain = 2.0;
    drag_begin_y(&st, &cfg, 1600, 600);
    CHECK("drag: scroll_gain 2 doubles the travel (900 -> 1140)", st.drag_y == 1140);
    drag_lift_stroke(&st, &cfg, 30);

    setup_drag(&st, &cfg);
    cfg.scroll_natural = 0;
    drag_begin_y(&st, &cfg, 1600, 600);
    CHECK("drag: classic moves the finger the other way (900 -> 780)", st.drag_y == 780);
    drag_lift_stroke(&st, &cfg, 30);
}

static void test_drag_clamps_to_screen(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    cfg.scroll_gain = 2.0;
    drag_begin_y(&st, &cfg, 1600, 900);       /* 900 + 840: past the bottom */
    CHECK("drag: clamped at DRAG_MAX; the last move sent is the clamped one",
          st.drag_y == DRAG_MAX &&
          all[nall - 1].code == ABS_Y && all[nall - 1].value == DRAG_MAX);
    drag_lift_stroke(&st, &cfg, 30);

    setup_drag(&st, &cfg);
    cfg.scroll_gain = 2.0;
    drag_begin(&st, &cfg, 1600, 420, -300);   /* up landing 1250, travel -720 * 2: past the top */
    CHECK("drag: clamped at 0 going up", st.drag_y == 0);
    drag_lift_stroke(&st, &cfg, 30);
}

static void test_drag_horizontal_landing_and_follow(void)
{
    gesture_state st; gesture_config cfg; int i;
    setup_drag(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1000, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    for (i = 1; i <= 10; i++) {               /* slow sideways slide, as the pad test */
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1000 + i * 20, i * 100));
        syn(&st, &cfg, i * 100);
    }
    CHECK("drag: horizontal lands at drag-h-y 400, x mapped from the scroll-start x (1080)",
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_X)].value == map_x(1080, true) &&
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 400);
    CHECK("drag: horizontal follows the real x (1200) with no gain, y stays at 400",
          st.drag_down && st.drag_x == map_x(1200, true) && st.drag_y == 400);
    drag_lift_stroke(&st, &cfg, 1100);
}

static void test_drag_horizontal_full_width(void)
{
    gesture_state st; gesture_config cfg; int k, i, bad;
    for (k = 0; k < 2; k++) {
        bool nat = k == 0;
        int32_t x;
        setup_drag(&st, &cfg);
        cfg.scroll_natural = nat;
        track0(&st, &cfg, 0, 0);
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 0, 0));
        run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
        syn(&st, &cfg, 0);
        bad = 0;
        for (i = 1; i <= 33; i++) {           /* 100 units per 100 ms, slow: not a swipe */
            x = i <= 32 ? i * 100 : 3232;     /* the last frame is the far edge */
            run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, x, i * 100));
            syn(&st, &cfg, i * 100);
            if (st.drag_x != map_x(x, nat))
                bad++;
        }
        if (nat)
            CHECK("drag: horizontal x maps 1:1 across the full width, 0 -> 1439, no clamp (natural)",
                  bad == 0 && st.drag_x == DRAG_MAX && st.drag_y == 400 && st.drag_down);
        else
            CHECK("drag: horizontal x mirrors about the centre in classic, 1439 -> 0 (no clamp)",
                  bad == 0 && st.drag_x == 0 && st.drag_y == 400 && st.drag_down);
        drag_lift_stroke(&st, &cfg, 3400);
    }
}

static void test_drag_lift_on_stroke_end(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    track0(&st, &cfg, -1, 30);
    syn(&st, &cfg, 30);
    CHECK("drag: lift at stroke end: BTN_TOUCH up, contact ended, last action",
          !st.drag_down && count_act(ACT_TOUCH_KEY, BTN_TOUCH, 0) == 1 &&
          all[nall - 2].code == ABS_MT_TRACKING_ID && all[nall - 2].value == -1 &&
          all[nall - 1].type == ACT_TOUCH_KEY && all[nall - 1].value == 0);
}

static void test_drag_lift_on_typing_guard(void)
{
    gesture_state st; gesture_config cfg;
    struct input_event key_down = MK(EV_KEY, KEY_A, 1, 25);
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    gesture_key_event(&st, &key_down);        /* a key goes down mid-scroll */
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 610, 30));
    syn(&st, &cfg, 30);
    CHECK("drag: typing guard lifts the finger",
          !st.drag_down && count_act(ACT_TOUCH_KEY, BTN_TOUCH, 0) == 1);
    nall = 0;
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 650, 70));
    syn(&st, &cfg, 70);
    CHECK("drag: nothing more while guarded", nall == 0);
}

static void test_drag_lift_on_second_finger(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_SLOT, 1, 30));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_TRACKING_ID, 1, 30));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 900, 30));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 900, 30));
    syn(&st, &cfg, 30);
    CHECK("drag: a second real finger lifts the virtual finger",
          !st.drag_down && count_act(ACT_TOUCH_KEY, BTN_TOUCH, 0) == 1);
}

static void test_drag_lift_on_mode_toggle(void)
{
    gesture_state st; gesture_config cfg; int n;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    n = gesture_set_mode(&st, GM_MOUSE);
    CHECK("drag: mode toggle returns the lift as the last action",
          n >= 1 && !st.drag_down && st.out[n - 1].type == ACT_TOUCH_KEY &&
          st.out[n - 1].code == BTN_TOUCH && st.out[n - 1].value == 0);
}

static void test_drag_new_stroke_from_fixed_point(void)
{
    gesture_state st; gesture_config cfg;
    setup_drag(&st, &cfg);
    drag_begin_y(&st, &cfg, 1600, 600);
    drag_lift_stroke(&st, &cfg, 30);
    nall = 0;
    drag_begin_y(&st, &cfg, 1600, 480);
    CHECK("drag: each scroll lands at the landing point again, not where the last ended",
          all[first_act(ACT_TOUCH_ABS, ABS_MT_POSITION_Y)].value == 900);
    drag_lift_stroke(&st, &cfg, 30);
}

/* --- tap-typing window (--tap-typing-ms) and the deferred park ------------- */

static void feed_key(gesture_state *st, int ms)
{
    struct input_event kd = MK(EV_KEY, KEY_A, 1, ms);
    struct input_event ku = MK(EV_KEY, KEY_A, 0, ms + 50);
    gesture_key_event(st, &kd);
    gesture_key_event(st, &ku);
}

/* A key at 0; a tap starting at 1500 ms is outside the key guard (1000)
 * but inside tap-typing-ms (2000): the click is dropped. */
static void test_tap_typing_drops_tap(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    feed_key(&st, 0);
    tap_at(&st, &cfg, 1600, 450, 1500, 80);
    CHECK("mouse: a tap starting 1.5 s after a key is dropped (tap-typing-ms)",
          nall == 0 && ntr == 1 && ltr.why &&
          !strcmp(ltr.why,
                  "tap or click within tap-typing-ms of the last key event"));
}

/* The same tap starting 2.5 s after the key: past tap-typing-ms, it clicks. */
static void test_tap_typing_expires(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    feed_key(&st, 0);
    tap_at(&st, &cfg, 1600, 450, 2500, 80);
    CHECK("mouse: a tap starting 2.5 s after a key clicks",
          count_act(ACT_BTN, BTN_LEFT, 1) == 1 &&
          count_act(ACT_BTN, BTN_LEFT, 0) == 1);
}

/* --tap-typing-ms 0 turns the window off: the tap at 1.5 s clicks again. */
static void test_tap_typing_off(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    gesture_set_mode(&st, GM_MOUSE);
    cfg.tap_typing_ms = 0;
    feed_key(&st, 0);
    tap_at(&st, &cfg, 1600, 450, 1500, 80);
    CHECK("mouse: --tap-typing-ms 0 restores the tap 1.5 s after a key",
          count_act(ACT_BTN, BTN_LEFT, 1) == 1);
}

/* --- scroll-typing window (--scroll-typing-ms) ----------------------------- */

/* A vertical scroll stroke starting 1.5 s after a key (key at 0, key up at
 * 50): inside the scroll window (2000), so no park and no pad event. */
static void test_scroll_typing_drops_scroll(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    cfg.scroll_typing_ms = 2000;
    feed_key(&st, 0);
    slide_down(&st, &cfg, 1500);
    CHECK("phone: a scroll stroke 1.5 s after a key emits no scroll and no park",
          nall == 0 && st.why &&
          !strcmp(st.why, "scroll stroke within scroll-typing-ms of the last key event"));
}

/* The same stroke starting 2.5 s after the key: past the window, it scrolls. */
static void test_scroll_typing_expires(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    cfg.scroll_typing_ms = 2000;
    feed_key(&st, 0);
    slide_down(&st, &cfg, 2500);
    CHECK("phone: a scroll stroke 2.5 s after a key scrolls (park, no wheel)",
          count_act(ACT_PARK, 0, -1) == 1 && count_type(ACT_REL) == 0);
}

/* --scroll-typing-ms 0 turns the window off: the stroke at 1.5 s scrolls. */
static void test_scroll_typing_off(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    cfg.scroll_typing_ms = 0;
    feed_key(&st, 0);
    slide_down(&st, &cfg, 1500);
    CHECK("phone: --scroll-typing-ms 0 restores the scroll 1.5 s after a key",
          count_act(ACT_PARK, 0, -1) == 1);
}

/* A fast left swipe 0.5 s after a key still deletes a word: the scroll
 * window does not touch swipes.  The key guard is shortened as in
 * test_swipe_needs_recent_typing, so the stroke is outside it. */
static void test_swipe_after_typing(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    cfg.scroll_typing_ms = 2000;
    cfg.swipe_typing_ms = 10000;
    cfg.key_guard_ms = 300;
    feed_key(&st, 0);
    swipe_x_at(&st, &cfg, 500, 3000, -47, 15);
    CHECK("swipe: a fast left stroke 0.5 s after a key still deletes a word",
          count_act(ACT_KEY, KEY_LEFTCTRL, 1) == 1 &&
          count_act(ACT_KEY, KEY_BACKSPACE, 1) == 1 &&
          count_type(ACT_PARK) == 0);
}

/* A stroke starting within the key guard that lifts inside it: nothing. */
static void test_stroke_in_key_guard(void)
{
    gesture_state st; gesture_config cfg;
    setup(&st, &cfg);
    feed_key(&st, 0);
    tap_at(&st, &cfg, 1600, 450, 800, 80);
    CHECK("phone: a stroke starting 800 ms after a key emits nothing",
          nall == 0);
}

/* The park waits for the first actual scroll step; a stroke that never
 * scrolls parks nothing. */
static void test_park_follows_scroll(void)
{
    gesture_state st; gesture_config cfg;
    int park = -1, move = -1, i;
    setup(&st, &cfg);
    cfg.scroll_gain = 1.0;
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 550, 10)); /* scroll begins */
    syn(&st, &cfg, 10);
    CHECK("pad: the land frame parks nothing", count_act(ACT_PARK, 0, -1) == 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 610, 20)); /* first step */
    syn(&st, &cfg, 20);
    for (i = 0; i < nall; i++) {
        if (all[i].type == ACT_PARK && park < 0)
            park = i;
        if (all[i].type == ACT_PAD_ABS && all[i].code == ABS_MT_POSITION_Y &&
            all[i].value != PAD_H / 2 && move < 0)
            move = i;
    }
    CHECK("pad: the park comes before the first scroll step",
          park >= 0 && move >= 0 && park < move);
    track0(&st, &cfg, -1, 30);
    syn(&st, &cfg, 30);
    CHECK("pad: a scrolling stroke parks exactly once",
          count_act(ACT_PARK, 0, -1) == 1);
    /* a stroke below the scroll-start threshold never parks */
    setup(&st, &cfg);
    track0(&st, &cfg, 0, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_X, 1600, 0));
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 450, 0));
    syn(&st, &cfg, 0);
    run(&st, &cfg, MK(EV_ABS, ABS_MT_POSITION_Y, 460, 10));  /* 10 units */
    syn(&st, &cfg, 10);
    track0(&st, &cfg, -1, 20);
    syn(&st, &cfg, 20);
    CHECK("pad: a stroke that does not scroll emits no park",
          nall == 0 && count_act(ACT_PARK, 0, -1) == 0);
}

int main(void)
{
    test_vertical_slide_scrolls();
    test_resting_finger_does_nothing();
    test_fast_left_swipe_deletes();
    test_slow_left_slide_not_delete();
    test_double_tap_slide_caret();
    test_typing_guard();
    test_typing_guard_raw();
    test_guard_slot_changes_then_slide();
    test_btn_touch_placement_ignored();
    test_mouse_mode_motion_tap_scroll();
    test_xy_in_one_frame_one_step();
    test_mode_toggle_no_stuck_key();
    test_dtap_zone_command();
    test_dtap_outside_zone();
    test_dtap_zone_slide_arrows_only();
    test_dtap_zone_typing_guard();
    test_dtap_zone_slow_second_tap();
    test_right_swipe_undoes();
    test_trace_records();
    test_caret_sideways_no_updown();
    test_pad_stream();
    test_pad_direction_and_gain();
    test_pad_horizontal();
    test_pad_guard_mid_stroke();
    test_pad_mode_switch_lifts();
    test_scroll_scale_option();
    test_swipe_min_x_option();
    test_caret_taps();
    test_caret_slow_and_wobble();
    test_caret_diagonal_both_axes();
    test_trace_table();
    test_pad_gain_carry_and_range();
    test_guard_late_start();
    test_presets();
    test_bb10_swipe_vectors();
    test_bb10_boundaries();
    test_bb10_lockout();
    test_bb10_taps();
    test_bb10_zone_double_tap();
    test_mode_tap();
    test_drag_land_downward();
    test_drag_land_upward();
    test_drag_lands_at_options();
    test_drag_follows_with_gain();
    test_drag_clamps_to_screen();
    test_drag_horizontal_landing_and_follow();
    test_drag_horizontal_full_width();
    test_drag_lift_on_stroke_end();
    test_drag_lift_on_typing_guard();
    test_drag_lift_on_second_finger();
    test_drag_lift_on_mode_toggle();
    test_drag_new_stroke_from_fixed_point();
    test_swipe_needs_recent_typing();
    test_tap_typing_drops_tap();
    test_tap_typing_expires();
    test_tap_typing_off();
    test_scroll_typing_drops_scroll();
    test_scroll_typing_expires();
    test_scroll_typing_off();
    test_swipe_after_typing();
    test_stroke_in_key_guard();
    test_park_follows_scroll();
    printf("%d passed / %d failed\n", n_pass, n_fail);
    return n_fail ? 1 : 0;
}
