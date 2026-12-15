# Part 06: input — report
Date: 2026-12-10   Worked by: coding agent, side session of the coordinator

## Summary

The design and all files for input on Android are written; nothing has run on a phone or in an Android build.
An earlier agent had left only `BRIEF.md` in this folder, so there was nothing to keep or replace.

- Hold for symbol is done by a new small uinput daemon, `passport-keysd`. It grabs the keypad and runs keyd's
  `timeout`/`overload` rules with the upstream Debian table. Space, Enter and Backspace work as Shift, Ctrl and
  Meta when held. A key character map can't time a hold. An input method works only inside text fields and can't
  send power or volume. DESIGN.md §2 has the full comparison.
- While Backspace is held, a few keys do Android jobs: P is power (screen off, or the power menu when held),
  I and K are volume up and down, B is Back, H is Home, S is a screenshot, and M switches the touchpad mode. This
  replaces the dead power and volume buttons. Tapping Space or Enter wakes the screen (`WAKE` in the `.kl`).
- The touchpad runs upstream's `passport-touchpadd`, copied byte-for-byte. All the Android differences are
  options in its start script. Drag scrolling is used, so Android's own fling follows a scroll.
- Upstream loads the keypad and touch drivers late because "a boot-time load reset the phone". That is kept:
  the keypad loads 30 s after boot completes and `rmi_i2c` 10 s after that. So the **touch screen also starts
  about 40 s after boot**, as it does under Debian.
- If either daemon dies, the kernel releases its grab and fallback files take over: plain letters on the keypad,
  and the touch surface as a pointer.

## Deliverables

| File | What |
|---|---|
| `DESIGN.md` | Kernel devices (driver, name, ids, events, sources); comparison of the three ways to do hold for symbol, and the choice; modifiers; touchpad; wake and power off; volume; install table for part 04; list of things only the phone can confirm |
| `bindings.md` | Default bindings next to upstream keyd, line for line, and the deliberate differences |
| `kernel-requests.md` | Requests to parts 01 and 02 (and 04) |
| `keysd/keylogic.[ch]` | Pure key timing logic: no I/O, time passed in |
| `keysd/main.c` | Device side: find by name, `EVIOCGRAB`, uinput `passport-keys`, poll with the deadline, SIGUSR1 to the touchpad daemon for Backspace+M |
| `keysd/test_keylogic.c`, `keysd/Makefile` | Host test: 68 checks, including every default symbol |
| `keysd/Android.bp` | `passport-keysd`, `passport-input-modules.sh`, host test `passport-keysd-test` |
| `keysd/init.passport.input.rc` | Late module load after boot, then start both daemons; hold time from `persist.vendor.passport.hold_ms` |
| `keysd/passport-input-modules.sh` | Upstream's late-load timing (30 s, keypad; 10 s, `rmi_i2c`; then `kpwr-poll`) |
| `touchpadd/{gesture.c,gesture.h,main.c,test_gesture.c,Makefile}` | Upstream copies, unchanged (`cmp` checked) |
| `touchpadd/NOTICE.md`, `Android.bp`, `passport-touchpadd-start.sh` | Origin and licence; Android build; Android start options |
| `keylayout/qcom-spmi-keypad.kl`, `keychars/qcom-spmi-keypad.kcm`, `idc/qcom-spmi-keypad.idc` | Raw keypad, used only when the daemon is down |
| `keylayout/passport-keys.kl`, `keychars/passport-keys.kcm`, `idc/passport-keys.idc` | The keyboard Android types with |
| `keylayout/kpwr-poll.kl` | Power key, for Passports whose button works |
| `idc/Synaptics_60384.idc` | Raw touch surface as a pointer, used only when the daemon is down |
| `idc/passport-touchpadd-touch.idc`, `idc/passport-touchpadd.idc` | The touchpad daemon's virtual touchscreen (scrolling) and its key/mouse device |
| `idc/touchscreen.idc.template` | Display touch; its name is unknown until the phone shows it |
| `configs/excluded-input-devices.xml` | Hides the unused pad-mode virtual device from Android |
| `sepolicy/passport_input.te`, `file_contexts`, `NOTES.md` | Draft vendor domain for both daemons, with what to check |

Licences: our files are GPL-3.0-or-later, the licence of the upstream Passport files they adapt (keyd table,
touchpad start script). The touchpadd copies keep their GPL-3.0-or-later headers. Ideas taken from bb2droid
(Apache-2.0) are credited in comments; no bb2droid text was copied beyond the excluded-devices XML layout.

## What was run

| Command | Where | Result |
|---|---|---|
| `make -C keysd test` (Apple clang 21, `-Wall -Wextra -pedantic`) | this Mac | `68 passed / 0 failed`, no warnings |
| `CFLAGS=-Werror make daemon test` with gcc, then `clang -Werror -fsyntax-only main.c keylogic.c` | local Docker image `passport-kbuild:trixie` (Linux, already on the Mac, `--network none`) | daemon builds against Linux uinput/evdev headers; `68 passed / 0 failed`; clang OK |
| `make all && ./test_gesture` on the touchpadd copies | same image | builds; `147 passed / 0 failed` |
| `cmp` of the five touchpadd files against upstream | this Mac | identical |
| Check that every code `kl_output_codes` can send has a line in `passport-keys.kl`, and every character key there has a `.kcm` block | this Mac (one-off script, not shipped) | no gaps either way |
| `sh -n` on both shell scripts | this Mac | syntax OK |

AOSP facts were read from android.googlesource.com at tag android-12.1.0_r27 and from source.android.com; the
citations are in DESIGN.md.

## Not verified

- **Nothing has run on a phone or in an Android build.** Passing host tests say nothing about the phone.
- The daemons were not built for Android. That means no bionic, no armv7, no Soong. `Android.bp`, the rc file and
  the SELinux policy are untested drafts. The `${prop:-default}` expansion in the rc `service` line is from memory
  of Android init, not re-read.
- Device names `Synaptics 60384` (T1) and the display touch name (T2) come from upstream files, not from this
  phone.
- From memory, not re-read for this part: that `/dev/uinput` is labelled `uhid_device`; that `KEYCODE_SYSRQ`
  takes a screenshot in Android 12 (K3); and that EventHub ignores `passport-touchpadd-abs`, which would mean
  mouse-mode two-finger scrolling does nothing (T4).
- Whether text fields undo on Ctrl+Z was not confirmed. TextView's shortcut code was not readable; nothing here
  depends on it now.
- Wake by Space/Enter depends on part 05 getting the panel off and on. Under Debian that does not work yet.
- The keyd comparison is against keyd's documented behaviour as upstream uses it. keyd itself was not run.

## Open questions

- Should letters wake the screen too? For now only Space, Enter and Backspace+P do, to avoid presses in a
  pocket waking it. The user decides.
- Are the Backspace-layer letters (P, I, K, B, H, S, M) wanted? They are one table in `kl_default_config`. An
  Android settings app to change bindings, like upstream's Passport Keys, is not written.
- Which on-screen keyboard should stand in for the Debian key bar (Esc, Tab, arrows, brackets)? That is part 04's
  or the user's choice.
- Mouse-mode scrolling on Android (T4) would need a small change to upstream `main.c`: send wheel steps on the
  relative device. Should that be made here as a recorded diff, or upstream?

## Requests to other parts

- **Part 01:** keep `UINPUT=y`, `EVDEV=y`, `KEYBOARD_QCOM_SPMI=m`, `RMI4_CORE/RMI4_I2C=m`, `RMI4_F11/F12=y`; build
  `kpwr-poll` against the Android kernel (`kernel-requests.md`).
- **Part 02:** make sure nothing loads `qcom-spmi-keypad`, `rmi_core` or `rmi_i2c` early (ramdisk, coldplug,
  `modules.load`). Part 06 loads them late, as upstream does.
- **Part 04:** install the files as in DESIGN.md §7. Add `passport-keysd`, `passport-input-modules.sh`,
  `passport-touchpadd` and `passport-touchpadd-start.sh` to `PRODUCT_PACKAGES`. Put the four modules and their
  `modules.dep` in `/vendor/lib/modules`. Merge `excluded-input-devices.xml`. Make sure no
  `Vendor_0001_Product_0001*` input file is added (K1). Default `Settings.Secure.SHOW_IME_WITH_HARD_KEYBOARD`
  to 1, so the on-screen keyboard shows with the hardware keyboard attached.
- **Part 05:** say whether the panel survives screen off and on. Until it does, part 04 should keep the screen
  timeout off, or the phone goes dark with no way back.
- **Upstream (Passport Linux), for the record:** `image/src/touchpadd/main.c` `setup_uinput` declares no
  `KEY_Z`, so the Ctrl+Z undo swipe probably sends Ctrl alone under Debian too. Adding `KEY_Z` to `keys[]` would
  fix it. The start script here sets `--swipe-undo 0` until then.
