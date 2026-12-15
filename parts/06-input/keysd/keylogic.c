/* SPDX-License-Identifier: GPL-3.0-or-later */
/* keylogic.c -- pure key-timing logic for passport-keysd. See keylogic.h.
 *
 * Rules (each has a host test in test_keylogic.c):
 *  1. A KB_TIMEOUT key goes pending on press. Released before hold_ms: the
 *     letter (down, up). Still down at hold_ms: the hold symbol is sent as a
 *     complete press (down, up) at that moment, and the release sends nothing.
 *     A second key pressed while one is pending decides the first as a tap
 *     (its letter goes down then and up on its own release), as keyd's
 *     timeout() does when "another key is struck".
 *  2. A KB_OVERLOAD key released with no other key pressed since its press
 *     is its tap key (down, up), however long it was held (keyd overload()).
 *     When another key is pressed while it is down it becomes its modifier.
 *  3. Modifiers are sent lazily: only just before the output of a key that
 *     uses them. So holding Backspace and pressing an action key never sends
 *     Meta.
 *  4. Releasing an overload modifier while a letter is still pending decides
 *     the letter first, so Space-q released quickly in that order is 'Q'.
 *  5. While a Meta overload key is held, keys with a meta_action send that
 *     action instead (Android only: power, volume, back, home, screenshot,
 *     touchpad mode).
 */
#include "keylogic.h"
#include <string.h>

typedef struct {
    kl_out *out;
    int n, max;
} obuf;

static void put(obuf *b, kl_out_kind kind, uint16_t code, int32_t value)
{
    if (b->n < b->max) {
        b->out[b->n].kind = kind;
        b->out[b->n].code = code;
        b->out[b->n].value = value;
        b->n++;
    }
}

static void key_out(kl_state *st, obuf *b, uint16_t code, int down)
{
    if (code > KC_MAX)
        return;
    if (down) {
        if (st->out_down[code])
            return;
        st->out_down[code] = 1;
    } else {
        if (!st->out_down[code])
            return;
        st->out_down[code] = 0;
    }
    put(b, KO_KEY, code, down ? 1 : 0);
}

static void mod_hold(kl_state *st, obuf *b, uint16_t code)
{
    if (st->mod_users[code]++ == 0)
        key_out(st, b, code, 1);
}

static void mod_release(kl_state *st, obuf *b, uint16_t code)
{
    if (st->mod_users[code] == 0)
        return;
    if (--st->mod_users[code] == 0)
        key_out(st, b, code, 0);
}

static const kl_binding *bind_of(const kl_state *st, uint16_t code)
{
    return &st->cfg->bind[code];
}

/* Rule 3: every overload key that is down and already decided as a modifier
 * (KS_OV_HELD) gets its modifier sent now, if not yet. */
static void flush_modifiers(kl_state *st, obuf *b)
{
    int c;
    for (c = 0; c <= KC_MAX; c++) {
        if (st->ks[c] == KS_OV_HELD && !st->ov_mod_on[c]) {
            mod_hold(st, b, bind_of(st, (uint16_t)c)->mod_code);
            st->ov_mod_on[c] = 1;
        }
    }
}

/* Decide the pending timeout key as a tap: its letter goes down now. */
static void resolve_pending_tap(kl_state *st, obuf *b)
{
    int p = st->pending;
    if (p < 0)
        return;
    st->pending = -1;
    flush_modifiers(st, b);
    key_out(st, b, bind_of(st, (uint16_t)p)->tap_code, 1);
    st->ks[p] = KS_TAP_DOWN;
}

/* Another key went down: every pending overload key becomes a modifier. */
static void overloads_to_held(kl_state *st, uint16_t except)
{
    int c;
    for (c = 0; c <= KC_MAX; c++)
        if (c != except && st->ks[c] == KS_OV_PENDING)
            st->ks[c] = KS_OV_HELD;
}

/* Is a Meta overload key down (pending or held)? */
static int meta_layer_active(const kl_state *st)
{
    int c;
    for (c = 0; c <= KC_MAX; c++) {
        const kl_binding *bd = &st->cfg->bind[c];
        if (bd->kind == KB_OVERLOAD && bd->mod_code == KC_LEFTMETA &&
            (st->ks[c] == KS_OV_PENDING || st->ks[c] == KS_OV_HELD))
            return 1;
    }
    return 0;
}

/* Rule 5: an action key under Meta. The Meta modifier, if it was already
 * sent for an earlier key in the same hold, is lifted first. */
static void press_action(kl_state *st, obuf *b, uint16_t code)
{
    const kl_action *a = &st->cfg->meta_action[code];
    int c;

    resolve_pending_tap(st, b);
    overloads_to_held(st, code);
    for (c = 0; c <= KC_MAX; c++) {
        const kl_binding *bd = &st->cfg->bind[c];
        if (st->ks[c] == KS_OV_HELD && bd->mod_code == KC_LEFTMETA &&
            st->ov_mod_on[c]) {
            mod_release(st, b, KC_LEFTMETA);
            st->ov_mod_on[c] = 0;
        }
    }
    if (a->kind == KA_KEY) {
        key_out(st, b, a->code, 1);
        st->action_sent[code] = a->code;
        st->ks[code] = KS_ACTION_DOWN;
    } else {
        put(b, KO_CMD_TOUCHPAD_MODE, 0, 0);
        st->ks[code] = KS_DONE;
    }
}

static void press(kl_state *st, obuf *b, uint16_t code, uint64_t now)
{
    const kl_binding *bd = bind_of(st, code);

    if (st->ks[code] != KS_UP)
        return;                 /* a second down without an up: ignore */

    if (st->cfg->meta_action[code].kind != KA_NONE && meta_layer_active(st)) {
        press_action(st, b, code);
        return;
    }

    resolve_pending_tap(st, b);           /* rule 1: another key struck */
    overloads_to_held(st, code);          /* rule 2 */

    switch (bd->kind) {
    case KB_TIMEOUT:
        flush_modifiers(st, b);           /* rule 3: modifiers before this key */
        st->ks[code] = KS_PENDING;
        st->pending = code;
        st->pending_deadline = now + st->cfg->hold_ms;
        break;
    case KB_OVERLOAD:
        st->ks[code] = KS_OV_PENDING;
        st->ov_mod_on[code] = 0;
        break;
    default:
        flush_modifiers(st, b);
        key_out(st, b, code, 1);
        st->ks[code] = KS_PASS_DOWN;
        break;
    }
}

static void release(kl_state *st, obuf *b, uint16_t code)
{
    const kl_binding *bd = bind_of(st, code);

    switch (st->ks[code]) {
    case KS_PENDING:                       /* rule 1: tap */
        st->pending = -1;
        flush_modifiers(st, b);
        key_out(st, b, bd->tap_code, 1);
        key_out(st, b, bd->tap_code, 0);
        break;
    case KS_TAP_DOWN:
        key_out(st, b, bd->tap_code, 0);
        break;
    case KS_OV_PENDING:                    /* rule 2: tap */
        flush_modifiers(st, b);
        key_out(st, b, bd->tap_code, 1);
        key_out(st, b, bd->tap_code, 0);
        break;
    case KS_OV_HELD:
        resolve_pending_tap(st, b);        /* rule 4 */
        if (st->ov_mod_on[code]) {
            mod_release(st, b, bd->mod_code);
            st->ov_mod_on[code] = 0;
        }
        break;
    case KS_PASS_DOWN:
        key_out(st, b, code, 0);
        break;
    case KS_ACTION_DOWN:
        key_out(st, b, st->action_sent[code], 0);
        st->action_sent[code] = 0;
        break;
    case KS_DONE:
    case KS_UP:
    default:
        break;
    }
    st->ks[code] = KS_UP;
}

int kl_key(kl_state *st, uint16_t code, int value, uint64_t now_ms,
           kl_out *out, int max)
{
    obuf b = { out, 0, max };

    if (code > KC_MAX || value == 2)
        return 0;
    /* A deadline that passed before this event is applied first, so a late
     * call order (event read before the timer fired) gives the same result. */
    if (st->pending >= 0 && now_ms >= st->pending_deadline)
        b.n += kl_tick(st, now_ms, out, max);
    if (value)
        press(st, &b, code, now_ms);
    else
        release(st, &b, code);
    return b.n;
}

int kl_tick(kl_state *st, uint64_t now_ms, kl_out *out, int max)
{
    obuf b = { out, 0, max };
    const kl_binding *bd;
    int p = st->pending;

    if (p < 0 || now_ms < st->pending_deadline)
        return 0;
    bd = bind_of(st, (uint16_t)p);
    st->pending = -1;
    st->ks[p] = KS_DONE;
    flush_modifiers(st, &b);
    if (bd->hold_shift)
        mod_hold(st, &b, KC_LEFTSHIFT);
    key_out(st, &b, bd->hold_code, 1);
    key_out(st, &b, bd->hold_code, 0);
    if (bd->hold_shift)
        mod_release(st, &b, KC_LEFTSHIFT);
    return b.n;
}

uint64_t kl_next_deadline(const kl_state *st)
{
    return st->pending >= 0 ? st->pending_deadline : UINT64_MAX;
}

int kl_release_all(kl_state *st, kl_out *out, int max)
{
    obuf b = { out, 0, max };
    int c;

    for (c = 0; c <= KC_MAX; c++)
        if (st->out_down[c])
            key_out(st, &b, (uint16_t)c, 0);
    memset(st->ks, 0, sizeof st->ks);
    memset(st->mod_users, 0, sizeof st->mod_users);
    memset(st->ov_mod_on, 0, sizeof st->ov_mod_on);
    memset(st->action_sent, 0, sizeof st->action_sent);
    st->pending = -1;
    return b.n;
}

void kl_init(kl_state *st, const kl_config *cfg)
{
    memset(st, 0, sizeof *st);
    st->cfg = cfg;
    st->pending = -1;
}

static void tmo(kl_config *c, uint16_t key, uint16_t hold, int shift)
{
    c->bind[key].kind = KB_TIMEOUT;
    c->bind[key].tap_code = key;
    c->bind[key].hold_code = hold;
    c->bind[key].hold_shift = (uint8_t)shift;
}

static void ovl(kl_config *c, uint16_t key, uint16_t mod)
{
    c->bind[key].kind = KB_OVERLOAD;
    c->bind[key].tap_code = key;
    c->bind[key].mod_code = mod;
}

/* The upstream Debian defaults, line for line from
 * image/files/etc/keyd/default.conf (Blackberry-10-Linux-Passport 015cc4b4). */
void kl_default_config(kl_config *c)
{
    memset(c, 0, sizeof *c);
    c->hold_ms = 300;

    tmo(c, KC_Q, KC_3, 1);          /* # */
    tmo(c, KC_W, KC_1, 0);          /* 1 */
    tmo(c, KC_E, KC_2, 0);          /* 2 */
    tmo(c, KC_R, KC_3, 0);          /* 3 */
    tmo(c, KC_T, KC_9, 1);          /* ( */
    tmo(c, KC_Y, KC_0, 1);          /* ) */
    tmo(c, KC_U, KC_MINUS, 1);      /* _ */
    tmo(c, KC_I, KC_MINUS, 0);      /* - */
    tmo(c, KC_O, KC_EQUAL, 1);      /* + */
    tmo(c, KC_P, KC_2, 1);          /* @ */

    tmo(c, KC_A, KC_0, 0);          /* 0 */
    tmo(c, KC_S, KC_4, 0);          /* 4 */
    tmo(c, KC_D, KC_5, 0);          /* 5 */
    tmo(c, KC_F, KC_6, 0);          /* 6 */
    tmo(c, KC_G, KC_SLASH, 0);      /* / */
    tmo(c, KC_H, KC_SEMICOLON, 1);  /* : */
    tmo(c, KC_J, KC_SEMICOLON, 0);  /* ; */
    tmo(c, KC_K, KC_APOSTROPHE, 0); /* ' */
    tmo(c, KC_L, KC_APOSTROPHE, 1); /* " */

    tmo(c, KC_Z, KC_7, 0);          /* 7 */
    tmo(c, KC_X, KC_8, 0);          /* 8 */
    tmo(c, KC_C, KC_9, 0);          /* 9 */
    tmo(c, KC_V, KC_SLASH, 1);      /* ? */
    tmo(c, KC_B, KC_1, 1);          /* ! */
    tmo(c, KC_N, KC_COMMA, 0);      /* , */
    tmo(c, KC_M, KC_DOT, 0);        /* . */

    ovl(c, KC_SPACE, KC_LEFTSHIFT);
    ovl(c, KC_ENTER, KC_LEFTCTRL);
    ovl(c, KC_BACKSPACE, KC_LEFTMETA);

    /* Android-only action layer (Backspace held). Upstream's [meta] layer has
     * b = key bar and m = touchpad mode; Android has no key bar, so b is Back.
     * The rest replace the dead power and volume buttons (DESIGN.md). */
    c->meta_action[KC_P] = (kl_action){ KA_KEY, KC_POWER };
    c->meta_action[KC_I] = (kl_action){ KA_KEY, KC_VOLUMEUP };
    c->meta_action[KC_K] = (kl_action){ KA_KEY, KC_VOLUMEDOWN };
    c->meta_action[KC_B] = (kl_action){ KA_KEY, KC_BACK };
    c->meta_action[KC_H] = (kl_action){ KA_KEY, KC_HOMEPAGE };
    c->meta_action[KC_S] = (kl_action){ KA_KEY, KC_SYSRQ };
    c->meta_action[KC_M] = (kl_action){ KA_TOUCHPAD_MODE, 0 };
}

static void add_code(uint16_t *codes, int *n, int max, uint16_t code)
{
    int i;
    if (code == 0)
        return;
    for (i = 0; i < *n; i++)
        if (codes[i] == code)
            return;
    if (*n < max)
        codes[(*n)++] = code;
}

int kl_output_codes(const kl_config *cfg, uint16_t *codes, int max)
{
    int n = 0, c;

    add_code(codes, &n, max, KC_LEFTSHIFT);
    for (c = 0; c <= KC_MAX; c++) {
        const kl_binding *bd = &cfg->bind[c];
        if (bd->kind != KB_NONE) {
            add_code(codes, &n, max, bd->tap_code);
            add_code(codes, &n, max, bd->hold_code);
            add_code(codes, &n, max, bd->mod_code);
        }
        if (cfg->meta_action[c].kind == KA_KEY)
            add_code(codes, &n, max, cfg->meta_action[c].code);
    }
    return n;
}
