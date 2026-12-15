/* SPDX-License-Identifier: GPL-3.0-or-later */
/* main.c -- passport-keysd: device side. Reads the Passport keypad
 * ("qcom-spmi-keypad"), grabs it, runs keylogic.c and writes the result to a
 * uinput keyboard named "passport-keys". Android reads only that keyboard.
 *
 * libc and Linux evdev/uinput headers only. Modelled on the device side of
 * upstream image/src/touchpadd/main.c (Blackberry-10-Linux-Passport,
 * GPL-3.0-or-later): find by name, EVIOCGRAB, CLOCK_MONOTONIC event times,
 * UI_DEV_SETUP, release grab and destroy on SIGTERM.
 *
 * If this process dies, the kernel drops the grab and Android types plain
 * letters from the keypad itself (qcom-spmi-keypad.kl), so the phone is never
 * left without a keyboard.
 */
#define _GNU_SOURCE
#include "keylogic.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* keylogic.h carries the key codes as numbers so it builds on any host. */
_Static_assert(KC_Q == KEY_Q && KC_SPACE == KEY_SPACE && KC_ENTER == KEY_ENTER &&
               KC_BACKSPACE == KEY_BACKSPACE && KC_LEFTSHIFT == KEY_LEFTSHIFT &&
               KC_LEFTCTRL == KEY_LEFTCTRL && KC_LEFTMETA == KEY_LEFTMETA &&
               KC_POWER == KEY_POWER && KC_VOLUMEUP == KEY_VOLUMEUP &&
               KC_VOLUMEDOWN == KEY_VOLUMEDOWN && KC_BACK == KEY_BACK &&
               KC_HOMEPAGE == KEY_HOMEPAGE && KC_SYSRQ == KEY_SYSRQ &&
               KC_APOSTROPHE == KEY_APOSTROPHE && KC_SLASH == KEY_SLASH &&
               KC_DOT == KEY_DOT && KC_COMMA == KEY_COMMA && KC_M == KEY_M &&
               KC_0 == KEY_0 && KC_1 == KEY_1 && KC_MAX == KEY_MAX,
               "keylogic.h key codes differ from linux/input-event-codes.h");

#define OUT_NAME "passport-keys"
#define TOUCHPADD_COMM "passport-touchp"   /* comm is cut to 15 chars */

static volatile sig_atomic_t quit;

static void on_signal(int sig)
{
    (void)sig;
    quit = 1;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static int open_by_name(const char *want)
{
    DIR *d = opendir("/dev/input");
    struct dirent *de;
    int found = -1;

    if (!d)
        return -1;
    while (found < 0 && (de = readdir(d))) {
        char path[300], name[256] = "";
        int fd;
        if (strncmp(de->d_name, "event", 5) != 0)
            continue;
        snprintf(path, sizeof path, "/dev/input/%s", de->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 && !strcmp(name, want))
            found = fd;
        else
            close(fd);
    }
    closedir(d);
    return found;
}

static void emit(int fd, uint16_t type, uint16_t code, int32_t value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.code = code;
    ev.value = value;
    if (write(fd, &ev, sizeof ev) != (ssize_t)sizeof ev)
        fprintf(stderr, "passport-keysd: uinput write: %s\n", strerror(errno));
}

static int make_uinput(const kl_config *cfg, int src)
{
    uint16_t codes[256];
    unsigned long srcbits[KEY_MAX / (8 * sizeof(unsigned long)) + 1];
    struct uinput_setup us;
    int fd, n, i;

    fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0)
        goto fail;
    /* MSC_RAW = a physical key went down (1) or up (0), for passport-touchpadd's typing guard. Android ignores it. */
    if (ioctl(fd, UI_SET_EVBIT, EV_MSC) < 0 || ioctl(fd, UI_SET_MSCBIT, MSC_RAW) < 0)
        goto fail;
    /* No EV_REP: Android's InputDispatcher makes key repeats itself. */
    n = kl_output_codes(cfg, codes, 256);
    for (i = 0; i < n; i++)
        if (ioctl(fd, UI_SET_KEYBIT, codes[i]) < 0)
            goto fail;
    /* Keys the keypad has that no binding covers are passed through. */
    memset(srcbits, 0, sizeof srcbits);
    if (ioctl(src, EVIOCGBIT(EV_KEY, sizeof srcbits), srcbits) >= 0)
        for (i = 0; i <= KEY_MAX; i++)
            if (srcbits[i / (8 * sizeof(unsigned long))] &
                (1UL << (i % (8 * sizeof(unsigned long)))))
                (void)ioctl(fd, UI_SET_KEYBIT, i);
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    /* vendor/product 0: Android then picks the .kl/.kcm/.idc by name only
     * (InputDevice.cpp tries Vendor_/Product_ files only when both are non-zero). */
    us.id.vendor = 0;
    us.id.product = 0;
    us.id.version = 1;
    strncpy(us.name, OUT_NAME, UINPUT_MAX_NAME_SIZE - 1);
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0 || ioctl(fd, UI_DEV_CREATE) < 0)
        goto fail;
    return fd;
fail:
    close(fd);
    return -1;
}

/* Meta+m: tell passport-touchpadd to switch phone/mouse mode, as upstream's
 * passport-touchpad-mode does with pkill -USR1. Both daemons run in one
 * SELinux domain, so the signal stays inside it. */
static void touchpad_mode_toggle(void)
{
    DIR *d = opendir("/proc");
    struct dirent *de;

    if (!d)
        return;
    while ((de = readdir(d))) {
        char path[64], comm[32] = "";
        FILE *f;
        char *end;
        long pid = strtol(de->d_name, &end, 10);
        if (*end || pid <= 1)
            continue;
        snprintf(path, sizeof path, "/proc/%ld/comm", pid);
        f = fopen(path, "re");
        if (!f)
            continue;
        if (fgets(comm, sizeof comm, f)) {
            comm[strcspn(comm, "\n")] = 0;
            if (!strcmp(comm, TOUCHPADD_COMM))
                (void)kill((pid_t)pid, SIGUSR1);
        }
        fclose(f);
    }
    closedir(d);
}

static void apply(int ufd, const kl_out *o, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (o[i].kind == KO_CMD_TOUCHPAD_MODE) {
            touchpad_mode_toggle();
            continue;
        }
        emit(ufd, EV_KEY, o[i].code, o[i].value);
        emit(ufd, EV_SYN, SYN_REPORT, 0);   /* one key per report keeps order */
    }
}

static void usage(const char *argv0)
{
    fprintf(stderr,
        "usage: %s [--hold-ms N] [--source NAME] [--wait-s N]\n"
        "  --hold-ms N    hold time for the symbol (default 300, as keyd)\n"
        "  --source NAME  keypad input device name (default qcom-spmi-keypad)\n"
        "  --wait-s N     wait up to N s for the keypad to appear (default 60)\n",
        argv0);
}

int main(int argc, char **argv)
{
    static kl_config cfg;
    static kl_state st;
    const char *source = "qcom-spmi-keypad";
    int wait_s = 60, src = -1, ufd, i, clk = CLOCK_MONOTONIC;
    struct sigaction sa;
    kl_out out[KL_MAX_OUT];

    kl_default_config(&cfg);
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--hold-ms") && i + 1 < argc) {
            long v = strtol(argv[++i], NULL, 10);
            if (v < 50 || v > 2000) {
                fprintf(stderr, "--hold-ms wants 50..2000\n");
                return 2;
            }
            cfg.hold_ms = (uint32_t)v;
        } else if (!strcmp(argv[i], "--source") && i + 1 < argc) {
            source = argv[++i];
        } else if (!strcmp(argv[i], "--wait-s") && i + 1 < argc) {
            wait_s = atoi(argv[++i]);
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    /* The keypad driver is a module; it may come up after this service. */
    for (i = 0; i <= wait_s * 2 && (src = open_by_name(source)) < 0; i++)
        usleep(500000);
    if (src < 0) {
        fprintf(stderr, "passport-keysd: no input device named %s\n", source);
        return 1;
    }
    if (ioctl(src, EVIOCSCLOCKID, &clk) < 0)
        fprintf(stderr, "passport-keysd: EVIOCSCLOCKID: %s\n", strerror(errno));

    ufd = make_uinput(&cfg, src);
    if (ufd < 0) {
        fprintf(stderr, "passport-keysd: uinput: %s\n", strerror(errno));
        return 1;
    }
    /* Grab last: until the virtual keyboard exists, the keypad keeps typing. */
    if (ioctl(src, EVIOCGRAB, 1) < 0) {
        fprintf(stderr, "passport-keysd: EVIOCGRAB: %s\n", strerror(errno));
        ioctl(ufd, UI_DEV_DESTROY);
        return 1;
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    kl_init(&st, &cfg);
    while (!quit) {
        struct pollfd pfd = { .fd = src, .events = POLLIN };
        uint64_t dl = kl_next_deadline(&st), t = now_ms();
        int timeout = dl == UINT64_MAX ? -1 : (dl <= t ? 0 : (int)(dl - t));
        int r = poll(&pfd, 1, timeout);

        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r > 0) {
            struct input_event ev[32];
            ssize_t len = read(src, ev, sizeof ev);
            if (len < 0) {
                if (errno == EAGAIN || errno == EINTR)
                    continue;
                break;                      /* ENODEV: keypad gone; init restarts us */
            }
            for (i = 0; i < (int)(len / (ssize_t)sizeof ev[0]); i++) {
                uint64_t ms;
                if (ev[i].type != EV_KEY)
                    continue;
                if (ev[i].value == 0 || ev[i].value == 1) {
                    emit(ufd, EV_MSC, MSC_RAW, ev[i].value);
                    emit(ufd, EV_SYN, SYN_REPORT, 0);
                }
                ms = (uint64_t)ev[i].input_event_sec * 1000u +
                     (uint64_t)ev[i].input_event_usec / 1000u;
                apply(ufd, out, kl_key(&st, ev[i].code, ev[i].value, ms,
                                       out, KL_MAX_OUT));
            }
        }
        apply(ufd, out, kl_tick(&st, now_ms(), out, KL_MAX_OUT));
    }

    apply(ufd, out, kl_release_all(&st, out, KL_MAX_OUT));
    (void)ioctl(src, EVIOCGRAB, 0);
    (void)ioctl(ufd, UI_DEV_DESTROY);
    close(ufd);
    close(src);
    return 0;
}
