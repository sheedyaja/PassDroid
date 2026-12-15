# Part 06: input — brief

Depends on part 04 and milestone M2.

## Goal
Touch screen, the 29-key physical keyboard, the capacitive touchpad on the keyboard, and the power key work in Android.

## Inputs
- Kernel side: PM8941 keypad driver, rmi4 touch, `launcher/modules/kpwr-poll` (power key by polling), all in the upstream Passport repos.
- Debian side, for the behaviour to match: `upstream/Blackberry-10-Linux-Passport/image/src/passport-keys/`, `image/src/touchpadd/` (gesture design in `SCROLL-DESIGN.md`), `image/files/etc/keyd/default.conf`, README "Default key bindings" (tap for letter, hold for symbol; Space, Enter, Backspace as Shift, Ctrl, Meta when held).
- Android side templates: `upstream/bb2droid/devices/classic/android/device/` key layouts, key character maps and the key-mapping app (`keysapp`).

## Deliverables
`.kl`, `.kcm` and `.idc` files; a decision on how hold-for-symbol is done in Android (key character map, an input method, or a small daemon); touchpad as scroll and cursor device; `REPORT.md`.

## Done when
Typing letters, numbers and symbols, scrolling with the touchpad, and screen on and off with the power key work on the phone.
