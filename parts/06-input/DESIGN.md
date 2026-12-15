<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 06: input — design

Date: 2026-12-10. Nothing here has run on a phone. Items only the phone can settle are marked
**PHONE-CONFIRM** with an id (T1, K1, ...), collected in the last section.

Sources are cited by path. `PK` = `upstream/passport-kernel` (Passport kernel clone, Linux 7.3.8 + Passport
commits), `PL` = `upstream/Blackberry-10-Linux-Passport` (015cc4b4), `B2D` = `upstream/bb2droid` (c9880b87),
`AOSP` = android-12.1.0_r27 on android.googlesource.com (read 2026-12-10).

## 1. Input devices on the kernel side

| Device | Driver (source) | Name Android sees | Bus / id | Events |
|---|---|---|---|---|
| 29-key keyboard | `qcom,pm8941-keypad`, `CONFIG_KEYBOARD_QCOM_SPMI=m` (`PK/drivers/input/keyboard/qcom-spmi-keypad.c`, a Passport commit) | `qcom-spmi-keypad` (line 449), phys `qcom-spmi-keypad/input0` | vendor 0001, product 0001, version 0001 (lines 451-453) | `EV_KEY` with the codes of the dts keymap; `EV_MSC MSC_SCAN` (line 223); no `EV_REP` because the dts sets `linux,keypad-no-autorepeat` (lines 464-467) |
| Display touch | rmi4 F12, i2c 0x67 (`PL/launcher/dts/qcom-msm8974pro-blackberry-passport.dts` `touchscreen@67`; `PK/drivers/input/rmi4/`) | `Synaptics <F01 product ID>` (`rmi_driver.c` `rmi_driver_set_input_name`): ID **PHONE-CONFIRM T2** | `BUS_RMI`, vendor 06cb (`SYNAPTICS_VENDOR_ID`), product 0 (upstream keyd comment "06cb:0000") | `ABS_MT_*` (position, pressure, touch major/minor, orientation, tool type), slots with `INPUT_MT_DIRECT` (`rmi_2d_sensor.c` 160-196) |
| Keyboard touch surface | rmi4 F11 or F12 (which one is unread: dts lists both), i2c 0x20 on BLSP2 QUP3, `syna,sensor-type = <2>` | `Synaptics 60384` (upstream `passport-touchpadd-start` and `test_touchpad_conf.py`): **PHONE-CONFIRM T1** | `BUS_RMI`, 06cb:0000 | `ABS_MT_*` with `INPUT_MT_POINTER` (sensor type touchpad); range about X 0..3232, Y 41..906 (upstream `main.c` fallback values) |
| Power key | `launcher/modules/kpwr-poll` (out of tree, read-only, polls PM8941 `PON_RT_STS` every 100 ms) | `kpwr-poll`, phys `kpwr-poll/input0` | `BUS_HOST` | `EV_KEY KEY_POWER`. Dead button on the user's phone: never fires there |

Keypad matrix (dts `keypad@a800`, `linux,keymap`): row 0 Z X C V Space (44 45 46 47 57), row 1 A S D F G
(30-34), row 2 Q W E R T (16-20), row 3 Y U I O P (21-25), row 4 H J K L Backspace (35-38, 14), row 5 B N M Enter
(48 49 50 28).

Module loading: both drivers are modules that upstream loads late on purpose (`PL/image/files/etc/systemd/system/
passport-late-input.service`: "a boot-time load reset the phone"; 30 s after multi-user the keypad, 10 s later
`rmi_i2c`; both blacklisted for coldplug in `etc/modprobe.d`). Android keeps that order and those gaps, counted
from `sys.boot_completed` (`keysd/passport-input-modules.sh`). Consequence: **the touch screen also starts only
about 40 s after boot completes**, because the display touch is the same rmi4 module. The loader starts the two
daemons when it is done.

`CONFIG_INPUT_PM8941_PWRKEY=m` (mainline `pm8941-pwrkey`) exists in `passport_defconfig`, but upstream uses
`kpwr-poll`; this part follows upstream and does not load `pm8941-pwrkey`.

## 2. Tap for letter, hold for symbol: how, in Android

The keyboard has letters, Space, Enter and Backspace only. Upstream Debian uses keyd: `timeout(letter, 300,
symbol)` and `overload(modifier, key)`. Three ways to get this in Android:

| | Key character map alone | Input method (IME) | Small uinput daemon (keyd-like) |
|---|---|---|---|
| Can it time a hold? | No. A `.kcm` maps (key, modifier state) to a character; there is no time in the format (AOSP `key-character-map-files`: properties are `label`, `base`, modifier combinations, `fallback`, `none`) | Yes, `KeyEvent` times and long-press tracking | Yes |
| Where it works | — | Only where a text field is focused and the IME is bound: not in the launcher, games, terminal apps that read raw keys, or for app shortcuts | Everywhere: it sits below Android, which just sees a normal keyboard |
| Space/Enter/Backspace as Shift/Ctrl/Meta | A `.kcm` cannot make a tap differ from a hold either | Only inside the IME's text | Yes, system-wide, so Ctrl+C, Meta shortcuts, Shift+click work in every app |
| Power, volume, back, home from the keyboard | `.kl` can rename a key, but not as a chord with a held key | An IME cannot inject `KEYCODE_POWER` (needs the signature permission `INJECT_EVENTS`) | Yes: it sends `KEY_POWER` etc. on its virtual device |
| Same behaviour as Debian | — | Re-implemented in Java, separately | Same rules as keyd, and its default table is the Debian table (test checks every row) |
| Cost | — | An app, IME settings; replaces the user's choice of on-screen keyboard | A native daemon, an SELinux domain, `/dev/uinput` |
| Failure mode | — | — | If it dies, the kernel drops its grab and the raw keypad types plain letters (fallback `.kl`) |

**Choice: a small uinput daemon, `passport-keysd`** (`keysd/`). The decisive points: it is the only option that
works outside text fields, it is the only one that can give the dead power and volume buttons a replacement
(section 5), and it reproduces the Debian behaviour with the same table. bb2droid's Classic needed none of this
(its keys have an Alt key, so its `.kcm` alt layer was enough: `B2D/devices/classic/android/device/keylayout/
PM8922_keypad.kcm`); its key-mapping app (`keysapp`) remaps special keys through kernel sysfs, which the Passport
driver does not have.

Why not build keyd itself: keyd is larger (config parser, IPC socket, layers, macros) for a 29-key table, and the
Android-only action layer would be a patch to it anyway. `passport-keysd` is about 800 lines of C with the pure logic split
from device I/O, in the shape of upstream's `touchpadd` (`gesture.c` pure, `main.c` I/O, `test_gesture.c` host
tests).

How it works:

- At start it finds the input device named `qcom-spmi-keypad`, creates a uinput keyboard `passport-keys` (vendor
  and product 0 so Android picks its files by name; `AOSP libs/input/InputDevice.cpp`
  `getInputDeviceConfigurationFilePathByDeviceIdentifier` tries Vendor/Product names only when
  `vendor != 0 && product != 0`), then takes an exclusive grab (`EVIOCGRAB`) of the keypad. Grab last, so the
  keypad never goes silent before the replacement exists.
- Every key event goes through `keylogic.c` with its kernel time stamp (`EVIOCSCLOCKID` monotonic); a `poll`
  timeout fires the 300 ms hold deadline. The rules, each with host tests (`keysd/test_keylogic.c`):
  1. Letter released before 300 ms: the letter. Still down at 300 ms: the symbol, sent as a complete press at that
     moment (with Shift if the symbol needs it); its release sends nothing. Another key pressed while one is
     undecided decides the first as its letter (keyd's "another key is struck"), so fast typing loses nothing.
  2. Space/Enter/Backspace released with no other key pressed meanwhile: Space/Enter/Backspace, however long
     held (keyd `overload`). Pressed with another key: Shift/Ctrl/Meta for that key.
  3. Modifiers are sent lazily, just before the key that uses them; so Backspace+P never sends Meta.
  4. A modifier released while a letter is still undecided decides the letter first: Space-q released quickly in
     that order still gives Q.
  5. Backspace held + an action key sends the action (section 5) instead of Meta+key.
- One difference from keyd, on purpose: keyd holds the symbol down until the key is released; here it is pressed
  and released at the deadline. Android's dispatcher repeats any held key by itself (`AOSP
  services/inputflinger/dispatcher/InputDispatcher.cpp`: "Synthesize a key repeat if appropriate";
  `EventHub.cpp` turns kernel repeat off: "we handle it ourselves"), so a held `#` would become `###...`.
- The hold time is `persist.vendor.passport.hold_ms` (default 300), passed on the command line by init.
- Android sees an ordinary internal full keyboard: `keylayout/passport-keys.kl` (Generic.kl names for every code
  the daemon can send), `keychars/passport-keys.kcm` (`type FULL`, US symbols on Shift, blocks as
  `AOSP frameworks/base/data/keyboards/Generic.kcm`), `idc/passport-keys.idc`.
- The raw keypad keeps fallback files (`qcom-spmi-keypad.kl/.kcm/.idc`): letters, Space, Enter, Backspace, `type
  ALPHA`. Android still opens the raw keypad (it is not in the excluded list), but receives nothing from it while
  the grab holds. File names: the keypad's ids are 0001:0001, so Android first looks for
  `Vendor_0001_Product_0001*.kl`; AOSP's `data/keyboards` has none at that tag, and part 04 must make sure the
  LineageOS tree adds none (**K1**).

An on-screen keyboard: with a hardware keyboard attached Android hides the IME unless "Show virtual keyboard"
(`Settings.Secure.SHOW_IME_WITH_HARD_KEYBOARD`) is on. The Passport needs the on-screen keyboard for what the
Debian key bar gave (Esc, Tab, arrows, brackets): request to part 04 to default that setting to 1.

## 3. Space, Enter, Backspace held

Space = Shift, Enter = Ctrl, Backspace = Meta when held with another key; their own key when tapped (rule 2).
Combinations add up (Enter+Space+a = Ctrl+Shift+a, tested). Android meaning of the results:

- Shift+letter: capital; Shift on a hold: `#` stays `#` (Shift+Shift+3), `1` becomes `!` (as keyd).
- Ctrl+letter: app shortcuts (Ctrl+C/V/X/A/Z in text fields, Ctrl+Backspace deletes a word: `AOSP
  core/java/android/text/method/BaseKeyListener.java`, `isCtrlActive` → `deleteUntilWordBoundary`).
- Ctrl+Space: language switch (`Generic.kcm` `ctrl: fallback LANGUAGE_SWITCH`, copied into passport-keys.kcm).
- Meta+letter: Android's own Meta shortcuts, except the action keys of section 5.

Like Debian, Backspace does not repeat when held (it becomes Meta), so deleting many characters is a repeated tap
or the touchpad's delete-word swipe.

## 4. Touchpad: scroll and cursor

The keyboard surface runs upstream's own daemon, `passport-touchpadd`, copied **unchanged** (`touchpadd/`,
`NOTICE.md`): `gesture.c` is pure C11 and its 147 host tests pass; `main.c` uses libc and Linux evdev/uinput only.
Rewriting 1000 lines of tuned, tested gesture logic would only add bugs; every Android difference is a
command-line option in `touchpadd/passport-touchpadd-start.sh`:

| Option | Why |
|---|---|
| `--scroll-mode drag` (upstream's default too) | A scroll becomes one finger dragging on the virtual touchscreen `passport-touchpadd-touch`. Android then scrolls the view under that point and flings it on lift with its own velocity tracker: BB10 feel without any pointer. The other mode (`pad`) relies on libinput's two-finger touchpad scrolling, which Android does not have |
| `--keys <passport-keys event node>` | Typing guard: no scroll or tap right after a key (upstream used keyd's virtual keyboard; ours is `passport-keys`) |
| `--bar-cmd ""` | No key bar on Android: the double-tap over Enter does nothing |
| `--swipe-undo 0` | Upstream's undo swipe sends Ctrl+Z, but `main.c` `setup_uinput` declares no `KEY_Z` on its device, so the kernel drops the Z and only Ctrl arrives. Off until fixed upstream (REPORT, requests) |
| `--state-file /data/vendor/passport/touchpadd.mode` | `/run` does not exist on Android |

Gestures in Android (phone mode, the start mode):

| Gesture | Daemon sends | Android does |
|---|---|---|
| Slide one finger | finger drag on `passport-touchpadd-touch` (vertical: lands at x 720, y 1250 or 900; horizontal: y 400) | scrolls the view at that screen point, flings on lift |
| Tap, tap, touch-hold-slide | arrow keys on `passport-touchpadd` | moves the text cursor (DPAD arrows in text fields) |
| Fast long swipe left | Ctrl+Backspace | deletes the word before the cursor (BaseKeyListener, above) |
| Three-finger tap, or Backspace+M | mode toggle | phone ↔ mouse |

Mouse mode: relative motion, clicks and wheel steps. `passport-touchpadd` has `REL_X/REL_Y` and `BTN_LEFT`, so
Android shows a mouse arrow (`idc/passport-touchpadd.idc`, `cursor.mode = pointer`). Wheel steps, however, go out on
upstream's second device `passport-touchpadd-abs` (`main.c`: `emit(w ? o->abs_fd : o->ufd, ...)`), which has
absolute X/Y and buttons but no `BTN_TOUCH` and no relative axes. By my reading of EventHub's classification (not
re-read for this part) Android gives such a device no class and ignores it, so **mouse-mode two-finger scrolling
probably does nothing on Android** (**T4**). Phone mode does not use that device.

The pad-mode device `passport-touchpadd-pad` is listed in `configs/excluded-input-devices.xml` so Android does not
classify it as a second touch pad (`AOSP EventHub.cpp` `openDeviceLocked` closes a device whose name is in the
list). The raw surface `Synaptics 60384` is not excluded: grabbed, it sends Android nothing; if the daemon dies it
becomes a pointer (`idc/Synaptics_60384.idc`: `touch.deviceType = pointer`, `touch.gestureMode = pointer`; one finger
moves an arrow, two scroll).

Will drag mode's virtual touchscreen go to the right display, and does a drag beyond touch slop never click the
thing under it? Both are standard Android touch behaviour; neither is tried (**T3**).

## 5. Screen on, screen off and power off without the power key

The power button is dead on the user's phone (`HANDOFF.md`, "This phone"), so:

| Need | How | Source |
|---|---|---|
| Wake the screen | Tap **Space** or **Enter**. Their lines in `passport-keys.kl` carry `WAKE`; for an internal device Android wakes only on keys with that flag (`AOSP KeyboardInputMapper.cpp`: the automatic wake flag is added only when `getDeviceContext().isExternal()`); `WAKE` is a valid flag label (`AOSP libs/input/InputEventLabels.cpp`, `FLAGS_SEQUENCE`: VIRTUAL, FUNCTION, GESTURE, WAKE) | `keylayout/passport-keys.kl` |
| Screen off / lock | **Backspace+P**: `KEY_POWER` down and up follow P, so a short press is a power-key press | `keysd/keylogic.c` |
| Power menu (power off, restart) | **Backspace+P held** about half a second (Android's power long-press), or Quick Settings → power icon (Android 12 shade) | — |
| Power off ends in BB10 | Part 02's `on shutdown` → `mb-end-android` | `parts/02-boot-glue` |

Letters do not wake (pocket presses). Wake happens on key release, because Space/Enter reach Android only when
tapped. Whether the screen can be turned off and on at all is part 05's question: upstream lists "screen blank and
wake" as not working under Debian. Until part 05 shows the panel comes back, the screen timeout should stay off
(request to part 04/05), or wake is moot. Android also turns the screen off on its own timeout; with a broken
panel wake that would leave the phone dark, so this matters.

On Passports with a working button, `kpwr-poll` sends `KEY_POWER` (`keylayout/kpwr-poll.kl`); presses shorter than
its 100 ms poll can be missed.

## 6. Volume without volume keys

**Backspace+I** = volume up, **Backspace+K** = volume down (I above K on the keyboard). Down and up follow the key,
so holding repeats through Android's own key repeat. The on-screen volume panel and Quick Settings sliders work as
usual. Screenshot (normally Power+Volume down): **Backspace+S** sends `KEY_SYSRQ` (`KEYCODE_SYSRQ`); that Android 12
takes a screenshot on it is from memory, not re-read (**K3**).

## 7. Files for part 04

| File | Install as |
|---|---|
| `keysd/` (Android.bp: `passport-keysd`, `passport-input-modules.sh`, test `passport-keysd-test`; `init.passport.input.rc` via `init_rc`) | `device/blackberry/passport/input/keysd`; add both binaries to `PRODUCT_PACKAGES` |
| `touchpadd/` (Android.bp: `passport-touchpadd`, `passport-touchpadd-start.sh`, test `passport-touchpadd-test`) | `device/blackberry/passport/input/touchpadd`; add both to `PRODUCT_PACKAGES` |
| `keylayout/*.kl` | `$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/` |
| `keychars/*.kcm` | `$(TARGET_COPY_OUT_VENDOR)/usr/keychars/` |
| `idc/*.idc` (not the `.template`) | `$(TARGET_COPY_OUT_VENDOR)/usr/idc/` |
| `configs/excluded-input-devices.xml` | `$(TARGET_COPY_OUT_VENDOR)/etc/excluded-input-devices.xml` (merge with others) |
| `sepolicy/` | `BOARD_VENDOR_SEPOLICY_DIRS` |
| Kernel modules `qcom-spmi-keypad.ko`, `rmi_core.ko`, `rmi_i2c.ko`, `kpwr-poll.ko` with `modules.dep` | `/vendor/lib/modules` (part 02's layout) |

## 8. PHONE-CONFIRM list

| Id | What to check on the phone | How |
|---|---|---|
| K1 | No `Vendor_0001_Product_0001*.kl/.kcm/.idc` in the built image overrides the keypad files | `ls /system/usr/keylayout /vendor/usr/keylayout \| grep 0001` |
| K2 | `passport-keys` is listed as a built-in alphabetic keyboard using our files | `dumpsys input` (KeyLayoutFile, KeyCharacterMapFile, Keyboard type) |
| K3 | Backspace+S takes a screenshot; Backspace+P short/long = screen off / power menu; Backspace+I/K = volume | try |
| K4 | Space/Enter wake the screen (needs part 05's panel off/on) | screen off, tap Space |
| K5 | The late module load (30 s + 10 s after boot) does not reset the phone under Android either | boot log on the FAT partition (part 02) |
| T1 | The keyboard surface is named exactly `Synaptics 60384` | `getevent -i` |
| T2 | Name of the display touch; whether it needs any idc setting | `getevent -i`, then copy `idc/touchscreen.idc.template` |
| T3 | Drag-mode scrolling scrolls lists and web pages and never clicks; fling feel | try in Settings and the browser |
| T4 | Mouse-mode wheel (two fingers) reaches Android; expected not to | try in mouse mode |
| T5 | SELinux denials of `passport_input` in permissive mode | `dmesg \| grep passport_input` |
