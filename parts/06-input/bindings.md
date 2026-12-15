<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Default key bindings (Android), matched against upstream Debian

Sources: upstream README "Default key bindings" (tables a, b) and `image/files/etc/keyd/default.conf`,
Blackberry-10-Linux-Passport 015cc4b4 (`image/src/passport-keys/layout.py` has the key geometry only, no bindings).
In Android the table lives in `keysd/keylogic.c`, `kl_default_config`; `keysd/test_keylogic.c` checks every row.

## (a) Letters: tap = letter, hold 300 ms = number or symbol

| Key | Tap | Hold | keyd line | Android sends on hold |
|---|---|---|---|---|
| q | q | # | `timeout(q, 300, S-3)` | Shift+3 |
| w | w | 1 | `timeout(w, 300, 1)` | 1 |
| e | e | 2 | `timeout(e, 300, 2)` | 2 |
| r | r | 3 | `timeout(r, 300, 3)` | 3 |
| t | t | ( | `timeout(t, 300, S-9)` | Shift+9 |
| y | y | ) | `timeout(y, 300, S-0)` | Shift+0 |
| u | u | _ | `timeout(u, 300, S-minus)` | Shift+Minus |
| i | i | - | `timeout(i, 300, minus)` | Minus |
| o | o | + | `timeout(o, 300, S-equal)` | Shift+Equals |
| p | p | @ | `timeout(p, 300, S-2)` | Shift+2 |
| a | a | 0 | `timeout(a, 300, 0)` | 0 |
| s | s | 4 | `timeout(s, 300, 4)` | 4 |
| d | d | 5 | `timeout(d, 300, 5)` | 5 |
| f | f | 6 | `timeout(f, 300, 6)` | 6 |
| g | g | / | `timeout(g, 300, slash)` | Slash |
| h | h | : | `timeout(h, 300, S-semicolon)` | Shift+Semicolon |
| j | j | ; | `timeout(j, 300, semicolon)` | Semicolon |
| k | k | ' | `timeout(k, 300, apostrophe)` | Apostrophe |
| l | l | " | `timeout(l, 300, S-apostrophe)` | Shift+Apostrophe |
| z | z | 7 | `timeout(z, 300, 7)` | 7 |
| x | x | 8 | `timeout(x, 300, 8)` | 8 |
| c | c | 9 | `timeout(c, 300, 9)` | 9 |
| v | v | ? | `timeout(v, 300, S-slash)` | Shift+Slash |
| b | b | ! | `timeout(b, 300, S-1)` | Shift+1 |
| n | n | , | `timeout(n, 300, comma)` | Comma |
| m | m | . | `timeout(m, 300, dot)` | Period |

## (b) Space, Enter, Backspace

| Key | Tap | Held with another key | keyd line |
|---|---|---|---|
| Space | space | Shift | `overload(shift, space)` |
| Enter | Enter | Ctrl | `overload(control, enter)` |
| Backspace | Backspace | Meta, and the Android action layer below | `overload(meta, backspace)` |

## (c) Backspace held + key (Android action layer)

| Shortcut | Debian | Android | Why it differs |
|---|---|---|---|
| Backspace + b | show/hide the key bar | Back | Android has no key bar; the keyboard has no Esc/Back key |
| Backspace + m | touchpad phone/mouse mode | touchpad phone/mouse mode (SIGUSR1 to passport-touchpadd) | same |
| Backspace + p | Meta+p | Power (follows p: short = screen off/on, long = power menu) | power button dead on the user's phone |
| Backspace + i | Meta+i | Volume up | volume buttons dead |
| Backspace + k | Meta+k | Volume down | volume buttons dead |
| Backspace + h | Meta+h | Home | no Home key |
| Backspace + s | Meta+s | Screenshot (SysRq) | Power+Volume-down chord impossible |
| Backspace + any other letter | Meta+letter | Meta+letter (Android's own Meta shortcuts) | same |

## (d) Behaviour differences from keyd (deliberate)

| | keyd (Debian) | passport-keysd (Android) | Reason |
|---|---|---|---|
| Hold symbol | pressed at 300 ms, released with the key | pressed and released at 300 ms | Android's InputDispatcher repeats held keys (InputDispatcher.cpp synthesizeKeyRepeatLocked); a held symbol would repeat. BB10 gives one symbol |
| Key bar, Meta+b | toggles wvkbd bar | Back | no bar on Android (the on-screen keyboard and nav bar take its place) |
| Touchpad undo swipe | Ctrl+Z (but see REPORT: the Z is never declared on upstream's uinput device) | off (`--swipe-undo 0`) | would send a bare Ctrl |
| Settings app | Passport Keys app edits bindings and hold time | hold time only (`persist.vendor.passport.hold_ms`); bindings compiled in | an Android settings app is later work |
