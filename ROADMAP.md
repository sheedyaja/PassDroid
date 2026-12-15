# Roadmap (2026-12-12)

Android (LineageOS 19.1, Android 12L) on the BlackBerry Passport, started from BB10 through the Passport Linux hand-off.
Goal set by the user: **light and good, speed and heat first; Google apps stay.**
**Priority (user, 2026-12-12): VoLTE calls and the camera.** Only the minimum of phase 1 (1.1-1.3) comes before them;
phases 3 and 4 then run side by side, and the rest of phases 1 and 2 fill the gaps (2.6 microphone is part of the call track). The first plan (milestones M0-M6, done up
to M4) is kept in `docs/ROADMAP-2026-12-10.md`. Current state and logs: `HANDOFF.md`. Rules: `AGENTS.md`.

## Where we are

| Works | Partly | Not yet |
|---|---|---|
| Boot from BB10 to launcher, 4 cores, GPU at 60 fps | Sound: speaker plays (manual load per boot) | Microphone, earpiece, headset |
| Touch, keyboard, touchpad, Wi-Fi, adb | Stability: silent freezes/resets, cause unknown | Mobile data, SMS, calls, VoLTE |
| Google apps, Play Store | Battery: charging may stay off; no sleep | Camera |
| Return to BB10 | Video: YouTube crashes the display (YV12) | Vibrator, sensors, LED, GPS, Bluetooth audio |

## Phase 1: stable and cool (1.1-1.3 first: calls and camera cannot be tested on a phone that freezes)

| # | Task | Done when | Risk / gate |
|---|---|---|---|
| 1.1 | Kernel v0.3 (zImage-5) with safe.dtb | 2 h of normal use, no freeze, no reset | Ask before staging; rollback zImage-3 |
| 1.2 | Charger module v0.3 in Android | Cable in: battery % rises in Android | Only writes BB10's own two values |
| 1.3 | Find the silent freezes | Cause named from a live log (pstore / streamed kmsg) | Freezes: boots 8, 11, 16, 17, 25 |
| 1.4 | Heat: CPU caps that hold, lmkd spin fix, dex2oat 2 threads | Under 70 C in normal use, no lmkd 100 % | Never bypass thermal protection |
| 1.5 | Battery: Android idle (doze), screen-off CPU down; later light sleep (v0.3 s2idle) | Under 5 %/h with screen off | Sleep needs the panel and usbin fixes from v0.3 |
| 1.6 | Faster card: fastsd.dtb (SDR104 100 MHz) on zImage-5 | 45 MB/s read and 1.1 holds just as long | Earlier try without patch 07 was a freeze suspect |

## Phase 2: daily use

| # | Task | Done when |
|---|---|---|
| 2.1 | Sound starts by itself after boot (sound-up.sh from init, once) | Ringtone plays after a cold start, no hand steps |
| 2.2 | Volume buttons on screen / key, safe max volume | User picks a level; never above BB10's own gain |
| 2.3 | Video: YV12 import in gralloc/Mesa or decoder output NV12 | YouTube plays 10 min |
| 2.4 | Vibrator, notification LED (from the BBAndroids tree) | Notification vibrates and blinks |
| 2.5 | Sensors: light, proximity, accelerometer | Auto brightness, screen off in calls |
| 2.6 | Microphone, then earpiece | Voice recorder works; call audio path ready |
| 2.7 | Lighter Android: trim services, memory props, launcher for the square screen | Free RAM and boot time measured before/after |
| 2.8 | Key bar and touchpad polish (parts 10, 06); wake with a key | User's own check |

## Phase 3: phone, VoLTE (PRIORITY)

Order is fixed: each step needs the one before. Hard rule: **never write the modem calibration (EFS) partitions.**

| # | Task | Done when | Notes |
|---|---|---|---|
| 3.1 | Modem up under Linux: remoteproc, QMI, rmtfs serving RAM copies | `qmicli` reads the SIM and signal | BB10 leaves the modem running at hand-off |
| 3.2 | Mobile data (BAM-DMUX / rmnet) | Browsing on SIM data | postmarketOS precedent on related phones |
| 3.3 | RIL for Android (QMI) | Signal bars and data in Android | Build or port a QMI RIL |
| 3.4 | SMS | Send and receive | |
| 3.5 | Calls (needs 2.6) | Voice call both ways | On the local networks 3G is off: calls need VoLTE |
| 3.6 | VoLTE / IMS (qcom32-volte, personal use allowed by its licence) | VoLTE call | Study first what it writes; **user's yes before any modem write** |

## Phase 4: camera (PRIORITY; large, weeks)

| # | Task | Done when |
|---|---|---|
| 4.1 | Read the sensor names and settings in BB10 | Names and I2C addresses known |
| 4.2 | Probe the sensors over CCI (already in kernel 7.3.8) | Sensor ID read from Linux |
| 4.3 | Port CAMSS for MSM8974 (VFE 4.0), sensor drivers | One raw frame captured |
| 4.4 | Camera HAL (libcamera or a simple HAL3), then autofocus, flash; OIS last | Camera app takes a photo |
Face unlock and other camera features come after 4.4.

## Phase 5: product

| # | Task |
|---|---|
| 5.1 | Chooser in the BB10 app: Android or Debian (triple boot with BB10) |
| 5.2 | Install without a computer; updates (like upstream v0.3's signed update) |
| 5.3 | Bluetooth (audio, keyboard), GPS, USB from Android |
| 5.4 | Games: RetroArch PS1 test |

## Sources we take from

| Source | Use |
|---|---|
| Passport Linux (upstream kernel and launcher, now v0.3) | Kernel fixes, charger, sleep, card speed. Their app/updater is **not** installed: it would replace our launcher |
| BBAndroids device tree (`~/passport-root/ref-wseries`) | Audio hints, vibrator, LED, sensors, props |
| nghoang ROM releases | Binaries only, no source, flashed to eMMC on another kernel: not flashed. The zip may be opened on the Mac (with the user's OK) to look at launcher, key layout, touchpad and wake-key settings |
| qcom32-volte | Reference for 3.6 only |

## Standing rules

Ask before: restarting the phone, staging a new kernel/dtb, writing anything to BB10 or to Android's system/vendor, any download.
Never: eMMC or BB10 boot areas, modem calibration, `bb10mt nuke`, bypassing thermal protection, louder than BB10's own speaker gain.
Every change keeps a rollback file, and every test says what it did not prove.
