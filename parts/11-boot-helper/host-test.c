#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define open h_open
#define read h_read
#define write h_write
#define close h_close
#define unlink h_unlink
#define access h_access
int h_open(const char *, int, ...); int h_read(int, void *, unsigned); int h_write(int, const void *, unsigned);
int h_close(int); int h_unlink(const char *); int h_access(const char *, int);
#include "app.c"
static char st[200], rq[100]; static int has, wfail, card; /* card: 1 Android stamp, 2 Debian stamp, 4 Debian log, 8 not readable */
int h_open(const char *p, int f, ...) { if (!strcmp(p, REQ)) { if (wfail) return -1; has = 1; return 4; } if (!strcmp(p, DEBIAN_LOG)) return card & 4 ? 5 : -1; return st[0] ? 3 : -1; }
int h_read(int f, void *b, u32 n) { if (f == 5) { strcpy(b, "=== install 9\n9 INSTALL OK\n"); return 27; } u32 l = strlen(st); memcpy(b, st, l); return l; }
int h_write(int f, const void *b, u32 n) { memcpy(rq, b, n); rq[n] = 0; return n; }
int h_close(int f) { return 0; } int h_unlink(const char *p) { has = 0; return 0; }
int h_access(const char *p, int m) { return (!strcmp(p, REQ) ? has : !strcmp(p, ANDROID_MARK) ? card & 1 : !strcmp(p, DEBIAN_MARK) ? card & 2 : !(card & 8)) ? 0 : -1; }
static int bad; static void ok(int c, const char *m) { printf("%s %s\n", c ? "PASS" : "FAIL", m); bad |= !c; }
static void reset(const char *s) { state = IDLE; note[0] = 0; has = wfail = 0; card = 3; detect(); rq[0] = 0; strcpy(st, s); read_line(); }
static void shot(const char *f) { FILE *o = fopen(f, "wb"); int i; draw(); fprintf(o, "P6 %d %d 255\n", PX, PX); for (i = 0; i < PX * PX; i++) { fputc(fb[i] >> 16, o); fputc(fb[i] >> 8 & 255, o); fputc(fb[i] & 255, o); } fclose(o); }
int main(void) {
        reset("10:00:00 helper ready\n"); ok(!strcmp(line, "helper ready"), "status line"); shot("main.ppm");
    tick(50); ok(!rq[0], "nothing without a tap"); tap(10, 10, 1); tap(700, 750, 1); tap(1400, 500, 1); ok(!rq[0], "taps outside the buttons do nothing");
    tap(700, 500, 5); ok(!strcmp(rq, "launch-android 5\n") && state == GOING, "Android"); rq[0] = 0; tap(700, 900, 6); ok(!rq[0], "taps do nothing while going");
    has = 0; strcpy(st, "10:00:09 stopping USB\n"); read_line(); tick(30); ok(state == GOING, "progress stays"); shot("going.ppm");
    strcpy(st, "10:00:20 android-go: FAILED: too hot\n"); read_line(); tick(31); ok(state == IDLE, "failure comes back");
    shot("failed.ppm"); reset("10:00:00 helper ready"); tap(700, 900, 7); ok(!strcmp(rq, "launch 7\n") && state == GOING, "Debian");
    reset("10:00:00 helper ready"); card = 1; detect(); ok(shown(0) && !shown(1), "Android card: only Android"); shot("android.ppm"); tap(700, 900, 7); ok(!rq[0], "no hidden Debian button"); tap(700, 700, 8); ok(!strcmp(rq, "launch-android 8\n"), "Android card: launches");
    reset("10:00:00 helper ready"); card = 5; detect(); ok(!shown(1), "old Debian log on an Android card ignored");
    reset("10:00:00 helper ready"); card = 4; detect(); ok(!shown(0) && shown(1), "Debian card: only Debian"); shot("debian.ppm"); tap(700, 700, 8); ok(!strcmp(rq, "launch 8\n"), "Debian card: launches");
    reset("10:00:00 helper ready"); card = 0; detect(); shot("none.ppm"); tap(700, 700, 8); tap(700, 500, 8); tap(700, 900, 8); ok(!rq[0], "empty card: nothing to tap");
    reset("10:00:00 helper ready"); card = 8; detect(); ok(shown(0) && !shown(1), "unreadable card: Android only, never Debian");
    reset("10:00:00 helper ready"); card = 4; tap(700, 500, 8); ok(!rq[0] && note[0], "card swapped under the button: refused");
    reset(""); tap(700, 500, 100); tick(109); ok(state == GOING, "waits for the helper"); tick(110); ok(state == IDLE && !has, "no helper: request withdrawn");
    reset("x"); wfail = 1; tap(700, 500, 1); ok(state == IDLE && note[0], "write failure shown");
    reset("old FAILED: thing"); tap(700, 500, 0); tick(3); ok(state == GOING, "old failure not taken for the answer");
    return bad; }
