# Part 03: card layout — brief

## Goal

The microSD card layout for Android on the Passport, the Android fstab that matches it, and a
tool that plans and checks the layout on a computer.

## Inputs

- `upstream/bb2droid/installer/sdcard/` (layout, write plan, `sdcard.py` with its self-test) and
  `upstream/bb2droid/docs/architecture.md`, section "microSD card layout". The Classic's layout
  is the starting point.
- `upstream/Blackberry-10-Linux-Passport/launcher/initrd/install-card` and
  `install-card-test.sh`: how Passport Linux writes its card today, from inside the initrd, with
  a 1 GiB FAT partition first. `launcher/docs/install.md` for the user's side of it.
- `upstream/Blackberry-10-Linux-Passport/launcher/dts/qcom-msm8974pro-blackberry-passport.dts`:
  which SD host the card is on, and that the eMMC is off.
- `upstream/bb2droid/devices/classic/android/device/rootdir/etc/` for the Classic's fstab.
- `docs/findings.md`.

## Questions to answer (in `DESIGN.md`)

1. **Layout.** Partition table type, sizes, filesystems, labels. The first partition must be FAT
   and visible to BB10 (upstream uses 1 GiB; it holds downloads, logs and the install marker).
   Propose sizes for system, vendor and data for LineageOS 19.1 with room for Google apps.
2. **How Android names the partitions.** The kernel is mainline: no `by-name` links from a vendor
   driver, and the card's `mmcblkN` number is not fixed. Decide how the fstab and first-stage
   init find the partitions (platform path of the SD host, partition labels or UUIDs resolved by
   part 02's wrapper into stable links, GPT names) and say what Android 12L's first-stage mount
   supports. Give the source.
3. **Debian and Android.** Whether one card can hold both (Debian's root is found by the label
   `passport-root`) or each needs its own card. Propose; the user decides.
4. **How the card gets written.** On a computer (bb2droid's way), from the phone inside the
   initrd (Passport Linux's way), or both. Say what each needs from parts 02 and 08.
5. **Safety.** The writer must refuse anything that is not the microSD card, and must never be
   able to address the eMMC.

## Deliverables (all in `parts/03-card-layout/`)

1. `DESIGN.md`.
2. `layout.json`: the layout as data (partitions, sizes, types, labels, disk signature if MBR).
3. `fstab.passport`: the Android fstab for part 04, with first-stage flags where needed.
4. `cardplan.py`: given a card size, prints the partition plan and refuses cards that are too
   small; `selftest` mode; no writing to devices at all in this part.
5. `REPORT.md`.

## Out of scope

Writing a real card, the ramdisk wrapper (part 02), image contents (part 04).

## Done when

`python3 -I cardplan.py selftest` passes, the fstab and `layout.json` agree with each other (the
self-test checks this), and `DESIGN.md` answers the five questions with sources.
