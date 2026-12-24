# PassDroid

Android on the BlackBerry Passport (SQW100).

PassDroid runs LineageOS 19.1 (Android 12L, 32-bit ARM) on the Passport. The phone starts in BB10 as usual.
A rooted BB10 10.3.3 hands the phone over to Linux through the Passport Linux hand-off (kernel 7.3.8).
Android then runs from the microSD card.

BB10 stays on the phone. Nothing is written to the internal storage (eMMC).
When Android stops or restarts, the phone returns to BB10.

> **Warning.** This is an experimental project. It is not a finished ROM.
> You can lose data on the phone or on the card. Rooting BB10 has its own risks.
> There is no install guide for the public yet. Do not try to install it from these notes.

### Security of a test build

A PassDroid test build is a development build. It is not safe for daily use with your personal accounts.

- It is a `userdebug` build with SELinux in permissive mode.
- adb listens on Wi-Fi (TCP port 5555) from early boot. adb asks for a key, but use only a network that you trust.
- The BB10 root helper (from Passport Linux) reads launch requests from a folder that any BB10 app can write.
- Logs on the card can contain network names and app names. Read a log before you share it.

## Status (2026-12-24)

All results are from one phone (SQW100-1, BB10 10.3.3). Other phones can behave differently.

| Area | State | Notes |
|---|---|---|
| Boot from BB10 to the Android launcher | Works | Started from a BB10 app; returns to BB10 at the end |
| CPU and GPU | Works | 4 cores; Adreno 330 through Mesa freedreno; 60 fps user interface |
| Touch screen, keyboard, keyboard touchpad | Works | On-screen key bar and volume control for dead hardware keys |
| Wi-Fi and adb over Wi-Fi | Works | The chip stop (`rxctl` timeout) did not come back since the host-wake interrupt fix: 0 timeouts in a run of more than 21 hours |
| Google apps, Play Store, YouTube | Works | |
| Speaker | Works | Software boost with a limiter in the audio HAL |
| Mobile data (LTE) | Works | Own RIL over QMI and a BAM-DMUX driver; LTE icon, DNS and HTTP tested. Tested on one carrier only |
| Rear camera (Sony IMX135) | Partly | Preview and photo through libcamera (software ISP). No autofocus |
| Microphone | Partly | Handset microphone records; a workaround is needed for empty captures |
| Stability | Partly | Longest run: 24.6 hours, then a sudden reset. Some starts also stop in the first minutes |
| Battery temperature | Works | The gauge now reads the real battery sensor. The old value was up to 7 °C too low |
| Heat and battery | Partly | **Main open problem.** See "Contributing" |
| Calls, SMS, VoLTE | Not yet | `parts/12-volte` |
| Earpiece, headset, autofocus, sensors, front camera, flash | Not yet | |
| Bluetooth audio, GPS, USB in Android | Not yet | |

### News since 2026-12-15

- **Wi-Fi:** the host-wake interrupt is now "level high" (`parts/07-connectivity-power/wifi-irq`).
- **Battery:** the gauge shows the real temperature (`parts/13-heat/battery-temp`). Charging stops when the battery is hot.
- **CPU limits:** the CPU slows down in small steps, and also when the battery is warm. 480p video stays smooth.
- **Launcher:** corrections from Passport Linux v0.4.1 are in `parts/08-launcher`. The first two starts with them stopped
  early (54 s and 139 s), and a start with the old script was good for 4 hours. The cause is not known, so the old script is
  in use on the test phone for now (`parts/13-heat/RESETS.md`).
- **Test kernel bv6:** built, test on the phone in progress (`parts/13-heat/bv6`). It should correct a measured fault: in some starts, one CPU
  stays out of its power-saving state. It can also limit the number of display planes, for a test of cooler video.

## Contributing

Anyone is welcome to contribute. These are the open areas:

1. **Whole-SoC sleep on MSM8974 (biggest problem).** Under mainline Linux the SoC never enters its low-power
   state (RPM stats: vmin 0, xo shutdown 0). Android idles at about 500 mA with the screen on, and the chip
   reads 69-75 °C. s2idle works but saves only about 15 mA. What is missing: L2
   power collapse, the RPM sleep handshake (sleep-set votes), MPM wake-up interrupts and the clock source in
   sleep. If you know the downstream `msm-3.4`/`msm-3.10` sleep code or mainline msm8974 power work, please read
   `parts/13-heat/README.md`.
2. **Heat under load.** The four Krait cores share one voltage rail. Now: 1728 MHz ceiling and an 80 °C
   passive trip. The GPU memory-bus vote now follows the GPU clock (`parts/13-heat/gpu-pm`). Better ideas are
   welcome.
3. **Calls, SMS and VoLTE** over QMI on the built-in modem (`parts/12-volte`).
4. **Camera autofocus** (IMX135 module; the AF/OIS chip at I2C 0x24 does not answer) (`parts/13-camera`).
5. **Sensors, earpiece and headset audio.**

How to contribute: open an issue with what you know, or send a pull request against the part's folder. Read
`AGENTS.md` first: some rules protect the phone (never write the eMMC, the BB10 boot areas or the modem
calibration data).

You need a BlackBerry Passport with rooted BB10 10.3.3 to test. Most kernel and Android work can be done and
built without the phone.

## Known issues

The full list of what is broken, missing or not verified. The numbers in "Contributing" above are the biggest
of these. Notes for each item are in the part folder named in brackets.

### Power, heat and stability

- **No deep sleep.** The SoC never enters vmin or XO shutdown, so idle current is about 500 mA (screen on).
  Battery life is a few hours. (`parts/13-heat`)
- **s2idle saves little and can conflict with the watchdog.** s2idle saves only about 15 mA. The thermal
  sensor interrupt wakes the phone often. The user-space watchdog pet (`passport-alive`) is frozen during
  s2idle, so a sleep longer than the deadman time (180 s) resets the phone to BB10. (`parts/13-heat/RESETS.md`)
- **Heat after boot.** The first minutes after each boot (Google Play services, app updates) push the CPU to
  80 °C, and the cores drop to 600 MHz for about one minute. The cooling map jumps straight to its last state.
- **Video heat.** The battery gets warm in long videos (46-49 °C was measured). The GPU composes every frame because the display planes
  are not in use yet. Keep videos short. (`parts/13-heat/DISPLAY-LAYERS.md`)
- **GPU always powered.** GPU runtime suspend caused lockups and resets, so the GPU stays on (it costs about
  20 mA). (`parts/13-heat/gpu-pm`)
- **Silent resets back to BB10** (PMIC reasons `0x88110200` and `0x08100200`, a PS_HOLD drop), after 54 seconds in one start
  and after 24.6 hours in another. One reset of the same kind
  also happened in BB10 alone, with no Android launch. The cause is not known; no kernel log survives the
  reset. (`parts/13-heat/RESETS.md`)
- **The RIL can restart the phone.** A "SIM is added" event makes the RIL request a reboot, which returns the
  phone to BB10.
- **One hang after screen off** with the power key, with GPU autosuspend on. Not reproduced since.
- **No persistent kernel log** (no pstore/ramoops). Crash logs are lost at a reset.

### Telephony

- **Calls, SMS and VoLTE do not work.** On many networks 3G is off, so calls need VoLTE/IMS. (`parts/12-volte`)
- **Mobile data is only partly proven.** DNS and HTTP checks pass; full browsing was not tested because the test
  SIM had no data plan. IPv4 only (IPv6 is off on `rmnet0`). Tested on one carrier.
- **No APN list.** The carrier APN must be added by hand on a fresh install.

### Camera

- **No autofocus.** The lens stays at far focus. The AF/OIS chip at I2C 0x24 does not answer, probably because
  a power rail that BB10 turns on is not on in Linux. (`parts/13-camera`)
- Software ISP only: colours and speed are not tuned. No video recording tested.
- **No front camera, no flash.**

### Sound

- **No earpiece, no headset.** Only the speaker works.
- **Microphone:** the handset microphone records, but some captures are empty and need a workaround.
  (`parts/08-audio`)

### Hardware not supported yet

- Sensors (light, proximity, accelerometer, magnetometer): no auto brightness, no screen off in calls.
  (`parts/15-sensors`)
- Vibrator, notification LED, keyboard backlight.
- GPS, Bluetooth audio, USB in Android (adb works over Wi-Fi only).
- Touchpad: two-finger scroll in mouse mode does nothing. Wake by a keyboard key is not done. (`parts/06-input`)

### Software

- **Test builds only:** userdebug, SELinux permissive, adb on Wi-Fi (port 5555). Use them only on a network
  you trust.
- A swap entry in the fstab fails at boot (`swapon_all`); there is no swap.
- The Android build and the card setup are not reproducible from this repository alone yet: there is no
  one-command build, no script to extract firmware from your own phone, and no card install script.
- **No install guide.**
- Only tested on one phone (SQW100-1, BB10 10.3.3.3216).
- 86 scripts and source files have no SPDX header (they are GPL-3.0-or-later; see "Licence").

## How it works

1. BB10 starts from the internal storage, as usual.
2. A BB10 app (from Passport Linux, extended here) starts a loader. The loader stops BB10 and starts the Linux kernel.
3. The kernel is the Passport Linux kernel 7.3.8 with an Android configuration and some patches.
4. A small boot step does the hardware duties of the Passport Linux initrd. Then it starts Android's `init`.
5. Android uses the system, vendor and data partitions on the microSD card.
6. When Android stops, a watchdog lets the phone return to BB10.

Graphics use Mesa freedreno, minigbm and drm_hwcomposer. No vendor graphics blobs are used.

## Building

There is no one-command build yet. Each part has its own build notes. All steps run on a computer. None of them touch the phone.

You need Docker. The upstream sources are not in this repository; the build notes tell you which commit to clone.

### Kernel

- Source: the Passport Linux kernel (Linux 7.3.8), plus the patches in `parts/01-kernel-config/patches` and `parts/09-v03`.
- Toolchain: clang/LLVM 19 in a Debian trixie container (`parts/01-kernel-config/docker`).
- The kernel tree must be on a case-sensitive file system. On macOS, keep it in a Docker volume.
- Steps: `parts/01-kernel-config/build.md` (config merge and check, zImage, modules, dtbs, out-of-tree modules).

### Android

- LineageOS 19.1 in an Ubuntu 22.04 container (`parts/04-android-tree/build`).
- Build host: x86_64 Linux, about 250 GB free disk, 32 GB RAM (16 GB works with swap and a lower `-j`).
- Inside the container (`build/run.sh`):

  1. `sync.sh init`, then `PASSPORT_SYNC_CONFIRM=1 sync.sh sync`
  2. `apply-patches.sh /lineage`
  3. `install-device-tree.sh /lineage --tree`
  4. `stage-inputs.sh /passport-inputs /lineage` (kernel modules from the kernel build)
  5. `PASSPORT_BUILD_CONFIRM=1 build.sh` (targets `systemimage vendorimage ramdisk`)
  6. On the host: `export.sh <new folder>`

- `PASSPORT_GFX=mesa` adds Mesa freedreno and minigbm (`parts/05-graphics`).
- `parts/02-boot-glue/mk-android-initrd.sh` and `mk-dtb-android.sh` make the initrd and dtb from the build output.

The output is a kernel, an initrd, a dtb, and system and vendor images. There is no public guide yet to put them on a card or start them from BB10.

## Repository layout

The work is split into parts. Each part has its own folder in `parts/`.

| Folder | Contents |
|---|---|
| `parts/00-baseline` | Runbook to root BB10 and check the phone before any Linux boot |
| `parts/01-kernel-config` | Android kernel configuration fragment, kernel patches, build notes |
| `parts/02-boot-glue` | Boot step between the kernel and Android `init`, and the way back to BB10 |
| `parts/03-card-layout` | microSD card partition plan and the Android fstab |
| `parts/04-android-tree` | LineageOS 19.1 device tree, build environment, source patches |
| `parts/05-graphics` | Mesa, minigbm, drm_hwcomposer patches, lights HAL, video fix |
| `parts/06-input` | Key layouts, keyboard daemon, touchpad daemon |
| `parts/07-connectivity-power` | Wi-Fi, Bluetooth address, charger, battery, Wi-Fi overlay |
| `parts/08-audio` | Sound: ADSP, codec, kernel driver, audio HAL |
| `parts/08-launcher` | BB10-side launcher and installer scripts for Android |
| `parts/09-later-hardware` | Notes on hardware for later |
| `parts/09-v03` | Patches taken from Passport Linux v0.3 |
| `parts/09-volume-bubble` | Floating volume control app (the volume keys are dead on this phone) |
| `parts/10-key-bar` | On-screen key bar keyboard for Android |
| `parts/11-boot-helper` | BB10 app that shows "Boot to Android" and "Boot to Debian" |
| `parts/12-volte` | Modem, QMI, RIL, mobile data and VoLTE work |
| `parts/13-camera` | Rear camera: CAMSS kernel port, sensor driver, libcamera HAL |
| `parts/14-next-boot` | Test plan and files for the next test boot |
| `parts/15-sensors` | Sensor wiring notes |
| `parts/13-heat` | Heat, battery temperature, idle power, sleep and reset research, GPU and test kernel patches |
| `parts/16-heat` | CPU voltage work |

Other files:

| File | Contents |
|---|---|
| `AGENTS.md` | Rules for any person or coding agent who works here. Read it first |
| `HANDOFF.md` | Current state and a log of each test boot |
| `ROADMAP.md` | Phases, tasks and priorities |
| `docs/findings.md` | Facts from the upstream projects |
| `docs/harvest/` | Notes from other ports (bb2droid, msm8974 ports) |

## How the work is organised

- `AGENTS.md` gives the hard rules. Some examples: never write the eMMC, the BB10 boot areas or the modem calibration data. Keep the upstream hardware duties. Never commit firmware or keys.
- `HANDOFF.md` keeps the current state. Each working session updates it.
- Each part has a brief (`BRIEF.md`) and a report (`REPORT.md`) or plan file. A report tells what was done, what was run and what was not verified.
- Each change on the phone keeps a rollback file.

## What is not in this repository

- No firmware, no vendor blobs and no BB10 files.
- No keys (signing keys, SSH keys, watchdog keys).
- No built images (kernel, initrd, system, vendor, APKs).
- No files from other people's ROMs.
- No clones of the upstream reference repositories (`upstream/` is not included).

## Licence

PassDroid is licensed under the GNU General Public License, version 3 or (at your option) any later version
(GPL-3.0-or-later). The full text is in [`LICENSE`](LICENSE).

- A file without an SPDX header is GPL-3.0-or-later.
- A file with an SPDX header keeps that licence. Kernel code and device tree files are GPL-2.0. Files taken from
  Android or bb2droid are Apache-2.0.
- Patches to other projects (kernel, Mesa, minigbm, LineageOS) keep the licence and the author of that project.

## Credits

PassDroid is built on the work of these projects:

- Passport Linux (Blackberry-10-Linux-Passport): the BB10 to Linux hand-off, the loader, the BB10 app and the 7.3.8 kernel. PassDroid is built on top of it.
  <https://gitlab.com/blackberry-10-linux>
- bb2droid (LineageOS 19.1 on the BlackBerry Classic): build environment, card layout and installer ideas.
  <https://github.com/meowingwhitey/bb2droid>
- BBAndroids: LineageOS kernel and device trees for BlackBerry phones. They gave the camera, sensor and audio wiring.
  <https://github.com/BBAndroids/android_kernel_blackberry_msm8974>
- postmarketOS and the msm8974 mainline work: kernel configuration, modem and camera work on related phones.
  <https://github.com/msm8974-mainline/linux>, <https://github.com/MahanHD/postmarketos-amami>
- Roman Stratiienko: minigbm patches.
- GloDroid: the aospext build tool for Mesa and minigbm. <https://github.com/GloDroid>
- Mesa (freedreno): <https://gitlab.freedesktop.org/mesa>
- libcamera: camera pipeline and software ISP.
- LineageOS and the Android Open Source Project.
- AutoRoot v4 and bb10mt: root for BB10. <https://bb10.root.sx/blog/autoroot-v4>
- qcom32-volte: reference for the VoLTE work (read only; not included here).

