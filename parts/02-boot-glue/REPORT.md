# Part 02: boot glue — report
Date: 2026-12-10   Worked by: coding agent. Saved to disk by the coordinating session, which re-ran `sh test.sh` (PASS 174, FAIL 0).

## Summary

A busybox `/init` wrapper keeps the upstream initrd's hardware duties in upstream's order, with
the delays and the comments that explain them. It checks the microSD card as part 03 asks, undoes
its own mounts, and `exec`s Android 12L's first-stage init, which the build keeps in the initrd as
`/android-init`.

The Android side is `init.passport.boot.rc` and two vendor scripts. They feed the hand-off
driver's deadman, log boot milestones to the card's FAT partition, and import firmware for use
after the ramdisk is gone. Every reboot and power-off ends in the hand-off driver's own exit
(`mb-end-android`); Android's reboot syscall is never reached.

Also delivered: an initrd builder, a dtb wrapper around upstream's unchanged `mk-dtb.sh`,
`DESIGN.md` (six questions, with sources) and host tests. **Nothing has run on a phone.**

### Dead power and volume buttons (user, 2026-12-10)

Upstream's recovery from a silent hang is a 30 s power hold, which this phone does not have.
This is the written reason for changing an AGENTS.md rule-3 duty:

- The wrapper no longer writes `deadman=0` in normal boots. It arms 180 s in every boot and pings
  `alive` before every sleep and after every module load; the last ping is just before the exec.
- After the hand-over, the Android service `passport-alive` (started at `early-init`) pings every
  15 s. Each ping first does a `setprop`, so a wedged init also stops the pings.
- If the boot never completes, the pings stop after 1200 s of uptime
  (`androidboot.passport.boot_budget`, 0 = none, for development). A boot that loops therefore
  returns to BB10 by itself.
- `maxrun` is 0 in normal boots (the pings cover hangs; a hard cap would end normal use). With
  `kx.test=1` it is 2400 s, as upstream.
- `kx.deadman=N` (60..3600) overrides the interval for development boots.
- Nothing waits for a key.

### Part 03's requests

- The dtb gets `aliases { mmc0 = &sdhc_2; mmc1 = &sdhc_3; }`; sdhc_1 stays disabled.
- The boot arguments get `androidboot.hardware=passport`.
- Before the exec, after `sdhci-msm` and the 5 s wait, the wrapper checks that `mmcblk0` exists,
  has card type `SD`, resolves under `/f98a4900.mmc/` and not `f9824900`, and has p2, p3 and p5
  (waiting up to 10 s, pinging). Otherwise it logs the reason to kmsg and the FAT partition, then
  runs mb-end.
- The wrapper relies on nothing it creates in `/dev`, and unmounts every mount it made before the
  exec (`devices.cpp` makes no by-name links without PARTNAME; `switch_root.cpp` dies on leftover
  mounts).
- Deviation: failure reasons go to `ANDROID-BOOT-LOG.txt` on p1, not `INSTALL-LOG.txt`, which
  stays the installer's file.
- The install hook (request 5) is not in the wrapper; see Open questions.

### Changes to upstream duties (AGENTS.md rule 3)

| Upstream | Here | Reason |
|---|---|---|
| `deadman=0`, `maxrun=0` in normal boots | `deadman=180` always, plus alive pings; `maxrun` unchanged | dead power key |
| `sleep 600` once after `mb-end`, then falls through | waits for the reset in a loop | the fall-through would carry on booting after a failure if the reset were late |
| `switch_root` to Debian, Debian installer, NetworkManager fix-up | card checks, unmount everything, `exec /android-init` | Android; first stage's `SwitchRoot` dies on leftover mounts |
| console font | dropped | cosmetic |

Kept unchanged, in order and with their comments: busybox install; the proc, sys, dev and tmp
mounts; `/proc/sys/kernel/modprobe`; `bb10_spf2` first (non-fatal), then the wait until uptime
15 s; `sdhci-msm` (fatal), 5 s, `brcmfmac` (fatal); VADC with `kx.vadc=1`, the battery zone,
`hci_uart` and `rfcomm`; the signal trap to mb-end; the 30 s `wlan0` wait; upstream's `mb-end`,
copied verbatim.

## Deliverables

| File | What |
|---|---|
| `DESIGN.md` | Answers to the six questions, the dead-button constraint, the driver semantics, sources |
| `init-wrapper` | The initrd's `/init` (GPL-3.0-or-later, derived from upstream `initrd/init`). Root paths redirect only when not PID 1 and `PW_ROOT` is set (host test); refuses otherwise |
| `mb-end` | Upstream's `initrd/mb-end`, unchanged |
| `mb-end-android` | `/vendor/bin`: kmsg and FAT log line, sync, SysRq `u`, sync, `deadman=1`, unbind, hold 120 s |
| `init.passport.boot.rc` | Starts `passport-alive` at early-init; sets the modprobe path; at post-fs mounts FAT at `/mnt/vendor/passport-fat` and the firmware tmpfs at `/mnt/vendor/passport-fw`; logs milestones; `on shutdown` → `exec mb-end-android` |
| `passport-boot.sh` | `/vendor/bin`: `alive-loop`, `fat-mount`, `mark`, `fw-import` |
| `passport-modprobe` | `/vendor/bin`: `modprobe -d /vendor/lib/modules "$@"` |
| `mk-android-initrd.sh`, `cpio-merge.py` | Build `initrd.xz` from Android's `ramdisk.img`, busybox, modules, firmware (`PHONE_FW=1` as upstream) and the wrapper; xz with CRC32. Refuses replacing Android files, a ramdisk without `fstab.passport` or the first-stage mount points, any `modules.load` |
| `mk-dtb-android.sh`, `dtb-android.md` | Run upstream's unchanged `mk-dtb.sh` on a temporary copy, with `BOOTARGS_EXTRA` and the aliases node. Refuses `kx.tzc`, `kx.tzp`, `kx.spin` and characters that would break the sed |
| `test.sh` | Host tests |

Boot arguments added: `androidboot.hardware=passport androidboot.selinux=permissive
androidboot.init_fatal_panic=true androidboot.passport.boot_budget=1200
firmware_class.path=/mnt/vendor/passport-fw printk.devkmsg=on panic=0`.

## What was run

All on the Mac: bash 3.2 as `/bin/sh`, dash, python3, xz, dtc, fdtget. No busybox, Linux host,
kernel tree or Android build.

`sh test.sh` → **PASS 174, FAIL 0**, under both shells, with fake `mount`, `umount`, `modprobe`,
`sleep`, `sync`, `dmesg`, `mb-end` and `android-init`; the fake `sleep` advances a fake uptime and
records the driver's parameters at each call. Covered:

- Normal path: exec reached, no mb-end; deadman 180, never 0; maxrun 0; a ping before every sleep;
  `bb10_spf2` first; `sdhci-msm` not before uptime 15; `brcmfmac` at least 5 s later; mounts undone
  before exec, `/sys` last; FAT boot counter, pstore copy, initrd log.
- `kx.test=1` (maxrun 2400, deadman 180); `kx.deadman=300` applied, `5` and `0` ignored.
- Card problems: no card; eMMC as `mmcblk0`; SD type on the eMMC host (refused, nothing mounted);
  missing p2 (reason to FAT, pings while waiting); missing p5; FAT not mountable.
- Module failures: `sdhci-msm` and `brcmfmac` end in mb-end; `bb10_spf2` failure not fatal.
- Stalled wrapper: deadman stays 180, no ping after the stall, no exec.
- No `wlan0` (boot goes on after 30 s), no `/android-init`, `/tmp` busy: each ends in mb-end with
  the deadman armed.
- `mb-end-android` against a fake root; `alive-loop` (pings while booting and after; stops at the
  budget and logs why; budget 0 pings throughout; stops on `sys.powerctl` and on `setprop`
  failure; fresh budget when `boot_completed` is cleared).
- `mk-dtb-android.sh`: upstream's bootargs edits replayed on upstream's template line; `kx.tzc`
  and `kx.tzp` unchanged; 425 bytes (limit 1024); aliases node compiled with dtc and read back.
- `mk-android-initrd.sh` with a fake ramdisk and stand-in busybox and depmod; contents and
  refusals checked.

Also: a mutation check (writing `deadman=0`, removing the pings from the 15 s wait, removing the
15 s wait each made `test.sh` fail); `bash -n` and `dash -n` on every script; the AOSP
android12L-release init and fs_mgr sources and the driver source read in scratch.

## Not verified

- Anything on a phone.
- The wrapper under busybox ash or as a real PID 1.
- `mk-android-initrd.sh` with a real LineageOS ramdisk, busybox and depmod; `mk-dtb-android.sh`
  end to end.
- That first stage starts cleanly after the wrapper (source reading only), and its timing.
- The 1200 s boot budget.
- That `exec` in `on shutdown` blocks `DoReboot`, and that SysRq `u` leaves ext4 and FAT clean.
- What the kernel's reboot/power-off syscall (PS_HOLD) does on this phone; it may really power off.
- That `panic=0` with `init_fatal_panic` stops the watchdog pets (from memory).
- `hw_protection=reboot` under Android, `firmware_class.path`, `fw-import`, `passport-modprobe`.
- The driver source was read from the kernel repo's `main` on 2026-12-10, not part 01's pinned commit.
- SELinux: everything on the Android side runs as `u:r:su:s0` (userdebug, permissive).

## Open questions

1. Where does the card writer live: a wrapper hook or part 08's flow? If the wrapper, busybox also
   needs `dd`, `xzcat`, `sha256sum`, `blockdev`, `mkdosfs`.
2. A reboot notifier in `passport-handoff`, only if M2 shows the SysRq-`u` path is not enough.
3. The deadman and boot-budget values need measuring at M2.
4. The pstore console is only 8 KiB.
5. With a dead power key, can the charger wake a phone that really powered off? (The user reports
   the phone starts when a cable is plugged in.)

## Requests to other parts

**Part 01:** enable `SECURITY_SELINUX` (first stage dies without selinuxfs); `MAGIC_SYSRQ`, keep
`PANIC_TIMEOUT=0`; keep `PSTORE`, `PSTORE_CONSOLE`, `PSTORE_RAM`, add `PSTORE_PMSG`; keep
`BLK_DEV_INITRD`, `RD_XZ`, `DEVTMPFS`, `VFAT`, `TMPFS`; record the commit of
`passport-handoff.c`; confirm `mmc_alloc_host` takes the host index from the `mmc` alias.

**Part 03:** nothing new. Part 02 uses `ANDROID-BOOT-LOG.txt` and `android-logs/` on p1.

**Part 04:** install `init.passport.boot.rc` (imported from `init.passport.rc`) and
`passport-boot.sh`, `mb-end-android`, `passport-modprobe` in `/vendor/bin`, mode 0755; provide
`/sbin/reboot` and `/sbin/poweroff` that run `mb-end-android "kernel hw_protection"`; ship
redistributable firmware (`qcom/a330_pfp.fw`, `a330_pm4.fw`, `regulatory.db*`) in
`/vendor/firmware`, never the three phone files; later-needed modules in `/vendor/lib/modules`
with `modules.dep`, no `modules.load` in the ramdisk; the ramdisk must have `/fstab.passport` and
not `/bin`, `/sbin`, `/lib`, `/tmp`, `/fat`, `/android-init`; SELinux policy for a user build; no
`init.svc_debug.no_fatal.*` in normal builds.

**Parts 06/07:** no flow may depend on the power or volume keys; avoid a Wi-Fi HAL that unloads
and reloads `brcmfmac`.

**Part 08:** put the three phone firmware files on the card's FAT under `passport-firmware/brcm/`.

**Part 00:** measure the time from the last `alive` write until BB10 is back. Only with the user's
consent: check whether a PS_HOLD reboot lands in BB10 or powers the phone off.

## First boots on the phone (2026-12-11)
- Boot 1 and 2: the wrapper worked and handed over at 31-32 s; first-stage init then died ("device-mapper device not
  found after polling timeout", "Failed to mount required partitions early") and reset the phone into BB10. In the
  first stage init_fatal_panic has no effect: it reboots at once.
- The reset clears RAM: the ramoops area reads all zeros from BB10 (qload --peek), so pstore does not work here.
  `kx.klog=1` (BOOTARGS_EXTRA) writes the kernel log live to the card: android-logs/boot-N/kmsg.txt.
- Fix: the wrapper loads dm-mod (and dm-verity). test.sh's host run covers it with a stand-in modprobe.
