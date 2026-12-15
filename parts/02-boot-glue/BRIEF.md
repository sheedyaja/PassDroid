# Part 02: boot glue — brief

## Goal

Everything between "the kernel has started" and "Android's init is running", plus the way back to
BB10. The upstream initrd does hardware work that Android's init knows nothing about; this part
keeps that work and then hands over to Android instead of systemd.

## Inputs

- `upstream/Blackberry-10-Linux-Passport/launcher/initrd/` (`init`, `mb-end`, `mk-initrd.sh`,
  `install-card`), `launcher/dts/` (`mk-dtb.sh`, the main `.dts`, `handoff-node.dtsi`),
  `launcher/docs/how-it-works.md` and `debugging.md`, `launcher/bb10-scripts/linux-go.sh`.
- `upstream/Blackberry-10-Linux-Passport/image/files/usr/lib/systemd/system-shutdown/50-passport-mb-end`:
  how Debian's reboot and power-off return to BB10.
- `upstream/bb2droid/android/ramdisk/mk-q20-ramdisk.py` and
  `upstream/bb2droid/devices/classic/android/device/rootdir/`: how the Classic repacks an Android
  ramdisk and what its init scripts do at boot. Reference only.
- `docs/findings.md`, sections "The upstream initrd's duties" and "Watchdogs".
- Part 03 owns the card layout. Assume: partition 1 FAT (BB10's), then system, vendor, data, all
  on the microSD card, found by card type `SD`, never by a fixed `mmcblkN` number. Write what you
  need from part 03 under "Requests".

## Design questions to answer (write the answers in `DESIGN.md`)

1. **Who is PID 1.** Android's first-stage init expects to be PID 1 started from the ramdisk. The
   likely shape: our wrapper is `/init` (busybox sh), does the hardware duties, then `exec`s
   Android's own init, kept under another name. Check what Android 12L's first-stage init needs
   from its environment (mounted `/dev`, `/proc`, `/sys`; fstab location; `androidboot.*`
   arguments; whether it tolerates being exec'ed after another program mounted those) and say
   what you based that on.
2. **Kernel modules.** The wrapper loads them from the ramdisk as today. Say which must also be
   reachable later (for example Wi-Fi firmware reloads after the ramdisk is gone) and where they
   should live on the vendor partition.
3. **Wi-Fi firmware.** It is copied from the user's own BB10 and today lives only in the initrd.
4. **Back to BB10.** Reboot, power-off, a failed boot, and a thermal trip must all end in BB10.
   Design the Android side: an init `.rc` trigger on shutdown, a replacement for `mb-end`, and
   what happens if Android's init itself dies.
5. **Logs without USB.** How init progress reaches pstore and the card's FAT partition so a
   failed boot can be read from BB10 afterwards.
6. **Boot arguments.** Which `androidboot.*` and other arguments the dtb needs; how to add them
   in `mk-dtb.sh`'s flow without changing the length-sensitive `kx.tzc` / `kx.tzp` placeholders.

## Deliverables (all in `parts/02-boot-glue/`)

1. `DESIGN.md`: answers to the questions above, each with its source.
2. `init-wrapper`: the busybox `/init`. Derived from upstream's `init`; keep its order, its
   delays and its comments explaining why.
3. `mb-end-android` (or the upstream `mb-end` reused, with the reason).
4. `init.passport.boot.rc`: the Android init fragment for the shutdown path and anything else
   that must happen on the Android side at boot (for part 04 to include).
5. `mk-android-initrd.sh`: builds the initrd from an Android ramdisk image, busybox, the modules
   for one kernel release, the firmware and the wrapper. Same compression constraints as
   upstream's `mk-initrd.sh`.
6. `dtb-android.md` plus a patch or wrapper script for the dtb build: the Android boot arguments.
7. `test.sh`: host tests that run the wrapper against a fake `/sys` and fake commands, in the
   style of upstream's `install-card-test.sh`, covering: normal path, no card, missing system
   partition, module load failure, and that each failure ends in the return-to-BB10 step.
8. `REPORT.md`.

## Out of scope

Kernel config (part 01), partition sizes and fstab contents (part 03), the Android device tree
(part 04), anything on a phone.

## Done when

`test.sh` passes on this machine, `DESIGN.md` answers all six questions with sources, and the
report lists what only a phone can confirm.
