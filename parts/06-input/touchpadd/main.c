/* SPDX-License-Identifier: GPL-3.0-or-later */
/* main.c -- thin I/O shell for passport-touchpadd.
 *
 * Reads the touch surface (evdev, grabbed) and the physical keyboard
 * (read-only, never grabbed), runs the pure gesture classifier, and
 * injects the resulting actions through uinput.
 * Exits cleanly on SIGINT/SIGTERM (grab released, uinput destroyed).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>
#include <unistd.h>
#include <libgen.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/input.h>
#include <linux/uinput.h>

#include "gesture.h"

static volatile sig_atomic_t g_toggle = 0;
static volatile sig_atomic_t g_stop = 0;

static void on_usr1(int sig) { (void)sig; g_toggle = 1; }
static void on_term(int sig) { (void)sig; g_stop = 1; }

static void die(const char *what)
{
    fprintf(stderr, "passport-touchpadd: %s: %s\n", what, strerror(errno));
    exit(1);
}

static void usage(const char *argv0)
{
    printf(
        "Usage: %s [options]\n"
        "Reads the Passport keyboard touch surface and re-emits BB10-style\n"
        "gestures (scroll, caret, delete-word) or mouse behaviour via uinput.\n"
        "  --touch PATH         evdev device of the touch surface\n"
        "  --touch-name SUB     find it by evdev name substring under /dev/input\n"
        "  --keys PATH          evdev device of the physical keyboard (typing guard)\n"
        "  --mode phone|mouse   starting mode (default phone; SIGUSR1 toggles)\n"
        "  --mode-tap 0|1       three-finger tap toggles phone/mouse mode (default 1)\n"
        "  --state-file PATH    mode state file (default /run/passport-touchpadd.mode)\n"
        "  --key-guard-ms N     ms after a key event with no gestures (default 1000)\n"
        "  --tap-typing-ms N    taps and clicks are dropped this long after a key event;\n"
        "                       0 = off (default 2000)\n"
        "  --scroll-typing-ms N scroll strokes are dropped this long after a key event\n"
        "                       (no scroll, no park; swipes still count); 0 = off (default 2000)\n"
        "  --scroll-start F     scroll start threshold, frac of range (default 0.02)\n"
        "  --scroll-scale F     frac of range per wheel tick (default 0.06)\n"
        "  --feel NAME          preset for every option below: bb10 (default, the\n"
        "                       phone's measured gesture rules) or loose (the earlier\n"
        "                       trace-tuned values); options given explicitly win\n"
        "  --swipe-max-ms N     max stroke ms of a swipe, 0 = none (default 0 in bb10, 350 loose)\n"
        "  --swipe-min-x F      short-tier swipe distance, frac of X width (default 0.1735768 =\n"
        "                       561 units in bb10; 0.05 loose)\n"
        "  --swipe-max-y F      max sideways part of a swipe, frac of X; 0 = none (default 0.1735768\n"
        "                       in bb10, 0 loose)\n"
        "  --swipe-speed U      average speed of a short-tier swipe, units/ms (default 3.93 bb10, 0 loose)\n"
        "  --swipe-long-x F     long-tier swipe distance, frac of X; 0 = off (default 0.2472154 =\n"
        "                       799 units in bb10, 0 loose)\n"
        "  --swipe-long-speed U average speed of a long-tier swipe, units/ms (default 2.81 bb10, 0 loose)\n"
        "  --swipe-start-speed U peak speed that makes a stroke a swipe candidate; 0 = off\n"
        "                       (default 2.81 bb10, 0 loose)\n"
        "  --swipe-lockout-ms N a swipe this soon after the last swipe is dropped (default 250 bb10, 0 loose)\n"
        "  --key-cancels-tap 0|1 a key event cancels a pending zone double tap before its\n"
        "                       bar toggle (default 1 bb10, 0 loose)\n"
        "  --caret-step F       frac of the X range per arrow-key step, same on X and Y\n                       (default 0.012)\n"
        "  --caret-taps N       taps before a held touch that enters caret mode\n"
        "                       (default 2; 1 = one tap then hold)\n"
        "  --tap-max-ms N       max stroke ms of a tap (default 249 bb10 = under 250; 200 loose)\n"
        "  --tap-max-move F     tap radius, frac of X, same on both axes (default 0.029703 =\n"
        "                       96 units in bb10; 0.03 loose)\n"
        "  --tap-gap-ms N       max gap ms between the taps of a double (default 250 bb10, 300 loose)\n"
        "  --tap-near F         zone double tap: second tap within this of the first's start,\n"
        "                       frac of X (default 0.0346535 = 112 units bb10; 0 = any loose)\n"
        "  --horiz-bias F       sideways test: adx > F * ady (default 1.5)\n"
        "  --park-idle-ms N     ms idle before a wheel batch re-parks the pointer\n"
        "                       (default 400)\n"
        "  --scroll-at FX,FY    pointer parking spot before wheel scrolling, fractions\n"
        "                       0..1 of the screen (default 0.5,0.45)\n"
        "  --swipe-undo 0|1     fast left-to-right swipe = Ctrl+Z (default 1)\n"
        , argv0);
    printf(
        "  --trace              one stderr line per finished contact: the numbers the\n"
        "                       classifier used and what it decided, with the reason a\n"
        "                       gesture was rejected\n"
        "  --gain F             mouse-mode motion gain (default 0.6)\n"
        "  --scroll-direction natural|classic   natural (default): content follows the\n"
        "                       finger; classic: the other way round\n"
        "  --scroll-mode drag|pad  drag (default): one virtual finger on a virtual\n"
        "                       touchscreen, dragged by the scroll; pad: two fingers\n"
        "                       on the virtual touchpad, after parking the pointer\n"
        "  --drag-x N           drag, vertical stroke: landing x (default 720)\n"
        "  --drag-up-y N        drag, vertical stroke whose first motion is up:\n"
        "                       landing y (default 1250)\n"
        "  --drag-down-y N      drag, vertical stroke whose first motion is down:\n"
        "                       landing y (default 900)\n"
        "  --drag-h-y N         drag, horizontal stroke: landing y; x follows the\n"
        "                       finger across the screen (default 400)\n"
        "  --scroll-reverse     legacy alias of --scroll-direction natural (kept so old\n"
        "                       config files still work)\n"
        "  --scroll-gain F      phone scroll: virtual-finger travel per surface unit\n"
        "                       (default 0.8 screen units per surface unit: a full-height stroke moves just under half the screen)\n"
        "  --dtap-zone X0,X1,Y0,Y1  double-tap zone that runs --bar-cmd, fractions\n"
        "                       of the surface (default 0.88,1,0.66,1 = over Enter)\n"
        "  --bar-cmd PATH       run on a zone double-tap (default\n"
        "                       /usr/local/bin/passport-bar-toggle; \"\" = off)\n"
        );
}

/* --- device discovery --------------------------------------------------- */

static bool has_abs_mt(int fd)
{
    uint8_t bits[(ABS_MAX + 7) / 8];
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof bits), bits) < 0)
        return false;
    return (bits[ABS_MT_POSITION_X / 8] >> (ABS_MT_POSITION_X % 8)) & 1;
}

/* substr == NULL: first device with ABS_MT_POSITION_X; else name match. */
static char *find_device(const char *substr)
{
    DIR *d = opendir("/dev/input");
    struct dirent *de;
    static char path[4096];

    if (!d)
        return NULL;
    while ((de = readdir(d))) {
        int fd;
        char name[256] = "";
        if (strncmp(de->d_name, "event", 5) != 0)
            continue;
        snprintf(path, sizeof path, "/dev/input/%s", de->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0)
            continue;
        if (substr) {
            (void)ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
            if (strstr(name, substr)) {
                close(fd);
                closedir(d);
                return strdup(path);
            }
        } else if (has_abs_mt(fd)) {
            close(fd);
            closedir(d);
            return strdup(path);
        }
        close(fd);
    }
    closedir(d);
    return NULL;
}

/* --- uinput -------------------------------------------------------------- */

static void emit(int fd, int type, int code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.code = (uint16_t)code;
    ev.value = value;
    if (write(fd, &ev, sizeof ev) != (ssize_t)sizeof ev)
        fprintf(stderr, "passport-touchpadd: uinput write failed\n");
}

static int setup_uinput(void)
{
    static const uint16_t keys[] = {
        KEY_LEFTCTRL, KEY_BACKSPACE,
        KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    };
    static const uint16_t rels[] = {
        REL_X, REL_Y, REL_WHEEL, REL_WHEEL_HI_RES,
        REL_HWHEEL, REL_HWHEEL_HI_RES,
    };
    struct uinput_setup us;
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    size_t i;

    if (fd < 0)
        die("open /dev/uinput");
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_REL) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0)
        die("UI_SET_EVBIT");
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (ioctl(fd, UI_SET_KEYBIT, keys[i]) < 0)
            die("UI_SET_KEYBIT");
    if (ioctl(fd, UI_SET_KEYBIT, BTN_LEFT) < 0 ||
        ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT) < 0)
        die("UI_SET_KEYBIT");
    for (i = 0; i < sizeof rels / sizeof rels[0]; i++)
        if (ioctl(fd, UI_SET_RELBIT, rels[i]) < 0)
            die("UI_SET_RELBIT");
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    /* Not 0001:0001: keyd's [ids] on the phone grabs that id (the keypad), and it
       would swallow this device too. */
    us.id.vendor = 0x7070;
    us.id.product = 0x0001;
    us.id.version = 1;
    strncpy(us.name, "passport-touchpadd", UINPUT_MAX_NAME_SIZE - 1);
    /* Without UI_DEV_SETUP the struct above is never handed to the kernel and
       UI_DEV_CREATE refuses a nameless device. */
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0)
        die("UI_DEV_SETUP");
    if (ioctl(fd, UI_DEV_CREATE) < 0)
        die("UI_DEV_CREATE");
    return fd;
}

/* Parking spot range for the absolute device: the full 0..32767 range that
   the real device declares. */
#define ABS_PLACE_MAX 32767

/* Second device, an absolute pointer. Wheel events scroll the window under
   the pointer, and the pointer sat over the top bar, so before scrolling we
   park it on the content. A relative pointer cannot do this: pointer
   acceleration overshoots the spot. Capabilities copy the tested device. */
static int setup_uinput_abs(void)
{
    static const uint16_t keys[] = { BTN_LEFT, BTN_RIGHT };
    static const uint16_t rels[] = { REL_WHEEL, REL_WHEEL_HI_RES };
    static const uint16_t abss[] = { ABS_X, ABS_Y };
    struct uinput_setup us;
    struct uinput_abs_setup as;
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    size_t i;

    if (fd < 0)
        die("open /dev/uinput");
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_REL) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0)
        die("UI_SET_EVBIT abs");
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (ioctl(fd, UI_SET_KEYBIT, keys[i]) < 0)
            die("UI_SET_KEYBIT abs");
    for (i = 0; i < sizeof rels / sizeof rels[0]; i++)
        if (ioctl(fd, UI_SET_RELBIT, rels[i]) < 0)
            die("UI_SET_RELBIT abs");
    for (i = 0; i < sizeof abss / sizeof abss[0]; i++) {
        memset(&as, 0, sizeof as);
        as.code = abss[i];
        as.absinfo.minimum = 0;
        as.absinfo.maximum = ABS_PLACE_MAX;
        if (ioctl(fd, UI_SET_ABSBIT, abss[i]) < 0 ||
            ioctl(fd, UI_ABS_SETUP, &as) < 0)
            die("UI_ABS_SETUP");
    }
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    /* Same reason as setup_uinput: keyd grabs 0001:0001 on the phone. */
    us.id.vendor = 0x7070;
    us.id.product = 0x0002;
    us.id.version = 1;
    strncpy(us.name, "passport-touchpadd-abs", UINPUT_MAX_NAME_SIZE - 1);
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0)
        die("UI_DEV_SETUP abs");
    if (ioctl(fd, UI_DEV_CREATE) < 0)
        die("UI_DEV_CREATE abs");
    return fd;
}

/* Virtual devices are declared by capability tables (abs_cap, keys, props);
   setup_virtual() builds any of them.  Vendor 0x7070, not 0001:0001: see
   setup_uinput. */
typedef struct { uint16_t code; int32_t min, max, res; } abs_cap;

static int setup_virtual(const char *name, uint16_t product, int prop,
                         const uint16_t *keys, size_t nkeys,
                         const abs_cap *abss, size_t nabss)
{
    struct uinput_setup us;
    struct uinput_abs_setup as;
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    size_t i;

    if (fd < 0)
        die("open /dev/uinput");
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
        ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 ||
        ioctl(fd, UI_SET_PROPBIT, prop) < 0)
        die("UI_SET_EVBIT virtual");
    for (i = 0; i < nkeys; i++)
        if (ioctl(fd, UI_SET_KEYBIT, keys[i]) < 0)
            die("UI_SET_KEYBIT virtual");
    for (i = 0; i < nabss; i++) {
        memset(&as, 0, sizeof as);
        as.code = abss[i].code;
        as.absinfo.minimum = abss[i].min;
        as.absinfo.maximum = abss[i].max;
        as.absinfo.resolution = abss[i].res;
        if (ioctl(fd, UI_SET_ABSBIT, as.code) < 0 ||
            ioctl(fd, UI_ABS_SETUP, &as) < 0)
            die("UI_ABS_SETUP virtual");
    }
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    us.id.vendor = 0x7070;
    us.id.product = product;
    us.id.version = 1;
    strncpy(us.name, name, UINPUT_MAX_NAME_SIZE - 1);
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0)
        die("UI_DEV_SETUP virtual");
    if (ioctl(fd, UI_DEV_CREATE) < 0)
        die("UI_DEV_CREATE virtual");
    return fd;
}

/* Third device: the virtual touchpad that carries pad-mode scrolling.
   Declarative: the capability tables below are all there is to it. */
static const uint16_t pad_keys[] = { BTN_LEFT, BTN_TOUCH, BTN_TOOL_FINGER,
                                     BTN_TOOL_DOUBLETAP };
static const abs_cap pad_abss[] = {
    { ABS_X,                0, PAD_W, PAD_RES },
    { ABS_Y,                0, PAD_H, PAD_RES },
    { ABS_MT_SLOT,          0, 1,     0 },
    { ABS_MT_TRACKING_ID,   0, PAD_ID_MAX, 0 },
    { ABS_MT_POSITION_X,    0, PAD_W, PAD_RES },
    { ABS_MT_POSITION_Y,    0, PAD_H, PAD_RES },
};

static int setup_uinput_pad(void)
{
    return setup_virtual("passport-touchpadd-pad", 0x0003, INPUT_PROP_POINTER,
                         pad_keys, sizeof pad_keys / sizeof pad_keys[0],
                         pad_abss, sizeof pad_abss / sizeof pad_abss[0]);
}

/* Fourth device: the virtual touchscreen that carries drag-mode scrolling:
   one finger on a DRAG_MAX + 1 square screen. */
static const uint16_t touch_keys[] = { BTN_TOUCH };
static const abs_cap touch_abss[] = {
    { ABS_X,                0, DRAG_MAX, 0 },
    { ABS_Y,                0, DRAG_MAX, 0 },
    { ABS_MT_SLOT,          0, 1,        0 },
    { ABS_MT_TRACKING_ID,   0, PAD_ID_MAX, 0 },
    { ABS_MT_POSITION_X,    0, DRAG_MAX, 0 },
    { ABS_MT_POSITION_Y,    0, DRAG_MAX, 0 },
};

static int setup_uinput_touch(void)
{
    return setup_virtual("passport-touchpadd-touch", 0x0004, INPUT_PROP_DIRECT,
                         touch_keys, sizeof touch_keys / sizeof touch_keys[0],
                         touch_abss, sizeof touch_abss / sizeof touch_abss[0]);
}

/* --- event pump ---------------------------------------------------------- */

/* Output side: the relative device for keys, wheel and pointer moves, and the
   absolute device used only to park the pointer before a scroll. */
typedef struct {
    int ufd;
    int abs_fd;
    int pad_fd;               /* virtual touchpad (pad-mode scrolling) */
    int touch_fd;             /* virtual touchscreen (drag-mode scrolling) */
    int32_t park_x, park_y;   /* parking spot, ABS_PLACE_MAX units */
    int64_t last_wheel_ms;    /* CLOCK_MONOTONIC time of the last wheel batch */
    const char *bar_cmd;      /* run on ACT_COMMAND 1 (zone double-tap); NULL = off */
    int wheel_sign;           /* mouse-mode wheel: -1 natural, +1 classic */
    const char *state_file;   /* mode state file, for the mode toggle */
} output;

/* "Never" as a time far in the past; now - NEVER_MS still fits in int64. */
#define NEVER_MS (-(INT64_C(1) << 60))

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool is_wheel_code(int code)
{
    return code == REL_WHEEL || code == REL_WHEEL_HI_RES ||
           code == REL_HWHEEL || code == REL_HWHEEL_HI_RES;
}

static bool is_pad(int type)
{
    return type == ACT_PAD_ABS || type == ACT_PAD_KEY;
}

static bool is_touch(int type)
{
    return type == ACT_TOUCH_ABS || type == ACT_TOUCH_KEY;
}

/* Scroll traffic = wheel ticks, a park request, or virtual-touchpad events. */
static bool any_scroll(const gesture_state *st)
{
    int i;
    for (i = 0; i < st->nout; i++)
        if ((st->out[i].type == ACT_REL && is_wheel_code(st->out[i].code)) ||
            st->out[i].type == ACT_PARK || is_pad(st->out[i].type))
            return true;
    return false;
}

static bool any_wheel(const gesture_state *st)
{
    int i;
    for (i = 0; i < st->nout; i++)
        if (st->out[i].type == ACT_REL && is_wheel_code(st->out[i].code))
            return true;
    return false;
}

static bool any_park(const gesture_state *st)
{
    int i;
    for (i = 0; i < st->nout; i++)
        if (st->out[i].type == ACT_PARK)
            return true;
    return false;
}

static bool any_pad(const gesture_state *st)
{
    int i;
    for (i = 0; i < st->nout; i++)
        if (is_pad(st->out[i].type))
            return true;
    return false;
}

static bool any_touch(const gesture_state *st)
{
    int i;
    for (i = 0; i < st->nout; i++)
        if (is_touch(st->out[i].type))
            return true;
    return false;
}

/* Park only for a wheel batch after a pause (cfg->park_idle_ms): during a
   continuous scroll the pointer is already parked, so parking again would
   only add events. */
static bool needs_placement(bool has_wheel, int64_t now, int64_t last_wheel,
                            int64_t idle_ms)
{
    return has_wheel && now - last_wheel > idle_ms;
}

static void place_pointer(const output *o)
{
    emit(o->abs_fd, EV_ABS, ABS_X, o->park_x);
    emit(o->abs_fd, EV_ABS, ABS_Y, o->park_y);
    emit(o->abs_fd, EV_SYN, SYN_REPORT, 0);
}

/* "FX,FY" with both fractions in 0..1. The negated test rejects NaN too. */
static bool parse_scroll_at(const char *s, double *fx, double *fy)
{
    char *end;
    double x = strtod(s, &end), y;
    if (end == s || *end != ',')
        return false;
    s = end + 1;
    y = strtod(s, &end);
    if (end == s || *end != '\0')
        return false;
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1))
        return false;
    *fx = x;
    *fy = y;
    return true;
}

/* ACT_COMMAND 1 = the in-zone double-tap over Enter: show/hide the key bar.
   The command runs detached; SIGCHLD is ignored, so no zombies. */
static void run_command(const output *o, int code)
{
    if (code != 1 || !o->bar_cmd || !*o->bar_cmd)
        return;
    if (fork() == 0) {
        execl(o->bar_cmd, o->bar_cmd, (char *)NULL);
        _exit(127);
    }
}

/* The one mode toggle: SIGUSR1 and the three-finger tap (ACT_COMMAND 2). */
static void toggle_mode(gesture_state *st, const char *state_file);

static void apply_actions(output *o, gesture_state *st,
                          const gesture_config *cfg)
{
    bool wheel = any_wheel(st), pad = any_pad(st), touch = any_touch(st),
         scroll = any_scroll(st);
    int64_t now = scroll ? now_ms() : 0;
    int i;

    /* A wheel batch, or the landing of the virtual fingers, after a pause. */
    if (needs_placement(wheel || any_park(st), now, o->last_wheel_ms,
                        cfg->park_idle_ms))
        place_pointer(o);
    if (scroll)
        o->last_wheel_ms = now;
    /* Wheel events go out on the abs device, the one that parked the pointer:
       one device's events reach the compositor in the order written, so the
       park lands before the wheel. Across two devices the order is not
       guaranteed (the compositor reads each device separately). Verified with exactly this
       sequence: park, then wheel, from one device. */
    for (i = 0; i < st->nout; i++) {
        const gesture_action *a = &st->out[i];
        if (a->type == ACT_COMMAND) {   /* not an input event: run the command */
            if (a->code == 2) {        /* three-finger tap: the mode toggle; the
                                          loop then applies the lift actions */
                toggle_mode(st, o->state_file);
                continue;
            }
            run_command(o, a->code);
            continue;
        }
        if (a->type == ACT_PARK)        /* handled above */
            continue;
        if (is_pad(a->type)) {
            emit(o->pad_fd, a->type == ACT_PAD_ABS ? EV_ABS : EV_KEY,
                 a->code, a->value);
            continue;
        }
        if (is_touch(a->type)) {
            emit(o->touch_fd, a->type == ACT_TOUCH_ABS ? EV_ABS : EV_KEY,
                 a->code, a->value);
            continue;
        }
        bool w = a->type == ACT_REL && is_wheel_code(a->code);
        emit(w ? o->abs_fd : o->ufd, a->type == ACT_REL ? EV_REL : EV_KEY, a->code,
             w ? a->value * o->wheel_sign : a->value);
    }
    if (wheel)
        emit(o->abs_fd, EV_SYN, SYN_REPORT, 0);
    if (pad)
        emit(o->pad_fd, EV_SYN, SYN_REPORT, 0);
    if (touch)
        emit(o->touch_fd, EV_SYN, SYN_REPORT, 0);
    if (st->nout > 0)   /* an empty frame here (wheel-only batch) is harmless */
        emit(o->ufd, EV_SYN, SYN_REPORT, 0);
}

/* --trace: one line per finished contact (record built by gesture.c). */
static void print_trace(const gesture_trace *t)
{
    char tail[64] = "";   /* caret contacts: arrows emitted and step size */

    if (strstr(t->decision, "caret"))
        snprintf(tail, sizeof tail, " arrows=%d step=%d",
                 t->caret_steps, t->step_units);
    fprintf(stderr, "trace: dur=%lldms start=(%d,%d) d=(%d,%d) path=%.0f "
            "line=%.0f v_line=%.2f v_peak=%.2f v_mean=%.2f u/ms zone=%d "
            "gap=%lldms guard=%d taps=%d -> %s%s%s%s\n",
            (long long)t->dur_ms, t->x0, t->y0, t->dx, t->dy, t->path,
            t->line, t->line_v,
            t->peak_v, t->mean_v, t->zone, (long long)t->gap_ms,
            t->guarded, t->taps, t->decision, tail, t->why ? ": " : "",
            t->why ? t->why : "");
}

static bool g_trace;

static void pump(int fd, gesture_state *st, const gesture_config *cfg,
                 output *o, bool touch)
{
    for (;;) {
        struct input_event ev;
        ssize_t r = read(fd, &ev, sizeof ev);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return;              /* EAGAIN: drained */
        }
        if (r != (ssize_t)sizeof ev)
            return;
        if (touch) {
            (void)gesture_touch_event(st, cfg, &ev);
            apply_actions(o, st, cfg);
            if (g_trace && st->trace_ready)
                print_trace(&st->trace);
        } else {
            gesture_key_event(st, &ev);
        }
    }
}

/* --- mode state file ----------------------------------------------------- */

static void write_mode(const char *path, gesture_mode m)
{
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "passport-touchpadd: cannot write %s: %s\n",
                path, strerror(errno));
        return;
    }
    fputs(m == GM_MOUSE ? "mouse\n" : "phone\n", f);
    fclose(f);
}

/* The one mode toggle, for SIGUSR1 and for the three-finger tap
 * (ACT_COMMAND 2): flip the mode and drop any in-flight stroke;
 * gesture_set_mode leaves the lift actions in st->out for the caller to
 * apply. */
static void toggle_mode(gesture_state *st, const char *state_file)
{
    gesture_mode m = st->mode == GM_PHONE ? GM_MOUSE : GM_PHONE;
    (void)gesture_set_mode(st, m);
    write_mode(state_file, m);
}

/* --- main ----------------------------------------------------------------- */

int main(int argc, char **argv)
{
    gesture_config cfg;
    gesture_state st;
    const char *touch_path = NULL, *touch_name = NULL, *keys_path = NULL;
    const char *state_file = "/run/passport-touchpadd.mode";
    gesture_mode mode = GM_PHONE;
    int i, tfd, kfd = -1, ufd;
    struct sigaction sa;
    struct input_absinfo ai;
    double scroll_fx = 0.5, scroll_fy = 0.45;
    const char *bar_cmd = "/usr/local/bin/passport-bar-toggle";
    double zone[4] = { -1, -1, -1, -1 };   /* --dtap-zone; <0 = keep the default */
    output out = { .wheel_sign = -1 };
    const char *feel = NULL;   /* --feel NAME: bb10 (default) or loose */

    gesture_config_defaults(&cfg);
    /* The preset goes first, so every explicit option wins whatever the
     * order on the command line; the last --feel given is the one used. */
    for (i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--feel"))
            feel = argv[i + 1];
    if (feel && !gesture_feel_apply(&cfg, feel)) {
        fprintf(stderr, "unknown --feel preset: %s (bb10 or loose)\n", feel);
        return 1;
    }
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--touch") && i + 1 < argc)
            touch_path = argv[++i];
        else if (!strcmp(argv[i], "--touch-name") && i + 1 < argc)
            touch_name = argv[++i];
        else if (!strcmp(argv[i], "--keys") && i + 1 < argc)
            keys_path = argv[++i];
        else if (!strcmp(argv[i], "--mode") && i + 1 < argc) {
            if (!strcmp(argv[++i], "mouse"))
                mode = GM_MOUSE;
            else
                mode = GM_PHONE;
        } else if (!strcmp(argv[i], "--state-file") && i + 1 < argc)
            state_file = argv[++i];
        else if (!strcmp(argv[i], "--scroll-at") && i + 1 < argc) {
            if (!parse_scroll_at(argv[++i], &scroll_fx, &scroll_fy)) {
                fprintf(stderr, "--scroll-at wants FX,FY with both in 0..1\n");
                usage(argv[0]);
                return 1;
            }
        } else if (!strcmp(argv[i], "--scroll-mode") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "drag"))
                cfg.scroll_mode = SCROLL_DRAG;
            else if (!strcmp(v, "pad"))
                cfg.scroll_mode = SCROLL_PAD;
            else {
                fprintf(stderr, "--scroll-mode wants drag or pad\n");
                usage(argv[0]);
                return 1;
            }
        } else if (!strcmp(argv[i], "--scroll-reverse"))
            cfg.scroll_natural = 1;     /* legacy: the old flag picked this direction */
        else if (!strcmp(argv[i], "--scroll-direction") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "natural"))
                cfg.scroll_natural = 1;
            else if (!strcmp(v, "classic"))
                cfg.scroll_natural = 0;
            else {
                fprintf(stderr, "--scroll-direction wants natural or classic\n");
                usage(argv[0]);
                return 1;
            }
        } else if (!strcmp(argv[i], "--feel") && i + 1 < argc)
            i++;                        /* applied before the loop */
        else if (!strcmp(argv[i], "--bar-cmd") && i + 1 < argc)
            bar_cmd = argv[++i];
        else if (!strcmp(argv[i], "--dtap-zone") && i + 1 < argc) {
            char tail;
            if (sscanf(argv[++i], "%lf,%lf,%lf,%lf%c", &zone[0], &zone[1], &zone[2], &zone[3], &tail) != 4 ||
                !(zone[0] >= 0 && zone[0] < zone[1] && zone[1] <= 1 && zone[2] >= 0 && zone[2] < zone[3] && zone[3] <= 1)) {
                fprintf(stderr, "--dtap-zone wants X0,X1,Y0,Y1 fractions with X0<X1, Y0<Y1 in 0..1\n");
                usage(argv[0]);
                return 1;
            }
        } else if (!strcmp(argv[i], "--trace"))
            g_trace = true;
        else if (i + 1 < argc && !strncmp(argv[i], "--", 2) &&
                 gesture_option_set(&cfg, argv[i] + 2, atof(argv[i + 1])))
            i++;                        /* every numeric option, by name */
        else if (!strcmp(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "unknown/incomplete option: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }
    out.wheel_sign = cfg.scroll_natural ? -1 : 1;
    if (zone[0] >= 0) {
        cfg.dtap_x0 = zone[0]; cfg.dtap_x1 = zone[1];
        cfg.dtap_y0 = zone[2]; cfg.dtap_y1 = zone[3];
    }

    if (!touch_path && touch_name)
        touch_path = find_device(touch_name);
    if (!touch_path && !touch_name) {
        touch_path = find_device(NULL);  /* first device with ABS_MT */
        if (touch_path)
            printf("using %s (first ABS_MT device; use --touch to override)\n",
                   touch_path);
    }
    if (!touch_path) {
        fprintf(stderr, "no touch device found; use --touch PATH\n");
        return 1;
    }

    tfd = open(touch_path, O_RDONLY | O_NONBLOCK);
    if (tfd < 0)
        die(touch_path);
    if (ioctl(tfd, EVIOCGRAB, 1) < 0)
        die("EVIOCGRAB touch device");
    {
        int clk = CLOCK_MONOTONIC;   /* event times on the clock now_ms() reads */
        if (ioctl(tfd, EVIOCSCLOCKID, &clk) < 0)
            fprintf(stderr, "passport-touchpadd: EVIOCSCLOCKID: %s (a bar toggle "
                    "then waits for the next touch)\n", strerror(errno));
    }

    if (keys_path) {
        kfd = open(keys_path, O_RDONLY | O_NONBLOCK);
        if (kfd < 0)
            fprintf(stderr, "passport-touchpadd: cannot open keyboard %s: "
                    "%s (typing guard disabled)\n", keys_path, strerror(errno));
        else {
            /* Key times must be on the touch events' clock: the typing guard
               subtracts one from the other.  Left on the wall clock, the first
               key press after the clock is set (network time) is "in the
               future" for good and every later touch is dropped as typing. */
            int clk = CLOCK_MONOTONIC;
            if (ioctl(kfd, EVIOCSCLOCKID, &clk) < 0) {
                fprintf(stderr, "passport-touchpadd: EVIOCSCLOCKID on %s: %s "
                        "(typing guard disabled)\n", keys_path, strerror(errno));
                close(kfd);
                kfd = -1;
            }
        }
    } else {
        fprintf(stderr, "passport-touchpadd: no --keys device; "
                "typing guard disabled\n");
    }

    /* real ranges from the device; known Passport values as fallback */
    if (ioctl(tfd, EVIOCGABS(ABS_X), &ai) == 0) {
        /* Keep X before the ABS_Y read reuses ai: a bug once passed the Y range as X
           (906 wide instead of 3232), so the Enter zone was never hit. */
        int32_t xmin = ai.minimum, xmax = ai.maximum, ymin = 41, ymax = 906;
        if (ioctl(tfd, EVIOCGABS(ABS_Y), &ai) == 0) {
            ymin = ai.minimum;
            ymax = ai.maximum;
        }
        gesture_state_init(&st, &cfg, xmin, xmax, ymin, ymax);
    } else {
        gesture_state_init(&st, &cfg, 0, 3232, 41, 906);
    }
    st.mode = mode;

    ufd = setup_uinput();
    out.ufd = ufd;
    out.abs_fd = setup_uinput_abs();
    out.pad_fd = setup_uinput_pad();
    out.touch_fd = setup_uinput_touch();
    out.park_x = (int32_t)(scroll_fx * ABS_PLACE_MAX + 0.5);
    out.park_y = (int32_t)(scroll_fy * ABS_PLACE_MAX + 0.5);
    out.last_wheel_ms = NEVER_MS;
    out.bar_cmd = bar_cmd;
    out.state_file = state_file;
    write_mode(state_file, mode);
    printf("passport-touchpadd: touch=%s keys=%s mode=%s\n",
           touch_path, keys_path ? keys_path : "(none)",
           mode == GM_MOUSE ? "mouse" : "phone");

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_usr1;
    (void)sigaction(SIGUSR1, &sa, NULL);
    sa.sa_handler = SIG_IGN;           /* bar-toggle children reap themselves */
    (void)sigaction(SIGCHLD, &sa, NULL);
    sa.sa_handler = on_term;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);

    while (!g_stop) {
        struct pollfd pf[2];
        int n;
        if (g_toggle) {
            g_toggle = 0;
            toggle_mode(&st, state_file);
            apply_actions(&out, &st, &cfg);     /* lifts the virtual fingers */
        }
        (void)gesture_tick(&st, &cfg, now_ms());   /* bar toggle timeout */
        apply_actions(&out, &st, &cfg);
        pf[0].fd = tfd;
        pf[0].events = POLLIN;
        pf[1].fd = kfd;
        pf[1].events = POLLIN;
        n = poll(pf, 2, 200);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            die("poll");
        }
        /* A device went away (passport-keysd restarted, say): poll would return at once for ever. init restarts us. */
        if ((pf[0].revents | pf[1].revents) & (POLLHUP | POLLERR | POLLNVAL))
            break;
        if (pf[0].revents & POLLIN)
            pump(tfd, &st, &cfg, &out, true);
        if (kfd >= 0 && (pf[1].revents & POLLIN))
            pump(kfd, &st, &cfg, &out, false);
    }

    /* exit: release grab and destroy the uinput device so the surface
     * is never left dead (killing the process also releases the grab). */
    (void)ioctl(tfd, EVIOCGRAB, 0);
    (void)ioctl(ufd, UI_DEV_DESTROY);
    (void)ioctl(out.abs_fd, UI_DEV_DESTROY);
    (void)ioctl(out.pad_fd, UI_DEV_DESTROY);
    (void)ioctl(out.touch_fd, UI_DEV_DESTROY);
    close(tfd);
    close(ufd);
    close(out.abs_fd);
    close(out.pad_fd);
    close(out.touch_fd);
    if (kfd >= 0)
        close(kfd);
    return 0;
}
