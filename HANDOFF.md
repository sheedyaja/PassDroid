# Handoff

The current state of the project. Whoever ends a working session updates this file. Read
`AGENTS.md` first.

Last updated: 2026-12-10

**Decision 2026-12-17: Debian is no longer a goal. Android only.** Debian notes below are history; the boot
helper's Debian choice stays as it is but gets no more work.

## State in one paragraph

Planning is done and the project folder is set up. Both upstream repos have been read
(`docs/findings.md`). Wave 1 (parts 01, 02, 03) has been started. Nothing has been built into an
image and nothing has run on a phone. The user's Passport runs OS 10.3.3.3216 (software release 2137), not rooted, and its power and volume buttons are
dead (see "This phone" below). Part 00 has not started.

## This phone (told by the user, 2026-12-10)

| Fact | Consequence |
|---|---|
| OS 10.3.3.3216 (software release 10.3.3.2137), not rooted. Confirmed by the user in Settings, 2026-12-10 | The OS is the exact build `qload` and the watchdog tools are written for. Rooting is still needed and still means patching the 10.3.3.3216 SQW100-1 autoloader with `bb10mt` and flashing it, which erases user data |
| Power button dead | Upstream's only recovery from a silent Linux hang is a 30-second power hold. Here a hang would last until the battery is empty. So the hand-off driver's deadman must stay armed in every boot, with something writing `alive` (part 02). Also unknown and to be checked in part 00 before flashing: how this phone is powered on, restarted and put into the state the autoloader needs without the button (plugging in a charger normally starts a BlackBerry; the autoloader normally restarts a running, connected phone itself). Android needs another way to wake the screen and to power off (parts 06, 07) |
| Starts by itself when a cable is plugged in (user, 2026-12-10) | Matches the flash procedure bb2droid recorded: tool started first, then the cable plugged into the switched-off phone |
| Only a MacBook is available; no Windows PC | Flash with `bb10mt flash` on macOS instead of the Windows `_os.exe` / `_radio.exe`. bb2droid did exactly this on an Apple silicon Mac for the Classic (`upstream/bb2droid/docs/install.md`, "A rooted phone"). Not yet known to have been done for a Passport from a Mac |
| Power button repair planned for later | Until then every Linux boot needs the deadman armed |
| Model SQW100-1 (user, 2026-12-10) | `bb10mt`'s device list gives it hardware ID `87002C0A`, and the loader table in the tool's repository (github.com/bb10root/bb10mt, `bb10mt.ini`, read 2026-12-10) maps that ID to `LDR_77`. The table shipped inside the AutoRoot v4 archive may be older: compare before flashing, and let `bb10mt info` confirm the ID the phone reports. bb2droid's Classic needed a loader the table did not name, so a listed entry is not proof it runs |
| The user can disconnect the battery (user, 2026-12-10) | This is the way to switch the phone off for flashing and the hand reset for a hung boot or a stalled flash. It replaces the 30-second power hold. The deadman stays armed anyway, so a hang does not need the phone opened |
| Volume buttons dead | No key combinations at boot. Android volume needs on-screen or keyboard keys (part 06) |

Read-only `bb10mt info` on 2026-12-10 (log kept on the user's Mac only, it holds serials): boot ROM found the phone, `LDR_77` loaded and ran, hardware ID `0x87002C0A`, boot ROM 5.42.0.39, OS 10.3.3.3216, eMMC Samsung MBG4GC (about 30 GB user area), 3 GB DRAM. The tool ended with `Init: LIBUSB_ERROR_OTHER` after printing everything.

## Parts

| Part | State | Report | Next step |
|---|---|---|---|
| 00 Baseline | Flashed 2026-12-10 (rooted 10.3.3.3216 + radio, both Done; user data kept); SSH root verified (needs `-c aes128-ctr -m hmac-sha1`; host key is ours); restart check passed; SSH also works over USB at 169.254.0.1 with no driver. Step 00 rooting complete. M0 in progress: Passport Linux v0.2 kit + image (SHA-256 checked on the Mac, cksum-matched on the card) copied over USB; upstream install.sh steps 1-6 done as root (P computed on the phone, not copied off); Linux.bar (SHA-256 1dfe4b5a…) installed by the same installer job over USB; helper running. The first card failed until something stuck in the slot was removed; it is a 16 GB FAT32 card. User tapped Erase and install; Debian (Passport Linux v0.2) installed and boots; user reports it works well (2026-12-10). **M0 reached.** M1 prepared 2026-12-10 (IPv6 on by user decision): kernel, initrd and dtb built and checked, swap/restore scripts tested on the Mac; see `parts/01-kernel-config/m1/README.md`. First M1 boot (2026-12-10): Debian came up, then the UI froze at the Wi-Fi password prompt; battery pull; cause found (Debian lacked the -m1 modules, so no keyboard/touch); modules installed into Debian. **M1 reached** on the second boot: Debian runs the Android-config kernel with Wi-Fi, input and IPv6. See the README. Not yet checked from the Mac (Debian SSH is off by default). Mac prep and image build done 2026-12-10: autoloader `Passport_10.3.03.3216_SQW100-1-2-3-4.exe` (SHA-256 2c5b7759…3ed4, from a third-party mirror, structure checked with `bb10mt split`), rooted image built in `~/passport-root/out` with the user's keys and none of the kit's (checked by content), stock `.0.signed` and `.1.signed` byte-identical to the autoloader's. The autoloader has no loader named for `87002C0A`; the tool's own `LDR_77` is used, `loader_8D002C0A-00.bin` is the fallback. Not flashed | `parts/00-baseline/RUNBOOK.md` | User does runbook steps 0 to 4 (backup, downloads, tool check, own SSH keys), then 5 to 8 (patch, identify, flash, confirm root) |
| 01 Kernel config | done on the computer 2026-12-10: fragment merges, checker passes (re-run by the coordinator), zImage and 53 modules plus the 3 out-of-tree modules built with clang 19 in Docker (Colima). Not booted | `parts/01-kernel-config/REPORT.md` | User decides on IPv6 (`android-optin.config`). Then M1: boot Debian on this kernel |
| 02 Boot glue | done on the computer 2026-12-10; `test.sh` 174 passed, re-run by the coordinator. Deadman armed in every boot with alive pings and a 1200 s boot budget. Not run on a phone | `parts/02-boot-glue/REPORT.md` | Its requests go to parts 01 and 04; decide where the card writer lives (wrapper or part 08) |
| 03 Card layout | done on the computer 2026-12-10; self-test 73 passed, re-run by the coordinator. Not tried on a card or phone | `parts/03-card-layout/REPORT.md` | Its requests were sent to parts 01 and 02. On the phone: check that BB10 accepts a card with an extended partition |
| 04 Android tree | done on the computer 2026-12-10 (session `part04-android-tree`); `tools/check-tree.py` 0 errors and selftest pass, re-run by the coordinator. Nothing synced or built | `parts/04-android-tree/REPORT.md` | Needs a build host with about 200 GB; IPv6 decision |
| 05 Graphics | done on the computer 2026-12-10 (session `part05-graphics`); `check-graphics.py --selftest` passes, re-run by the coordinator. Nothing built for Android | `parts/` folder `REPORT.md` | Requests listed in its report |
| 06 Input | done on the computer 2026-12-10 (session `part06-input`); key daemon test 68/0 re-run by the coordinator on macOS; the touchpad test (147/0 per its report) needs Linux headers and ran in Docker only | `parts/` folder `REPORT.md` | Requests listed in its report |
| 07 Connectivity and power | done on the computer 2026-12-10 (session `part07-connectivity`); `tests/test.sh` 456/0 re-run by the coordinator. Never run under mksh | `parts/` folder `REPORT.md` | Requests listed in its report |
| 08 Launcher | done on the computer 2026-12-10 (session `part08-launcher`); `test.sh` all passed, re-run by the coordinator. Card writer inside the initrd, image fetcher and the app's C change not done | `parts/` folder `REPORT.md` | Requests listed in its report |
| 09 Later hardware | not started | none | |

**Android build done (2026-12-11).** Images in ~/passport-root/android-out, phone kit in ~/passport-root/android-kit
(user's Mac; details: parts/04-android-tree/REPORT.md). Next: the card. The on-phone installer (initrd side) does not
exist yet, so the card is written elsewhere; which card and how is the user's choice (a separate card is recommended).
2026-12-11: the user chose a 15.5 GB card; written from the Mac (~/passport-root/android-card/write-card.sh, CARD OK),
wifi.txt filled in by the user, android-install.sh run on the phone (OK; Debian's staged files unchanged; the old
helper is in /var/rootdata/linux/backup-helper). First launch: `echo launch-android > request` as root, user's OK first.
M2 is untested. Kernel VM = Colima profile `default`, Android VM = `android` (stopped; re-add its swap before a build).

## Decisions made

| Date | Decision | Why |
|---|---|---|
| 2026-12-10 | Reuse the Passport Linux hand-off and 7.3.8 kernel; do not port bb2droid's loader or 3.4 kernel | The hand-off already works on the Passport; bb2droid's kernel is for another SoC family |
| 2026-12-10 | Target LineageOS 19.1 (Android 12L, 32-bit) | Reuses bb2droid's build environment and installer. Open to change if part 04 finds a blocker |
| 2026-12-10 | Graphics through Mesa freedreno, a gbm gralloc and drm_hwcomposer | The kernel is mainline DRM; vendor blobs need a vendor kernel |
| 2026-12-10 | Deadman stays armed in normal boots, unlike upstream | The power button is dead, so a hung boot must return to BB10 by itself |
| 2026-12-10 | Work is split into parts with a brief and a report each, so any agent can continue | User request |

## Open questions

- The 10.3.3.3216 autoloader for the SQW100-1 must be obtained by the user. (part 00)
- Where will the Android build run? It needs about 200 GB and hours; this Mac had about 14 GB free on 2026-12-10, so not here as it is. (part 04)
- One card for both Debian and Android, or a card each? Part 03 recommends a card each for now (Android only needs a 16 GB card; shared needs 32 GB and installer changes). User decides.
- Does BB10 accept a microSD card that has an extended partition? The layout depends on it. (part 00, spare card)

- IPv6: decided 2026-12-10 by the user: on (`android-ipv6.config`, checker `--ipv6`). USB gadget half stays off until part 09.
- Android build host: an external SSD (exFAT, ~736 GB free) via a virtual-disk file + Linux VM with Rosetta, later; cloud x86 as fallback. Do not format that SSD: it holds other data.

## How to continue

1. Read the reports of parts 01 to 03 and fix what they list under "Requests to other parts".
2. Start part 04 with those results.
3. When the user has the phone ready, run part 00, then milestone M1 (boot Debian on the
   Android-config kernel).

## Android on the phone, 2026-12-11 (newest)

- Boot 4 (software graphics): home screen, touch, Wi-Fi, keypad worked by the user's test. Fixes since boot 3: `/dev/input`
  made early, Bluetooth HAL declared, Wi-Fi country set on the card.
- Boot 5 (`PASSPORT_GFX=mesa`): M3's GPU works. Over adb: `GLES: freedreno, FD330, OpenGL ES 3.0 Mesa 26.2.7`. Ten-app
  fault test and screen off/on not done. Build image is now Ubuntu 22.04 (Mesa needs Python 3.10).
- adb: Wi-Fi, port 5555, root once the user turns on Rooted debugging. No USB under Linux.
- Keyboard touch surface is named by firmware id ("Synaptics 57782-013" here), so passport-touchpadd never started;
  found by I2C bus now. passport-keysd reports physical keys as MSC_RAW for the typing guard. The user confirmed it.
- The three input files were written straight into /vendor on the card from Android (remount rw, then ro). That card
  partition's cksum is now 1030525225; `~/passport-root/android-card/update-vendor-gpu.sh` expects it.
- Same fixes are in `~/passport-root/gpu2/vendor.img`. Kernel on the phone: 7.3.8-passport-m3.
- Open: battery shows "none" in healthd (boot 3), half-size setup welcome page, kx.klog logging still on.

### Two crashes and the battery, 2026-12-11 14:05 (v3 vendor image on the card since 14:16)

- **Crash 1 (Android restarted):** a settings change reached frozen cached apps. Linux 6.3+ answers a one-way binder
  call to a frozen process with BR_TRANSACTION_PENDING_FROZEN; Android 12's libbinder does not know it ("BAD COMMAND
  29204"), system_server dies. Fix: cached app freezer off at every boot (`passport-bringup.sh no-freezer`).
- **Crash 2 (phone reset to BB10):** cause unknown. The log stops at 972 s without a panic, after the framework
  restart, right after `passport-input-modules` ran a second time. Guard added so it runs once per boot. The log is
  now synced every 5 s instead of 30 s.
- **mediaextractor** aborted on every media scan: seccomp blocks memfd_create. Fix: /vendor/etc/seccomp_policy.
- **Battery:** max17042 reports BattAbsent, so Android says "no battery" though level and voltage are right. Module
  rebuilt with present=1 (parts/01-kernel-config/patches/max17042-present.patch; apply it in the next kernel build,
  the m3 module folders already hold the rebuilt .ko).
- Image: v3/vendor.img, cksum 53518654; write it with android-card/v3-go.sh (checks the card's old checksum first).

- Boot 6, checked over adb: battery present true, 99 %, charging; freezer off (use_freezer=false). The cause of crash 2
  is still open. The card's vendor partition now has cksum 53518654.

- Sound: investigated 2026-12-11, not started. See parts/08-audio/PLAN.md.

## Google apps, brightness, speed and Wi-Fi (2026-12-11)

- Google apps: MindTheGapps 12.1 core set extracted into /system on the card (backup of p2 = card.img, checksum matched).
- Brightness: lights HAL (parts/05-graphics/light). Works.
- Graphics: android.dtb has an extra 578 MHz GPU point (only raises the memory bandwidth vote). Launcher median frame
  117 ms before; 65 ms after that AND the cgroup fix (one restart apart, not separated).
- Kernel: parts/01-kernel-config/patches/cgroup-sys-nice.patch. cgroup permission errors 8189 in 5 min -> 0.
- BB10 keeps android.dtb.orig and zImage.orig in /var/rootdata/linux/android; sums.txt must match after any swap.
- Wi-Fi: /vendor/etc/wifi/wpa_supplicant.conf was missing, so Android's own supplicant could not start; added on the
  card only, NOT yet in the source tree. wifi.txt is now handover=framework (was headless: two supplicants fought).
- Launch failures seen: "tight-park workers not ready", "verify kernel: content mismatch" x3, then qload rc=139. After
  any failed launch, restart BB10 before retrying. (2026-12-24: corrected in parts/08-launcher from upstream v0.4.1.
  On the phone, in runs 112 and 113, two refusals were repeated and the third try started Android, but both
  starts then stopped early. The old launch script is back on the phone: parts/13-heat/RESETS.md, section 1.5.)
- Open: RSSI reads -127 (invalid).

## 60 frames a second, launcher, next kernel (2026-12-11, later)

- Screen was held at ~30 fps by drm_hwcomposer, not by the GPU (about 11 ms of GPU work per frame). Three fixes, in
  parts/04-android-tree/source-patches/drm-hwcomposer-nonblock.patch, installed in /vendor: commits no longer block
  SurfaceFlinger; the panel's real 59.56 Hz is reported (mode clock says 63); 2.4 vsync callbacks are delivered (SF ignored
  the old ones, so its vsync model never locked). Launcher swipe median 117 ms -> 22 ms, 64 % janky. No restart yet with it.
  Undo: vendor.hwc.drm.nonblock=0, or /data/local/passport-bak/hwcomposer.drm.so.
- Launcher: source-patches/trebuchet-square-screen.patch (square = portrait, 4 rows). Installed in /system; old one in
  /data/local/passport-bak/T. Labels no longer cut.
- "Internal problem with your device" = ro.vendor and ro.system build fingerprints differed; /vendor/build.prop now matches.
- passport-bringup.sh: after boot, errors only and no 5 s sync (persist.vendor.passport.fulllog=1 for full logs).
- Wi-Fi icon/RSSI -127: kernel patch nl80211-sta-info-noflag.patch, built as ~/passport-root/gpufast/zImage-2
  (4178300589 8056280). NOT on the phone yet: stage it from BB10 at the next restart.
- tsens interrupt: 318214 in 21 min, all while hot, none at rest. Not fixed. GPU suspends ~80 % of the time at rest.
- /vendor (p3) now 624366045 536870912.
- wpa_supplicant.conf is still on the card only, not in the source tree.

## Roadmap idea from the user (2026-12-11, for later)

Triple boot: restyle the BB10 "Linux" app into a chooser with two choices, Android or Debian (today it only offers Debian).
- Ubuntu Touch asked about: suggested Lomiri on the existing Debian instead of a full port. Idea only.

Restarted 2026-12-11 17:41 with zImage-2 (kernel "#6"): first try worked. RSSI -56 reads, Wi-Fi icon full, no
NL80211_ATTR_STA_INFO errors; hwcomposer and vsync lock survive the restart; launcher median 26 ms while still busy.
Card: bus runs at SD high-speed 50 MHz 3.3 V because our dtb sets no-1-8-v (23 MB/s read); a faster card cannot help until
that is lifted. Untested idea: 1.8 V (UHS) on mmc@f98a4900 (vqmmc-supply already there); check why no-1-8-v was set first.

Faster card, prepared, NOT on the phone yet: ~/passport-root/gpufast/sd.dtb (735294126 56782) = android.dtb minus no-1-8-v on
mmc@f98a4900, max-frequency 100 MHz, L13 1.8-2.95 V (BB10's own range; fp2 and Sony mainline the same). Roll back with
gpufast/android.dtb (2408457966). If the phone crashes with the card at 1.8 V, pull the battery so the card resets.

Faster card now on the phone (2026-12-11 17:54, sd.dtb staged in BB10): SDR104 timing at 1.8 V, 100 MHz. Read 23 -> 45 MB/s,
write 16 -> 20 MB/s, 48 MiB written and read back identical, no mmc errors. 200 MHz not tried. The card identifies as Toshiba
(manfid 02, oemid TM, name SE016), though the user says SanDisk Ultra. The first launch showed "verify mismatch" on the phone,
then started anyway (not investigated).
Next asked for: Android as light as possible, Google apps must stay.

Full-speed card: gpufast/sd200.dtb (3894071203 56782) = sd.dtb with max-frequency 200 MHz. User said prepare it; stage at the next restart. Roll back to sd.dtb.

Unexpected power-off (2026-12-11, about 18:00, Android boot 11, uptime at least 299 s). Cause NOT known.
- Saved kernel log stops at 299 s with no panic, card error or thermal shutdown. The 5 s sync was removed earlier, so the last moments may be missing.
- Heat is the main suspect: cpu0 97 C at 243 s (case estimate 50 C), caps down to CPU 576 / GPU 200 MHz. Battery 99 %, 40 C.
- wififix/x.sh (swipe test; later steps set the performance governor) was running. How far it got is in /data/local/tmp/x.log; read that first.
- Warning at 260 s, msm_devfreq_get_dev_status (GPU busy counter); not shown to be related.
- Keep sd.dtb for now; do NOT stage sd200.dtb until this is explained. Do not rerun x.sh; add periodic kernel-log saving first.

Heat root cause found (2026-12-11 18:15): kernel/sched/fair.c update_cfs_rq_load_avg() calls __update_sa(sa, X, -r, -r*divider)
with r unsigned long. On 32-bit the negative sum is a 32-bit unsigned value added to a u64 sum (load_sum, runnable_sum), so each
task migration ADDS about 2^32. cfs_rq runnable_avg reached 433730 (normal about 1024), schedutil boosts on it, all four cores sit
at 2188 MHz. Fix: -(s64)r * divider (gpufast/fair.patch, kbuild3.sh -> zImage-3). Not yet tested on the phone.
Do not limit dex2oat to one core: it held up the user's app install for minutes (light.sh killed; only com.android.vending was compiled;
GMS still "extract"). Phone-side cpuset/shares changes reset at restart.
zImage-3 built: 1045564056 8055264 (patch saved as parts/01-kernel-config/patches/sched-pelt-removed-32bit.patch). Not staged; rollback zImage-2. Ask before restarting.

zImage-3 staged on BB10 and running (Android up 2026-12-11 18:24, "#7 ... 11:15:46 UTC"). The load counter fix works: runnable_avg max 2133
(was 433730), idle cores drop to 300 MHz; about one third of a 30 s window at 2188 MHz while the user signed in to Google
(before: 100 % even in light use). Peak 61 C with a fan at 239 s uptime. Different use, so not a controlled comparison.
Swipe smoothness not re-measured (user was using the phone). Long-run stability not proven.
Next: compile GMS with normal dex2oat threads when the user is idle; cpu0 (and cpu1 in one sample) show no deep idle.

GMS compile attempt 2 (18:30): four-thread dex2oat drove cpu to 89 C with a fan and starved the Play Store; stopped by hand, GMS still not
compiled. The automatic stop failed (pkill -f matched its own shell). Play Store also logged two UnknownHostException; internet tested fine
right after. If retried: user not using the phone, at most 2 threads (dalvik.vm.dex2oat-threads 2) and kill by pid.
Frequency caps (bb10_spf2) did not show in the log during this, so 88 C ran uncapped; check why.

Second freeze today (Android boot 13, 2026-12-11 18:34:29, uptime about 666 s): the user tapped Time zone, the screen froze, the phone
reset itself to BB10. The saved log (synced every 2 s) stops with no panic or error; battery 34 C, CPU about 47 C two minutes earlier, so NOT heat.
Hard freeze, then most likely the PMIC watchdog. Same pattern as "crash 2" (972 s, before the faster card): the card cannot be the only cause.
Suspects, none proven: (1) CPU voltage scaling (800-985 mV shared rail; zImage-3 makes it change far more often); (2) faster card at 1.8 V;
(3) repeated msm_devfreq_get_dev_status warning (line 107).
Prepared gpufast/safe.dtb (3100949037 56778) = android.dtb (old card speed) + every CPU step at 985 mV. Not staged.
If it runs stably, put one thing back at a time.

Play Store offline, fixed 2026-12-11 18:51: LineageOS restricted networking mode (default on) allows only the uids in global setting
uids_allowed_on_restricted_networks. Google apps were copied into /system after first boot, so the Play Store (10093) was not listed.
Added 10091-10096 (wififix/netallow.sh; old list in /data/local/passport-bak/uids_allowed.txt). Play Store now loads. A clean Google apps install needs
the same step. Android on safe.dtb was past 604 s uptime at that point.

safe.dtb ran 1309 s with no freeze (41 C, mostly idle at the end). Next test: gpufast/sdsafe.dtb (cksum 478752365 56782) = safe.dtb + faster card (100 MHz, 1.8 V).

sdsafe.dtb staged and running since 2026-12-11 19:09 (SDR104, 100 MHz, 1.8 V, CPU rail fixed at 985 mV). No mmc errors at 118 s; read 31 MB/s while still busy starting (load 10). Freeze watch running to 1800 s.

Third freeze (2026-12-11 about 19:17, uptime about 450 s) on sdsafe.dtb = faster card + fixed 985 mV. Faster-card runs froze at about 330, 666 and
450 s (one lasted 824 s until a wanted restart); safe.dtb (old card speed, same voltage) ran 1376 s clean. Strong case against the faster
card; not proven, and crash 2 (before it) stays unexplained. Staging safe.dtb back. Do not use sd.dtb / sdsafe.dtb / sd200.dtb as they are.
LatinIME height: shared_prefs pref_resize_keyboard=true, pref_keyboard_height_scale=0.6 (wififix/kb.sh; backup /data/local/passport-bak/latin_prefs.xml).
parts/10-key-bar: BlackBerry-style key bar (IME id.passport.keybar/.KeyBar), builds with build.sh; not installed or tested yet.

Key bar installed and set as the default keyboard 2026-12-11 19:23 (Play Protect: ALLOW). Symbol page and typing checked by screenshot. Android on safe.dtb since 19:20.
Key bar Shift confirmed working by the user.

Fourth freeze 2026-12-11 about 19:24 on safe.dtb (old card speed, 985 mV), boot 16, uptime 202-230 s: the faster card is NOT the sole cause. kmsg ends clean, no panic. Earlier "strong case against the card" is withdrawn.

Freeze cause candidate found (2026-12-11 19:30): upstream's image forces the GPU always powered (image/files/etc/tmpfiles.d/
passport-gpu-on.conf: "without this the phone wedged at ~3 min") and autosuspend 3000 ms (66 ms gave lockups). The Android tree
never carried either; our GPU suspends ~80 % of the time. Matches all freezes (hard, silent, GPU in use). NOT proven yet.
Fix: rootdir/etc/init.passport.rc (source) and wififix/gpuon.sh (running phone: sets it at once, then adds /vendor/etc/init/passport-gpu.rc).
Run gpuon.sh first thing after Android's next start, before anything else. Voltage/card tests so far prove nothing either way.
GPU always-on fix active and persisted 2026-12-11 19:32 (Android start 19:30, safe.dtb). 30 min watch running.

Fifth reset (boot 17, 2026-12-11 19:32:4x-19:33, uptime ~140-170 s) WITH the GPU always on (gpuon.sh ran at 126 s): GPU power cycling is not the sole cause.
- BB10 records resets: `slog2info` in BB10, buffer reset_cause (saved logs-off/bb10-reset-boot17.txt). Ours: cause 0x500 unknown, PMIC reason
  0x88110200 (read as PS_HOLD; no undervoltage or PMIC-watchdog bit seen; decoding is inference). IMEM cookie is lost under Linux, so a KPSS
  watchdog bite cannot be told apart from the kernel's own restart (qcom,pshold).
- A panic is invisible: RAM is cleared by the reset and kmsg is copied by userspace, which stops at the panic. AOSP sets panic_on_oops=1.
- Next start: wififix/gpuon.sh if needed, nopanic.sh (oops and softlockup do not panic), live.sh DEVICE (kmsg/logcat/state streamed to the Mac).
- Off upstream's values: 578 MHz GPU point (bandwidth vote only, says passport-gpu.dtsi; upstream tops at 200), zImage-3, Android itself.
Boot 18 (19:38:54 launch): panic=0, panic_on_oops was 1 and softlockup_panic 1 (confirmed live), qcom_wdt INACTIVE (so a KPSS bite is unlikely). Live log logs-off/live-1940.

Video encoding fixed on the phone (2026-12-11 20:00): WhatsApp died in CCodec::CreateOmxInputSurface (no OMX service). Now
debug.stagefright.c2inputsurface=-1 (/vendor/build.prop) and /vendor/etc/seccomp_policy/mediaswcodec.policy (sysinfo, sched_getaffinity,
sched_setscheduler). screenrecord test writes a file; WhatsApp itself not retested. Source: vendor.prop + mediaswcodec.policy.
wpa_supplicant -dd (debug log) removed in the phone's supplicant rc; takes effect next start; NOT in source. /vendor (p3) checksum changed.
Boot 18 (oops not fatal, GPU on from init): stable past 1232 s; heavy card writes were WhatsApp's first sync. tsens irq storm only near the 75 C trip.
Sound kernel built: ~/passport-root/audio/build/{zImage-snd,adsp1.dtb,mods.tar}, untested; do not stage until the resets are solved.
Boot 18: 1926 s up at 20:11, no reset, no kernel error, 44 C, load 1 (WhatsApp uninstalled by the user about 20:07). Longest run so far. Differences from boot 17: GPU on from init, panic_on_oops/softlockup_panic off. Cause still unproven.

Google services compiled (speed), 2 threads, peak 72 C, 2026-12-11 20:15 (gms 189 s). Boot 18 still up at ~2188 s.
Boot Helper (parts/11-boot-helper): replaces the BB10 "Linux" app (same package id), shows Android and/or Debian by what the card holds (marks: parts/11-boot-helper/README.md). Built with clang + lld, no NDK;
host tests pass; NOT installed or run on BB10 (unproven there: whether the app may read the card at all).
Boot Helper 1.2 (Material look, Roboto + icons from mkassets.py) installed on BB10 2026-12-11 20:31; opening and the buttons not yet confirmed on the phone.
Boot Helper 1.2 confirmed by the user on the phone: shows well, Boot to Android works (boot 19, 2026-12-11 ~20:37, recording live-2040, watching for an hour).

Sound stage 1 passed 2026-12-11 (boot 20): the ADSP starts and stops from Android and answers APR; details in parts/08-audio/PLAN.md. No sound yet.
adsp1.dtb is now the staged device tree (safe.dtb is the way back); it changes nothing unless the firmware is put in place by hand.
The user skipped the one-hour stability test for this; the resets' cause is still unknown.

Sound stage 2 passed 2026-12-11 (boot 20): WCD9320 codec identified over SLIMbus from Android, without a restart. See parts/08-audio/PLAN.md.

## Missing CPU cores, and a reset at the logo (2026-12-11, 21:48-22:10)

- Boot 21 ran on 1 of 4 cores (very slow, 81 C): "CPU1..3: failed to boot: -34". BB10 gave qload a spin-table page above lowmem
  (kx.spin=0x3cb60000; lowmem ends at 0x31800000) and the kernel refused it. Boot 22 had 0x118f0000 and all 4 cores.
  Fix: parts/01-kernel-config/patches/spin-table-highmem.patch. Built: ~/passport-root/gpufast/zImage-4 (1293823876 8057848).
  Staged on BB10 22:1x with adsp1.dtb (551351768 56996). Not run yet. Rollback: zImage-3.
- Boot 22 (zImage-3, adsp1.dtb) reset by itself at the LineageOS logo, about 68 s or later. Saved log ends clean, as in the
  earlier resets; BB10 again says cause 0x500, PMIC reason 0x88110200. All 4 cores were up, so it is a separate problem.
- CPU voltage checked against the vendor table (msm8974pro.dtsi, speed1-pvs12-v1): 2188.8 MHz = 985 mV, the same as ours.
- Idea, unproven: the spin-table start skips what mainline's kpssv2 start does (core power gate on full BHS, all buck phases:
  0x10003 to the L2 SAW VCTL), so the cores keep whatever BB10 left. Next: read, only read, APC_PWR_GATE_CTL
  (0xf9088014, 0xf9098014, 0xf90a8014, 0xf90b8014) and 0xf901201c in Android.
- From the BBAndroids tree, not done: vibrator node (check the PMIC write gate first), sensors (needs a port of sensor_mux.c),
  notification LED. Do not copy its lid-closes-screen setting while the power button is dead.

## zImage-4 runs all four cores; reset at about 70 s again (2026-12-11, boot 23, 22:13)

- 4 cores came up, but with a lowmem spin page (0x118f0000), so the highmem fix itself is still not exercised.
- Boots 22 and 23 both stop in the log at 70-71 s, while system_server starts. Boot 21 (one core) passed that point; boots 19 and 20
  (four cores) passed it too. The spin page is not the cause (boot 19 used the same one).
- New guess, unproven: heat or peak load (cover on, no fan, phone already hot, four cores at 2.19 GHz during startup). The BB10 reset code looks
  like PS_HOLD (inferred), so a hidden kernel panic is also possible.
- Test: gpufast/cool.dtb (972020360 56500) = adsp1.dtb without the CPU steps above 1497.6 MHz; voltage and protection unchanged. Staged, not run.

Boot 24 (zImage-4 + cool.dtb, 22:19): reset again, log ends about 98 s (later, as everything starts slower), so peak load alone is not it.
The user points out the resets began with the sound work. Control test staged 22:24: safe.dtb + zImage-3, the set used before the sound work
(the only dtb change since is the ADSP node). Not run yet. If it runs cleanly, the ADSP node is the suspect; boots 20-21 ran with it, though.

Boot 25 (safe.dtb + zImage-3, 22:24): started normally, past 207 s, four cores, 55 C. One run only, and the phone was also cooler than in boots
22-24, so the ADSP node is the main suspect, not proven.
- Core power settings read there: APC_PWR_GATE_CTL = 0x403f3f7f on all four cores, L2 SAW VCTL = 0x00010003. Both equal what mainline's
  kpssv2 start would set, so the "BB10 leaves the cores on weak power" idea is ruled out.
- Next for sound: keep the ADSP node out of the boot dtb and add it by a runtime overlay after startup (passport-slimdt.ko already does overlays).

Sound works up to a running Android stream (2026-12-11 22:50, boot 25): see parts/08-audio/PLAN.md.
- YouTube restarts the Android screen (kernel stays up): surfaceflinger aborts because Mesa cannot import the software decoder's YV12 buffer
  ("Could not create EGL image", "Unable to generate SkImage", format 842094169). Not fixed. After that restart lmkd spins at 100 % CPU
  (epoll_wait errno 22) and heats the phone to 80-96 C: `kill -9 $(pidof lmkd)`.

## Where it stopped (2026-12-11 23:12, boot 26; the user went to sleep)

- Staged on BB10: safe.dtb + zImage-3 (do not change). Sound: after each start run /data/local/tmp/snd/sound-up.sh ONCE (it caps the CPU at
  1190400 kHz), never reload. Data flows cleanly for repeated streams. The user gave a short reply after the ringtone: ask whether it meant the sound.
- To do, in order: confirm the sound; watch stability (boot 25 hung at 1960 s; boots 22-24 reset); start the sound by itself after boot;
  YV12 video (YouTube restarts the screen); zImage-4 (missing cores) once stable; microphone; vibrator.

## Boot 27 (2026-12-12, from 08:50): zImage-5 (v0.3) + safe.dtb staged; zImage-3 is the rollback (~/passport-root/gpufast/zImage-3)
- The Mac and phone are now on the home Wi-Fi: Android adb at <phone-ip>:5555 (restart the adb server after a network change).
- Installed: charger module v0.3 (Charging ~0.7-1.0 A in Android), sound-at-boot rc (persist.vendor.passport.sound=1, takes effect
  next start; all Android volumes set to 0 for now: no sound until the user says so), modem files.
- Modem and sensor results in parts/12-volte/FINDINGS.md and parts/15-sensors/README.md. CAMSS 8974 port (agent, builds, untested)
  in parts/13-camera/camss. Video fix (gralloc stride 64) in parts/05-graphics/videofix, being built from source.

Boot 27 end (2026-12-12 09:18): thermal shutdown at CPU 118 C while cpufreq reported 300-384 MHz on all cores (GMS/Play/YouTube
busy after a UI restart). Heat climbing at the lowest OPP suggests the frequency cap is not reaching the hardware (or voltage stays
high). Next: before Android again, measure loop speed at min vs max scaling_max_freq. Video fix (gralloc stride) worked: YouTube plays.
Navigation bar was off (config_showNavigationBar=false); qemu.hw.mainkeys=0 + three-button overlay set at runtime (not persistent);
black wallpaper in /data/system/users/0 (backup /data/local/passport-bak/wall). Modem adoption port: parts/12-volte/qmux.

Boot 28 (09:44): first launch failed "verify kernel content mismatch" (known, intermittent; files intact), second launch OK.
Heat at boot: 92-96 C with GMS busy; cpuidle uses only WFI (cpu-spc usage 0: deeper idle never entered); cpufreq once showed
policy2 max 384 MHz but cpuinfo_cur_freq 960 MHz (cap not reaching hardware, at least briefly). Loop test skipped (too hot).
Modem: see parts/12-volte/FINDINGS.md boot 28.

Boot 30 (2026-12-12 10:49): cool50.dtb staged (fuse voltages +50 mV), stable, idle CPU 47-56 C (parts/16-heat).
Navigation bar: /vendor/etc/init/passport-extra.rc now sets qemu.hw.mainkeys 0 at early-boot (backup
/data/local/passport-bak/passport-extra.rc.b30); three-button overlay on; black wallpaper in place. Source tree still lacks it:
add `on early-boot setprop qemu.hw.mainkeys 0` (or an overlay with config_showNavigationBar=true) to the device rootdir.

## State 2026-12-12 13:10 (boot 34, LTE in Android)
- Staged on BB10: zImage-5, initrd.xz, cool51.dtb (fuse CPU voltages +50 mV, protected modem clocks). Rollback: android.dtb.safe.
- Telephony works: SIM LOADED, operator LTE IN_SERVICE (parts/12-volte/FINDINGS.md). On the phone's /vendor:
  passport-ril.rc, rild (own, joins rilc_thread_pool), libq20-ril, passport-qmux.ko (threaded IRQ), passport-radio,
  manifest_radio.xml, telephony feature xml. Source: device tree telephony/ (AOSP rild there). Data held; SMS/voice off.
- Before each launch: BB10 Mobile Network OFF (boot 33 reset with BB10 data active). Battery must be < 40 C: cable off, fan.
- Network: the user may be on the phone hotspot (Mac and Passport at <hotspot-ip> addresses) instead of home Wi-Fi (<phone-ip>).
- After each start: nopanic.sh (wififix), live log ~/passport-root/boot33/livelog.sh (D=ip:5555), watch state.log.
- Hangs: boot 31 (framework restart) and 32 (~10 min with RIL) hung silently; module hardened since; boot 34 watch running.
- Waiting for the user: mic test (silent), speaker/earpiece (sound OK needed), camera (GPIO 23/27 yes), data test (yes; no
  data package on the SIM), Wi-Fi fixes 1-2 (parts/07-connectivity-power/WIFI-2026-12-12.md), SD speed: the kernel author's
  change (sd.dtb SDR104 100 MHz gave 45 MB/s on 2026-12-11; current dtb is back at 50 MHz High Speed).

## Silent resets again (2026-12-14, boots 48-50)

- Boot 48 (vendor-v48, Wi-Fi overlay) ran about 42 min idle, then reset. The kernel log ends at 2515 s with healthd lines
  only; no panic, no deadman, no framework restart in that boot.
- Boot 49 (launched 10:42) ended at about 72 s, just after Wi-Fi got its address. Boot 50 (10:47) ended at about 51-54 s, at
  Wi-Fi start. No `TZ kick refused`, no deadman or maxrun line. Battery 33-35 C, BB10 radio OFF.
- BB10 reset record after boot 50: Boot Reason 5 (system reset), PMIC 0x88110200 / 0x02000000, ASIC 0. This is the same
  signature as the resets of 2026-12-11 (boots 17, 22-24). BB10 logged it 82 s after the hand-off, so the reset was fast
  (about 50-60 s uptime), not the PMIC watchdog path (~100 s after the pets stop).
- Before adb is up, nopanic has not run: panic_on_oops=1 and softlockup_panic=1 are still set (with panic=0 a panic halts,
  which does not fit a fast reset either). The card log is flushed by userspace and loses the last seconds.
- Needed: a kernel log that survives the reset (more frequent card sync in the initrd, or pstore/ramoops if RAM survives).
  Data step 3 waits for a stable Android.
- Boot 51 (11:06, after 10 min rest in BB10) started normally. Its live stream stopped at 89.5 s, but that was the Wi-Fi
  hand-over to the framework, not a reset: adb came back, boot completed. CPU 76-79 C and a throttle to 1.50 GHz at 86 s
  during startup. Data step 3 passed in this boot (parts/12-volte/DATA-PATH.md).
- Planned restart for comparison (2026-12-14 11:37, `adb reboot` from Android boot 51): BB10 says Boot Reason 5, PMIC
  0x88110400. The silent resets give 0x88110200. So the silent resets do not come through Linux's own restart path (which
  `adb reboot` uses); the byte 0x02 vs 0x04 marks a different reset source (TZ, PMIC or hardware). Decoding still inferred.

### Boot 54 (2026-12-14 20:46): silent reset at about 90 s

Launch with battery 36.0 C, BB10 radio OFF. adb up at 20:47:53, nopanic done (before it: oops=1 soft=1, early boot).
The last kernel line is at 90.6 s (SELinux denials only). BB10 restarted at 20:49:01 with Boot Reason 5 (system
reset), the same signature as boots 49 and 50. No data-path module was loaded in this boot.

### BB10 alone reset with the same code (2026-12-14 21:19)

The phone sat in BB10 on cable power (charging, battery 35-36 C) after boot 54. No Android launch was made (the
boot 55 launch script left no log). BB10 restarted at 21:19:51 with Boot Reason 5, PMIC Reset Reason 0x88110200,
the same code as the "silent" Android resets (boots 48-50, 54). So this reset type also happens without Linux. Look at
hardware causes first (charger, battery contact, heat), not only at our kernel.
