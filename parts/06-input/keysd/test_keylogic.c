/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_keylogic.c -- host tests for keylogic.c. Builds with any C11 compiler;
 * no Linux headers, no devices. Run: make test
 *
 * Each test feeds key events with explicit times and compares the output
 * stream, written as "+code" (down) / "-code" (up) / "CMD" (touchpad mode).
 */
#include "keylogic.h"
#include <stdio.h>
#include <string.h>

static int passed, failed;
static kl_config cfg;
static kl_state st;
static char got[4096];

static void append(const kl_out *o, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        char tok[24];
        if (o[i].kind == KO_CMD_TOUCHPAD_MODE)
            snprintf(tok, sizeof tok, "CMD");
        else
            snprintf(tok, sizeof tok, "%c%u", o[i].value ? '+' : '-', o[i].code);
        if (got[0])
            strncat(got, " ", sizeof got - strlen(got) - 1);
        strncat(got, tok, sizeof got - strlen(got) - 1);
    }
}

static void reset(void)
{
    kl_default_config(&cfg);
    kl_init(&st, &cfg);
    got[0] = 0;
}

/* down/up at time t; tick at time t */
static void dn(uint16_t c, uint64_t t) { kl_out o[KL_MAX_OUT]; append(o, kl_key(&st, c, 1, t, o, KL_MAX_OUT)); }
static void up(uint16_t c, uint64_t t) { kl_out o[KL_MAX_OUT]; append(o, kl_key(&st, c, 0, t, o, KL_MAX_OUT)); }
static void tick(uint64_t t)           { kl_out o[KL_MAX_OUT]; append(o, kl_tick(&st, t, o, KL_MAX_OUT)); }

static void expect(const char *name, const char *want)
{
    if (strcmp(got, want) == 0) {
        passed++;
        printf("PASS: %s\n", name);
    } else {
        failed++;
        printf("FAIL: %s\n  want: %s\n  got:  %s\n", name, want, got);
    }
}

static void expect_true(const char *name, int ok)
{
    if (ok) { passed++; printf("PASS: %s\n", name); }
    else    { failed++; printf("FAIL: %s\n", name); }
}

/* Codes, for reading the expectations: Q16 W17 E18 A30 S31 K37 L38 M50 P25
 * B48 I23 H35 SPACE57 ENTER28 BKSP14 SHIFT42 CTRL29 META125 1=2 2=3 3=4 0=11
 * MINUS12 EQUAL13 SEMI39 APOS40 COMMA51 DOT52 SLASH53 POWER116 VOLUP115
 * VOLDN114 BACK158 HOMEPAGE172 SYSRQ99 */

int main(void)
{
    /* --- rule 1: tap and hold of letter keys ------------------------------- */
    reset(); dn(KC_Q, 0); up(KC_Q, 120);
    expect("tap q -> q down,up at release", "+16 -16");

    reset(); dn(KC_Q, 0); up(KC_Q, 299);
    expect("release at 299 ms is still a tap", "+16 -16");

    reset(); dn(KC_Q, 0); tick(299);
    expect("tick before the deadline sends nothing", "");

    reset(); dn(KC_Q, 0); tick(300); up(KC_Q, 900);
    expect("hold q 300 ms -> Shift+3 (#) at the deadline, release silent", "+42 +4 -4 -42");

    reset(); dn(KC_W, 0); tick(300); up(KC_W, 400);
    expect("hold w -> 1 without shift", "+2 -2");

    reset(); dn(KC_W, 0); up(KC_W, 350);
    expect("deadline passed before the release event was read: hold wins", "+2 -2");

    reset(); dn(KC_W, 0);
    expect_true("next deadline = press + 300", kl_next_deadline(&st) == 300);
    up(KC_W, 10);
    expect_true("no deadline after release", kl_next_deadline(&st) == UINT64_MAX);

    reset(); cfg.hold_ms = 500; dn(KC_W, 0); tick(300); up(KC_W, 400);
    expect("hold_ms is configurable (500: 400 ms is a tap)", "+17 -17");

    reset(); dn(KC_Q, 0); dn(KC_W, 50); up(KC_Q, 80); up(KC_W, 100);
    expect("rolling q,w: q decided as tap when w is struck", "+16 -16 +17 -17");

    reset(); dn(KC_Q, 0); dn(KC_W, 50); tick(350); up(KC_W, 400); up(KC_Q, 420);
    expect("q decided as tap, then w held alone -> 1", "+16 +2 -2 -16");

    reset(); dn(KC_Q, 0); dn(KC_Q, 10); up(KC_Q, 20);
    expect("a second down without up is ignored", "+16 -16");

    reset(); dn(KC_Q, 0); up(KC_Q, 10); dn(KC_Q, 1000); up(KC_Q, 1010);
    expect("value 2 never needed: two taps", "+16 -16 +16 -16");

    reset(); { kl_out o[4]; int n = kl_key(&st, KC_Q, 2, 0, o, 4); expect_true("repeat events are ignored", n == 0); }

    /* every default symbol (README table) */
    {
        static const struct { uint16_t key; const char *want; const char *name; } t[] = {
            { KC_Q, "+42 +4 -4 -42",  "q hold #" }, { KC_W, "+2 -2", "w hold 1" },
            { KC_E, "+3 -3", "e hold 2" },          { KC_R, "+4 -4", "r hold 3" },
            { KC_T, "+42 +10 -10 -42", "t hold (" },{ KC_Y, "+42 +11 -11 -42", "y hold )" },
            { KC_U, "+42 +12 -12 -42", "u hold _" },{ KC_I, "+12 -12", "i hold -" },
            { KC_O, "+42 +13 -13 -42", "o hold +" },{ KC_P, "+42 +3 -3 -42", "p hold @" },
            { KC_A, "+11 -11", "a hold 0" },        { KC_S, "+5 -5", "s hold 4" },
            { KC_D, "+6 -6", "d hold 5" },          { KC_F, "+7 -7", "f hold 6" },
            { KC_G, "+53 -53", "g hold /" },        { KC_H, "+42 +39 -39 -42", "h hold :" },
            { KC_J, "+39 -39", "j hold ;" },        { KC_K, "+40 -40", "k hold '" },
            { KC_L, "+42 +40 -40 -42", "l hold \"" },{ KC_Z, "+8 -8", "z hold 7" },
            { KC_X, "+9 -9", "x hold 8" },          { KC_C, "+10 -10", "c hold 9" },
            { KC_V, "+42 +53 -53 -42", "v hold ?" },{ KC_B, "+42 +2 -2 -42", "b hold !" },
            { KC_N, "+51 -51", "n hold ," },        { KC_M, "+52 -52", "m hold ." },
        };
        size_t i;
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            reset(); dn(t[i].key, 0); tick(300); up(t[i].key, 400);
            expect(t[i].name, t[i].want);
        }
    }

    /* --- rule 2: Space/Enter/Backspace tap or modifier ------------------- */
    reset(); dn(KC_SPACE, 0); up(KC_SPACE, 50);
    expect("tap space", "+57 -57");

    reset(); dn(KC_SPACE, 0); up(KC_SPACE, 2000);
    expect("space held alone 2 s then released is still space (keyd overload)", "+57 -57");

    reset(); dn(KC_ENTER, 0); up(KC_ENTER, 40);
    expect("tap enter", "+28 -28");

    reset(); dn(KC_BACKSPACE, 0); up(KC_BACKSPACE, 40);
    expect("tap backspace", "+14 -14");

    reset(); dn(KC_SPACE, 0); dn(KC_Q, 100); up(KC_Q, 150); up(KC_SPACE, 300);
    expect("space held + q tap -> Shift+q (Q), no space", "+42 +16 -16 -42");

    reset(); dn(KC_SPACE, 0); dn(KC_Q, 100); tick(400); up(KC_Q, 450); up(KC_SPACE, 500);
    expect("space held + q held -> Shift+Shift+3: one shift, #", "+42 +4 -4 -42");

    reset(); dn(KC_SPACE, 0); dn(KC_W, 100); tick(400); up(KC_W, 450); up(KC_SPACE, 500);
    expect("space held + w held -> Shift+1 (!), as keyd", "+42 +2 -2 -42");

    reset(); dn(KC_ENTER, 0); dn(KC_A, 100); up(KC_A, 150); up(KC_ENTER, 200);
    expect("enter held + a -> Ctrl+a", "+29 +30 -30 -29");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_A, 100); up(KC_A, 150); up(KC_BACKSPACE, 200);
    expect("backspace held + a (no action) -> Meta+a", "+125 +30 -30 -125");

    reset(); dn(KC_SPACE, 0); dn(KC_Q, 50); up(KC_SPACE, 80); up(KC_Q, 100);
    expect("rule 4: space released before q -> still Q", "+42 +16 -42 -16");

    reset(); dn(KC_SPACE, 0); dn(KC_Q, 50); up(KC_Q, 80); dn(KC_W, 120); up(KC_W, 140); up(KC_SPACE, 200);
    expect("shift stays for two letters", "+42 +16 -16 +17 -17 -42");

    reset(); dn(KC_Q, 0); dn(KC_SPACE, 50); up(KC_Q, 80); up(KC_SPACE, 100);
    expect("q pending then space: q tap, then space tap", "+16 -16 +57 -57");

    reset(); dn(KC_ENTER, 0); dn(KC_SPACE, 50); dn(KC_A, 100); up(KC_A, 120); up(KC_SPACE, 130); up(KC_ENTER, 140);
    expect("enter+space+a -> Ctrl+Shift+a", "+29 +42 +30 -30 -42 -29");

    reset(); dn(KC_SPACE, 0); dn(KC_ENTER, 50); up(KC_ENTER, 80); up(KC_SPACE, 100);
    expect("space held + enter tap -> Shift+Enter", "+42 +28 -28 -42");

    /* --- rule 5: Android action layer ------------------------------------ */
    reset(); dn(KC_BACKSPACE, 0); dn(KC_P, 100); up(KC_P, 900); up(KC_BACKSPACE, 1000);
    expect("Meta+p = power, down and up follow p, no Meta, no backspace", "+116 -116");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_I, 100); up(KC_I, 200); up(KC_BACKSPACE, 300);
    expect("Meta+i = volume up", "+115 -115");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_K, 100); up(KC_K, 200); dn(KC_K, 300); up(KC_K, 400); up(KC_BACKSPACE, 500);
    expect("Meta+k twice = volume down twice", "+114 -114 +114 -114");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_B, 100); up(KC_B, 200); up(KC_BACKSPACE, 300);
    expect("Meta+b = back", "+158 -158");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_H, 100); up(KC_H, 200); up(KC_BACKSPACE, 300);
    expect("Meta+h = home", "+172 -172");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_S, 100); up(KC_S, 200); up(KC_BACKSPACE, 300);
    expect("Meta+s = screenshot (SysRq)", "+99 -99");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_M, 100); up(KC_M, 200); up(KC_BACKSPACE, 300);
    expect("Meta+m = touchpad mode command, nothing typed", "CMD");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_P, 100); tick(1000); up(KC_P, 1100); up(KC_BACKSPACE, 1200);
    expect("an action key has no hold timeout (long power press)", "+116 -116");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_A, 100); up(KC_A, 150); dn(KC_P, 200); up(KC_P, 250); up(KC_BACKSPACE, 300);
    expect("Meta+a then p in one hold: Meta lifted before power", "+125 +30 -30 -125 +116 -116");

    reset(); dn(KC_P, 0); up(KC_P, 50);
    expect("p without Meta is still p", "+25 -25");

    reset(); dn(KC_BACKSPACE, 0); dn(KC_P, 100); up(KC_BACKSPACE, 150); up(KC_P, 200);
    expect("backspace released before p: power up still follows p", "+116 -116");

    reset(); dn(KC_SPACE, 0); dn(KC_BACKSPACE, 50); dn(KC_I, 100); up(KC_I, 150); up(KC_BACKSPACE, 200); up(KC_SPACE, 250);
    expect("space+backspace+i: action, no shift sent", "+115 -115");

    /* --- shutdown and capabilities -------------------------------------- */
    reset(); dn(KC_SPACE, 0); dn(KC_A, 50); dn(KC_W, 60);
    { kl_out o[KL_MAX_OUT]; append(o, kl_release_all(&st, o, KL_MAX_OUT)); }
    expect("release_all lifts everything held", "+42 +30 -30 -42");

    {
        uint16_t codes[128];
        int n, i, have_power = 0, have_meta = 0, have_sysrq = 0, have_q = 0;
        kl_default_config(&cfg);
        n = kl_output_codes(&cfg, codes, 128);
        for (i = 0; i < n; i++) {
            have_power |= codes[i] == KC_POWER;
            have_meta |= codes[i] == KC_LEFTMETA;
            have_sysrq |= codes[i] == KC_SYSRQ;
            have_q |= codes[i] == KC_Q;
        }
        expect_true("output codes include power, meta, sysrq, q",
                    have_power && have_meta && have_sysrq && have_q);
    }

    printf("%d passed / %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
