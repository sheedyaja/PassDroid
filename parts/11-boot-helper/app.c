/* SPDX-License-Identifier: GPL-3.0-or-later
 * "Boot Helper": one button for each system the memory card holds, Android or Debian. Derived from Passport Linux launcher/bb10-app/launcher.c.
 * A tap writes "launch <seconds>" or "launch-android <seconds>" to the request file (it can never ask for an
 * install, which erases the card); linux-helper.sh (root) does the rest. No BlackBerry NDK here, so the prototypes and constants below
 * are written out; the numbers were read from upstream's built launcher. */
#include "assets.h"
#define REQ "/accounts/1000/shared/misc/passport-linux/request"
#define STATUS "/accounts/1000/shared/misc/passport-linux/status"
#define PX 1440
#define CARD "/accounts/1000/removable/sdcard"
#define ANDROID_MARK CARD "/android-installed"  /* Android's installer writes it after a good install */
#define DEBIAN_MARK  CARD "/debian-installed"   /* for a card that holds both; nothing writes it yet */
#define DEBIAN_LOG   CARD "/INSTALL-LOG.txt"    /* Debian's installer ends it with INSTALL OK */
#define NOHELPER_S 10           /* a request still lying there after this long: no helper is running */
typedef unsigned int u32;

#ifndef HOST_TEST      /* the host test brings the real headers */
int open(const char *, int, ...); int read(int, void *, u32); int write(int, const void *, u32); int close(int);
void *memcpy(void *, const void *, u32); int unlink(const char *); int access(const char *, int); int snprintf(char *, u32, const char *, ...);
u32 strlen(const char *); char *strstr(const char *, const char *); int strcmp(const char *, const char *);
int time(int *);
#endif

/* ---- logic ---- */
enum { IDLE, GOING };
static int state = IDLE, sent;
static const char *going = "";
static char line[64], note[64];

static void cpy(char *d, const char *s) { int i; for (i = 0; i < 63 && s[i]; i++) d[i] = s[i]; d[i] = 0; }

/* newest status line, without its HH:MM:SS */
static void read_line(void)
{
    static char b[2048];
    int n, i, s = 0, e, fd = open(STATUS, 0);
    line[0] = 0;
    if (fd < 0) return;
    n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return;
    while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) n--;
    b[n] = 0; e = n;
    for (i = 0; i < e; i++) if (b[i] == '\n') s = i + 1;
    if (e - s > 9 && b[s + 2] == ':' && b[s + 5] == ':') s += 9;
    cpy(line, b + s);
}

static int send_request(const char *word, int now)
{
    char m[40];
    int n, ok, fd = open(REQ, 0x301, 0666);     /* O_WRONLY|O_CREAT|O_TRUNC on QNX */
    if (fd < 0) return -1;
    n = snprintf(m, sizeof m, "%s %d\n", word, now);
    ok = write(fd, m, n) == n;
    close(fd);
    return ok ? 0 : -1;
}

static const struct { const char *label, *sub, *word, *going; int y; u32 card, tint, on_tint, ink, ink2; } btn[2] = {
    { "Boot to Android", "LineageOS on the memory card", "launch-android", "Starting Android", 420,
      0x143824, 0x7ED99B, 0x00391C, 0xCDF5D7, 0x9CCBA9 },
    { "Boot to Debian",  "Linux on the memory card",     "launch",         "Starting Debian",  772,
      0x4B1A2B, 0xFFB1C5, 0x5B0F2A, 0xFFD9E1, 0xE0A8B7 },
};
#define BX 72
#define BW 1296
#define BH 320

enum { ANDROID = 1, DEBIAN = 2, UNREADABLE = 4 };
static int found;                       /* what the card holds */

static int debian_log(void)
{
    static char b[16384];
    int n, fd = open(DEBIAN_LOG, 0);
    if (fd < 0) return 0;
    n = read(fd, b, sizeof b - 1);
    close(fd);
    b[n > 0 ? n : 0] = 0;
    return strstr(b, "INSTALL OK") != 0;
}

/* Debian's installer makes the FAT anew, so its log beside Android's stamp is an older install's. */
static void detect(void)
{
    found = 0;
    if (access(ANDROID_MARK, 0) == 0) found |= ANDROID;
    if (access(DEBIAN_MARK, 0) == 0 || (!(found & ANDROID) && debian_log())) found |= DEBIAN;
    /* unreadable (the app may be shut out, or no card): offer Android only, as android-go.sh checks the card again as
     * root; Debian's script does not, and Debian without its root stops at a reset, with dead keys a battery pull */
    if (!found && access(CARD, 4) != 0) found = UNREADABLE;
}
static int shown(int k) { return k == 0 ? found & (ANDROID | UNREADABLE) : found & DEBIAN; }
static int both(void) { return shown(0) && shown(1); }
static int top(int k) { return both() ? btn[k].y : btn[0].y; }

static void launch(int k, int now)
{
    note[0] = 0;
    detect();                           /* the card may have been swapped since the last look */
    if (!shown(k)) { cpy(note, "The card has changed."); return; }
    if (send_request(btn[k].word, now)) { cpy(note, "Could not write the request."); return; }
    state = GOING; sent = now; going = btn[k].going;
}

static void tick(int now)
{
    if (state != GOING) return;
    if (now - sent >= NOHELPER_S && access(REQ, 0) == 0) {
        unlink(REQ);
        state = IDLE; cpy(note, "BB10 is not ready. Wait a few minutes, try again.");
    } else if (now - sent >= 2 && access(REQ, 0) != 0 && strstr(line, "FAILED:")) {
        state = IDLE; cpy(note, "It did not start. The reason is below.");
    }
}

static void tap(int x, int y, int now)
{
    int k;
    if (state == GOING || x < BX || x >= BX + BW) return;
    for (k = 0; k < 2; k++) if (shown(k) && y >= top(k) && y < top(k) + BH) { launch(k, now); return; }
}

/* ---- drawing: Material 3, dark ---- */
#define SURFACE 0x111318
#define INK     0xE3E2E9
#define INK2    0xA9ABB6
static u32 fb[PX * PX];
static void rect(int x, int y, int w, int h, u32 c)
{ int i, j; for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) fb[j * PX + i] = c; }
static void blend(u32 *p, u32 c, u32 a)         /* a: 0..255 */
{
    u32 rb, g;
    if (!a) return;
    a += a >> 7;                                /* 0..256 */
    rb = ((*p & 0xFF00FF) * (256 - a) + (c & 0xFF00FF) * a) >> 8 & 0xFF00FF;
    g = ((*p & 0xFF00) * (256 - a) + (c & 0xFF00) * a) >> 8 & 0xFF00;
    *p = rb | g;
}
static void mask(const unsigned char *m, int w, int h, int x, int y, u32 c)
{
    int i, j;
    for (j = 0; j < h; j++) for (i = 0; i < w; i++)
        if (x + i >= 0 && x + i < PX && y + j >= 0 && y + j < PX) blend(&fb[(y + j) * PX + x + i], c, m[j * w + i]);
}
/* smooth corners: 16 samples a pixel, in eighths */
static void round_rect(int x, int y, int w, int h, int r, u32 c)
{
    int i, j, a, b, n, rr = r * r * 64;
    rect(x, y + r, w, h - 2 * r, c);
    rect(x + r, y, w - 2 * r, r, c); rect(x + r, y + h - r, w - 2 * r, r, c);
    for (j = 0; j < r; j++) for (i = 0; i < r; i++) {
        for (n = 0, b = 1; b < 8; b += 2) for (a = 1; a < 8; a += 2) {
            int dx = r * 8 - (i * 8 + a), dy = r * 8 - (j * 8 + b);
            n += dx * dx + dy * dy <= rr;
        }
        n = n * 255 / 16;
        blend(&fb[(y + j) * PX + x + i], c, n);         blend(&fb[(y + j) * PX + x + w - 1 - i], c, n);
        blend(&fb[(y + h - 1 - j) * PX + x + i], c, n); blend(&fb[(y + h - 1 - j) * PX + x + w - 1 - i], c, n);
    }
}
static int width(const struct glyph *f, const char *t)
{ int w = 0; for (; *t; t++) if (*t >= 32 && *t < 127) w += f[*t - 32].adv; return w; }
/* draws at x, stopping before max; returns where it ended */
static int text(const struct glyph *f, const unsigned char *px, int x, int y, int max, const char *t, u32 c)
{
    for (; *t; t++) if (*t >= 32 && *t < 127) {
        const struct glyph *g = &f[*t - 32];
        if (x + g->adv > max) break;
        mask(px + g->at, g->w, g->h, x + g->x, y + g->y, c);
        x += g->adv;
    }
    return x;
}
static void centred(const struct glyph *f, const unsigned char *px, int y, const char *t, u32 c)
{ int w = width(f, t); text(f, px, w < PX - 80 ? (PX - w) / 2 : 40, y, PX - 40, t, c); }
#define TITLE title, title_px
#define LABEL label, label_px
#define BODY  body, body_px

static int phase;                       /* the spinner's place, 0..255 */
static void spinner(int x, int y, u32 c, u32 dim)
{
    int i, n = 220 * 220;
    for (i = 0; i < n; i++)
        if (ring[i]) blend(&fb[(y + i / 220) * PX + x + i % 220], ((ring_angle[i] + phase) & 255) < 90 ? c : dim, ring[i]);
}
static void status_pill(void)
{
    const char *t = line, *f = strstr(line, "FAILED:");
    u32 dotc = 0xF5C451;
    int w;
    if (f) { t = f + 7; while (*t == ' ') t++; dotc = 0xFFB4AB; }
    else if (strstr(line, "helper ready")) { t = "BB10 is ready"; dotc = 0x7ED99B; }
    else if (!line[0] || strstr(line, "Starting up")) t = "BB10 is still starting";
    w = width(body, t) + 148;
    if (w > BW) w = BW;
    round_rect(BX, 1280, w, 96, 48, 0x23262D);
    round_rect(BX + 44, 1318, 20, 20, 10, dotc);
    text(BODY, BX + 88, 1302, BX + w - 40, t, INK);
}
static void draw(void)
{
    int k, t;
    rect(0, 0, PX, PX, SURFACE);
    if (state == GOING) {
        spinner((PX - 220) / 2, 400, going[9] == 'A' ? btn[0].tint : btn[1].tint, 0x2A2D34);
        centred(TITLE, 700, going, INK);
        centred(BODY, 840, "This takes about 2 minutes", INK2);
        centred(BODY, 900, "Keep the cable and battery in", INK2);
        centred(BODY, 1340, line, INK2);
        return;
    }
    text(TITLE, BX, 130, PX - 40, "Boot Helper", INK);
    text(BODY, BX + 4, 266, PX - 40, note[0] ? note : both() ? "Choose what to start" : found & UNREADABLE ?
         "The memory card cannot be read" : found ? "Found on your memory card" : "No Android or Debian on the memory card",
         note[0] ? 0xF5C451 : INK2);
    for (k = 0; k < 2; k++) {
        if (!shown(k)) continue;
        t = top(k);
        round_rect(BX, t, BW, BH, 72, btn[k].card);
        round_rect(BX + 64, t + 72, 176, 176, 88, btn[k].tint);
        mask(k ? ic_debian : ic_android, 104, 104, BX + 100, t + 108, btn[k].on_tint);
        text(LABEL, BX + 296, t + 82, BX + BW, btn[k].label, btn[k].ink);
        text(BODY, BX + 298, t + 184, BX + BW, btn[k].sub, btn[k].ink2);
        mask(ic_arrow, 64, 64, BX + BW - 148, t + 128, btn[k].ink);
    }
    status_pill();
}

/* ---- BB10 ---- */
#ifndef HOST_TEST
int screen_create_context(void **, int); int screen_create_window(void **, void *);
int screen_set_window_property_iv(void *, int, const int *); int screen_set_window_property_pv(void *, int, void **);
int screen_get_window_property_pv(void *, int, void **); int screen_get_context_property_iv(void *, int, int *);
int screen_get_context_property_pv(void *, int, void **); int screen_get_display_property_iv(void *, int, int *);
int screen_create_window_buffers(void *, int); int screen_get_buffer_property_pv(void *, int, void **);
int screen_get_buffer_property_iv(void *, int, int *); int screen_post_window(void *, void *, int, const int *, int);
int screen_get_event_property_iv(void *, int, int *); int screen_destroy_window(void *); int screen_destroy_context(void *);
int bps_initialize(void); void bps_shutdown(void); int navigator_request_events(int); int navigator_get_domain(void);
int screen_request_events(void *); int screen_stop_events(void *); int screen_get_domain(void);
int bps_get_event(void **, int); int bps_event_get_domain(void *); u32 bps_event_get_code(void *); void *screen_event_get_event(void *);
enum { P_BUFFER_SIZE = 5, P_DISPLAY = 11, P_FORMAT = 14, P_POINTER = 34, P_POSITION = 35, P_RENDER_BUFFERS = 37,
       P_SIZE = 40, P_STRIDE = 44, P_TYPE = 47, P_USAGE = 48, P_ZORDER = 54, P_DISPLAY_COUNT = 59, P_DISPLAYS = 60,
       INTERNAL = 0x7660, EV_TOUCH = 100, NAV_EXIT = 2 };
static void *ctx, *win, *bufs[2], *ptr[2];
static int strd[2], size[2] = { PX, PX }, back;

static int start(void)
{
    int usage = 12, format = 9, z = 1000, i, n = 0, type;  /* NATIVE|WRITE, RGBX8888: as upstream's binary */
    void *ds[8], *disp = 0;
    if (screen_create_context(&ctx, 0) || screen_create_window(&win, ctx)) return 1;
    if (screen_set_window_property_iv(win, P_USAGE, &usage) || screen_set_window_property_iv(win, P_FORMAT, &format) ||
        screen_set_window_property_iv(win, P_ZORDER, &z)) return 1;
    if (!screen_get_context_property_iv(ctx, P_DISPLAY_COUNT, &n) && n <= 8 &&
        !screen_get_context_property_pv(ctx, P_DISPLAYS, ds))
        for (i = 0; i < n; i++) {
            type = -1;
            screen_get_display_property_iv(ds[i], P_TYPE, &type);
            if (type == INTERNAL) { disp = ds[i]; screen_set_window_property_pv(win, P_DISPLAY, &disp); }
        }
    /* the drawing is 1440 x 1440: refuse anything else rather than write past the buffer */
    if (disp && !screen_get_display_property_iv(disp, P_SIZE, size) && (size[0] != PX || size[1] != PX)) return 1;
    screen_set_window_property_iv(win, P_SIZE, size);
    screen_set_window_property_iv(win, P_BUFFER_SIZE, size);
    if (screen_create_window_buffers(win, 2) || screen_get_window_property_pv(win, P_RENDER_BUFFERS, bufs)) return 1;
    for (i = 0; i < 2; i++)
        if (screen_get_buffer_property_pv(bufs[i], P_POINTER, &ptr[i]) ||
            screen_get_buffer_property_iv(bufs[i], P_STRIDE, &strd[i])) return 1;
    return bps_initialize() || navigator_request_events(0) || screen_request_events(ctx);
}
static void show(void)
{
    int r[4] = { 0, 0, PX, PX };
    int y;
    draw();
    for (y = 0; y < PX; y++) memcpy((char *)ptr[back] + y * strd[back], fb + y * PX, PX * 4);
    screen_post_window(win, bufs[back], 1, r, 0);
    back ^= 1;
}
int main(void)
{
    char ol[64], on[64]; int os = -1, of = -1, seen = -9, t;
    if (start()) return 1;
    ol[0] = on[0] = 0;
    for (;;) {
        void *ev = 0, *se; int dom, type = 0, pos[2] = { -1, -1 };
        read_line();
        t = time(0);
        if (state != GOING && t != seen) { seen = t; detect(); }
        tick(t);
        if (state == GOING) phase = (phase - 12) & 255;
        if (state == GOING || os != state || of != found || strcmp(ol, line) || strcmp(on, note)) {
            os = state; of = found; cpy(ol, line); cpy(on, note);
            show();
        }
        if (bps_get_event(&ev, 100) || !ev) continue;
        dom = bps_event_get_domain(ev);
        if (dom == navigator_get_domain()) { if (bps_event_get_code(ev) == NAV_EXIT) break; }
        else if (dom == screen_get_domain() && (se = screen_event_get_event(ev))) {
            screen_get_event_property_iv(se, P_TYPE, &type);
            if (type == EV_TOUCH) { screen_get_event_property_iv(se, P_POSITION, pos); tap(pos[0], pos[1], time(0)); }
        }
    }
    screen_stop_events(ctx); bps_shutdown(); screen_destroy_window(win); screen_destroy_context(ctx);
    return 0;
}
#endif
