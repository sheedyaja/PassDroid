<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 03: card layout — design

Date: 2026-12-10. Nothing here has been tried on a phone or a real card.

Sources are named where they are used. The short names are:

| Name | What | How it was read |
|---|---|---|
| PL | `upstream/Blackberry-10-Linux-Passport` @ 015cc4b | local clone: `launcher/initrd/init`, `install-card`, `install-card-test.sh`, `launcher/docs/install.md`, `launcher/dts/qcom-msm8974pro-blackberry-passport.dts` |
| B2D | `upstream/bb2droid` @ c9880b8 | local clone: `installer/sdcard/` (README, `sdcard.py`, `sdcard-write.sh`), `docs/architecture.md` "microSD card layout", `devices/classic/android/device/rootdir/etc/fstab.classic` |
| AOSP | `platform/system/core`, branch `android12L-release` | fetched on 2026-12-10 from the GitHub mirror `aosp-mirror/platform_system_core` (raw files): `init/first_stage_init.cpp`, `init/first_stage_mount.cpp`, `init/block_dev_initializer.cpp`, `init/devices.cpp`, `fs_mgr/fs_mgr_fstab.cpp`. Read through a fetch tool that summarises; the points below are the ones it quoted or described line by line |
| LNX | mainline Linux, `torvalds/linux` master | fetched on 2026-12-10: `drivers/mmc/core/block.c`, `drivers/mmc/core/host.c`, `drivers/mmc/host/sdhci-msm.c`, `arch/arm/boot/dts/qcom/qcom-msm8974.dtsi`. **Not** the Passport kernel tree (7.3.8 + 21 commits, not cloned here); part 01 should confirm the same lines there |
| CFG | `upstream/passport_defconfig.snapshot` | local |

## 1. Layout

MBR partition table with a fixed disk signature `0x50414e44` (the same on every card; not an
identifier). p1 is exactly where Passport Linux puts its FAT; everything after it starts on a
4 MiB boundary (a common SD allocation unit, as in B2D). The last 4 MiB of the card are left
unused (B2D does the same, against cards whose real size is a little off).

| # | Kind | Type | Start | Size | FS | Label | Android | Contents |
|---|---|---|---|---|---|---|---|---|
| 1 | primary | 0x0c FAT32 LBA | sector 2048 (1 MiB) | 1 GiB | vfat | `PASSPORT` | not mounted | BB10's view of the card: downloads (image files), `INSTALL-LOG.txt` and boot logs, install marker |
| 2 | primary | 0x83 | MiB 1028 | 4 GiB | ext4 | `android-system` | `/system` (first stage, system-as-root) | `system.img` |
| 3 | primary | 0x83 | MiB 5124 | 512 MiB | ext4 | `android-vendor` | `/vendor` (first stage) | `vendor.img` |
| 4 | extended | 0x0f | MiB 5636 | to the end | – | – | – | container for 5 and 6 |
| 5 | logical | 0x83 | MiB 5640 (EBR at 5636) | the rest, at least 4 GiB | ext4 | `android-data` | `/data` (mount_all, formattable) | user data |
| 6 | logical | 0x83 | at the end (EBR 4 MiB before) | 8 GiB default, min 4 GiB | ext4 | `passport-root` | never | Debian root; **only on a card shared with Debian** |

Minimum card: 9740 MiB Android only (a "16 GB" card is about 15200 MiB); 17936 MiB shared with
an 8 GiB Debian root (a "32 GB" card). `cardplan.py` computes both and refuses smaller cards.

Why these choices:

- **MBR, not GPT.** Both cards known to work with BB10 are MBR: PL's (FAT + one Linux
  partition) and B2D's (FAT + three Linux partitions). BB10 has to read p1 (B2D: BB10 reading the
  card at the hand-off keeps its supply on; PL: the app downloads the image to it). Nothing tells
  us how BB10 treats a GPT or a hybrid MBR. Section 2 has the GPT alternative.
- **p1 identical to PL's** (`install-card`: `P1_START=2048`, `P1_SECTORS=2097152`, `P1_TYPE=12`,
  label `PASSPORT`). A card that already runs Passport Linux keeps its FAT and the files on it when
  it is converted, so the installer can read the Android images from it instead of from RAM
  (section 4). 1 GiB is the brief's size.
- **An extended partition with logical p5 (and p6).** An MBR has four primary slots; a card
  shared with Debian needs five data partitions. Using the same numbering on an Android-only card
  (p5 for /data even when there is no p6) means **one fstab for both cases**. Cost: BB10 has
  never been shown an extended partition on this phone (it has to ignore it, as it ignores 0x83);
  see "Not verified". CFG has `CONFIG_MMC_BLOCK_MINORS=32`, enough for p1 to p6.
- **Sizes.** From memory, not measured: a LineageOS 19.1 32-bit ARM system image is about
  1.5 GB, and Google apps (MindTheGapps 12.1, arm) add a few hundred MB; B2D used 3 GiB without
  Google apps. 4 GiB leaves room for Google apps and growth. Vendor holds Mesa (freedreno),
  gralloc, drm_hwcomposer, HALs, kernel modules and the user's firmware: tens of MB;
  512 MiB is generous and cheap. No `product`/`odm`/`system_ext` partitions (folded into system and
  vendor, as B2D does), no `metadata` (no encryption, no checkpointing), no `super`/dynamic
  partitions (they need dm-linear in first stage and a `super` image; nothing gained here).
  **Part 04 must set** `BOARD_SYSTEMIMAGE_PARTITION_SIZE := 4294967296` and
  `BOARD_VENDORIMAGE_PARTITION_SIZE := 536870912`.
- **Labels** are for people and for Debian. Nothing on the Android side finds a partition by
  label. Debian's initrd finds its root with `findfs LABEL=passport-root` (PL `init`), so no
  Android partition may carry that label; `cardplan.py` checks this in `layout.json`, and the
  installer must make sure the images do not carry it either.

## 2. How Android names the partitions

### What Android 12L's first-stage mount supports (AOSP)

- First-stage init mounts its own **tmpfs on `/dev`** (and `devpts`, `proc`, `sysfs`,
  `selinuxfs`) at the start of `FirstStageMain`; failures are collected and then fatal
  (`init/first_stage_init.cpp`). Anything an earlier program put into `/dev` is hidden by that
  tmpfs, so **symlinks made by part 02's wrapper under `/dev` do not survive** into Android.
- The first-stage fstab is the default fstab filtered to `first_stage_mount` entries
  (`ReadFirstStageFstab`, `init/first_stage_mount.cpp`). Its path comes from `GetFstabPath`
  (`fs_mgr/fs_mgr_fstab.cpp`): for the boot config keys `fstab_suffix`, `hardware`,
  `hardware.platform` it tries `/odm/etc/fstab.`, `/vendor/etc/fstab.`, `/system/etc/fstab.`,
  `/first_stage_ramdisk/system/etc/fstab.`, `/fstab.`, `/first_stage_ramdisk/fstab.`. With
  `androidboot.hardware=passport`, first stage reads `/fstab.passport` from the ramdisk and
  second stage `/vendor/etc/fstab.passport`.
- For each first-stage entry, init takes **the basename of `blk_device`** as the name it waits
  for (`GetDmVerityDevices`: `devices->emplace(basename(fstab_entry.blk_device.c_str()))`).
- It then regenerates uevents and matches block uevents by name: the uevent's `PARTNAME` if it
  has one, otherwise **the last element of the uevent path** (e.g. `mmcblk0p2`). It polls 10 s for
  missing ones and fails if any are still missing (`BlockDevInitializer::HandleUevent`,
  `InitDevices`, `init/block_dev_initializer.cpp`).
- A matched block device gets the node `/dev/block/<basename of the uevent path>`
  (`DeviceHandler::HandleUevent`, `init/devices.cpp`), plus links from
  `GetBlockDeviceSymlinks`: the platform device is found by walking up the sysfs path to the first
  directory whose `subsystem` is `bus/platform` (or amba), minus `/devices/platform/`; then
  `/dev/block/platform/<dev>/by-name/<PARTNAME>` if there is a PARTNAME, plus
  `/dev/block/by-name/<PARTNAME>` if `<dev>` is a boot device; without a PARTNAME, a boot device
  gets `/dev/block/by-name/<kernel name>`; always `/dev/block/platform/<dev>/<kernel name>`.
- Boot devices come from bootconfig `boot_devices`/`boot_device`, the kernel command line
  `androidboot.boot_devices` (comma-separated) or DT, `androidboot.boot_device`, or else are
  derived from fstab paths of the form `/dev/block/<type>/<dev>/by-name/...`
  (`GetBootDevices`, `ExtraBootDevices`, `fs_mgr/fs_mgr_fstab.cpp`). (The fetch tool's reading of
  exactly which command-line key is consulted was not fully clear; not needed by this design.)
- `blk_device` is taken literally: **no `LABEL=`, `UUID=` or `PARTUUID=`** (`fs_mgr_fstab.cpp`).

So with an MBR (no PARTNAME) every path Android can create contains the kernel name
`mmcblkNpM`. Labels and UUIDs are not usable. Wrapper symlinks under `/dev` are lost.

### What the kernel does with the number (LNX)

- The disk is named `"mmcblk%u", card->host->index` (`drivers/mmc/core/block.c`
  `mmc_blk_alloc_req`). The ida-allocated index only chooses the minor numbers.
- `host->index` is the DT alias `mmcN` if there is one; otherwise the lowest free number above
  the highest `mmc` alias (`mmc_alloc_host`, `mmc_first_nonreserved_index`,
  `drivers/mmc/core/host.c`).
- `qcom-msm8974.dtsi` has **no `/aliases` for mmc**; `sdhc_1: mmc@f9824900` (eMMC),
  `sdhc_2: mmc@f98a4900` (microSD on the Passport), `sdhc_3: mmc@f9864900` (Wi-Fi SDIO on the
  Passport) under `soc: soc`. The Passport dts adds no aliases either (PL).
- `sdhci-msm` sets `PROBE_PREFER_ASYNCHRONOUS` (`drivers/mmc/host/sdhci-msm.c`). Today the SD
  card and the Wi-Fi SDIO host are numbered in whatever order the two probes finish, which is
  why PL finds the card by `device/type = SD` and the brief says the number is not fixed.

### Decision

**MBR, and a DT alias `mmc0 = &sdhc_2` in the Android dtb**, which makes the card `mmcblk0` on
every boot. The fstab then uses `/dev/block/mmcblk0p2`, `p3`, `p5` like B2D's `fstab.classic`,
first stage finds them by basename, and second-stage ueventd creates the same nodes. No
`androidboot.boot_devices` needed. As a guard, the wrapper checks before it starts Android's init
that `mmcblk0` really is the SD card on `f98a4900.mmc` and has partitions 2, 3 and 5; otherwise it
fails back to BB10 with the reason written to the FAT (requests to part 02).

Alternatives considered:

| Option | Works with 12L first stage? | Why not chosen |
|---|---|---|
| `/dev/block/mmcblkNp*` with no alias | yes, if N happens to match | N depends on async probe order |
| Wrapper makes `/dev/block/by-name/*` links | no | first stage mounts a new tmpfs on `/dev`; matching is by uevent name anyway |
| Wrapper rewrites `/fstab.passport` in the ramdisk with the N it found | first stage yes | second stage reads the read-only `/vendor/etc/fstab.passport` (the ramdisk is gone after the switch to `/system`); `/data` would still need N |
| `LABEL=` / `UUID=` in the fstab | no | fs_mgr does not support them |
| **GPT with partition names** (`system`, `vendor`, `userdata`) + hybrid MBR whose first entry is the FAT for BB10 | yes: PARTNAME match in first stage; fstab `/dev/block/platform/soc/f98a4900.mmc/by-name/system` makes that the boot device automatically (`ExtraBootDevices`), or `androidboot.boot_devices=soc/f98a4900.mmc` + `/dev/block/by-name/system` | Fallback if the alias cannot be used. Costs: BB10 and a hybrid MBR untested; busybox has no GPT tool (the installer would build headers and CRCs itself); a backup GPT at the end of the card; the platform-device string `soc/f98a4900.mmc` is inferred from LNX and must be confirmed on the phone (`readlink -f /sys/block/mmcblk*` under Debian) |

## 3. Debian and Android: one card or one each (the user decides)

Both options use the same layout; on an Android-only card p6 is simply absent, so the Android
fstab does not change with the choice.

| | A: a card each | B: one card for both |
|---|---|---|
| Card | Android ≥ 16 GB; Debian card unchanged | ≥ 32 GB (17936 MiB with an 8 GiB Debian root) |
| Switching systems | power into BB10, open the back cover, swap the card (the Passport has one slot) | choose in the BB10 app (part 08) |
| Debian | upstream image and `install-card` unchanged; its partition is the rest of the card, as upstream makes it | root fixed at its partition size (8 GiB proposed; the image is about 2.75 GB raw going by install-card's progress example); upstream `install-card` **must not be used** on this card: it rewrites the whole table (p1 + "rest of card") and would erase Android |
| Installers (part 08) | Android installer only | Android installer writes only p2, p3, p5; a new Debian installer mode writes only p6; a full install (re-partitioning) erases both and must say so |
| Risk | a broken Android install cannot touch the working Debian card | a bug in either installer can erase the other system |
| Wrong card in the slot | safe: Android's wrapper finds no p5 and returns to BB10; Debian's initrd finds no `passport-root` and returns to BB10 | n/a |

**Recommendation: A (a card each) now, B later if wanted.** During bring-up (M1 to M4), Debian
is the known-good baseline. It should stay on its own card, written by the unchanged upstream
installer. A 16 GB card is enough. Because p6 is already in the layout, part 08 can offer B
without changing Android's fstab or numbering.

## 4. How the card gets written

| | On the phone, in the initrd (PL's way) | On a computer (B2D's way, adapted) |
|---|---|---|
| How | The BB10 app downloads `android-system.img.xz`, `android-vendor.img.xz` and their `.sha256` companions (PL's three-line format) to p1 and writes a marker; the next boot's initrd wrapper runs an `install-android` script modelled on PL's `install-card`: checks, then MBR + EBRs, (FAT if needed), images to p2/p3, zeros at the start of p5, readback | A tool makes a card **image file** (sparse) from the plan and images; the user writes it with their own tool and card reader |
| Needs | part 02: the wrapper's install hook, busybox applets (`dd`, `xzcat`, `sha256sum`, `blockdev`, `mkdosfs`), the target checks below, the Android dtb (for the `mmc0` alias). Part 08: download, marker, progress in the app | part 08: the image-file tool and instructions. No USB under Linux on the Passport, so B2D's "stream through the phone" path does not carry over; writing raw from QNX is not proposed (QNX also sees the eMMC) |
| Safety | our checks run on the phone, on the real device | out of our hands once the user picks a disk |

**Recommendation: on the phone, in the initrd.** That is what PL users already do, it needs no
computer (M5), and it is the only way where the target checks below can be enforced.
The computer path stays an optional developer tool that writes files only (as B2D's
`sdcard-write.sh` refuses `/dev`).

Details for the phone-side writer (part 02 / part 08):

- **Keep p1 when it is already PL-shaped.** If the MBR's first entry is start 2048, 2097152
  sectors, type 0x0c, and p1 mounts as vfat, keep it. Steps: unmount p1, write the table from
  byte 440 (disk signature, four entries, `55 aa`) and the EBRs, `blockdev --rereadpt`, remount
  p1 read-only (same place, same file system), then stream the images from it into p2 and p3.
  No RAM copy and no limit from RAM size. Otherwise (a card BB10 formatted, often exFAT on SDXC),
  do as `install-card` does: copy the compressed images to RAM (check `MemAvailable`), write the
  table, `mkdosfs -F 32 -n "PASSPORT   "` on p1, then write.
- **`/data`:** write zeros over the first 4 MiB of p5 so Android formats it on first boot
  (`formattable`; B2D zeros the start of userdata for the same reason).
- **Readback:** sha256 of the first `raw bytes` of p2 and p3 against the companion (as
  `install-card` does for its image).
- **Size:** the plan is made for the card's size as read on the phone (`blockdev --getsize64`)
  and the writer refuses if the size changed. The numbers are `cardplan.py plan --card-bytes N`;
  the writer may compute them in shell, but `cardplan.py selftest` is the reference and the
  shell version should be tested against its output.

## 5. Safety

The writer must not be able to address the eMMC, and must refuse anything that is not the
microSD card. In layers:

1. **The eMMC does not exist for Linux.** `&sdhc_1 { status = "disabled"; }` in the Passport dts
   (PL). The Android dtb must keep it so (part 02); the kernel config must not add a way around it
   (part 01).
2. **The writer's target rules**, implemented and tested as `check_target()` in
   `cardplan.py` (the reference for the shell version). A device is refused unless all hold:
   - the name is a whole MMC disk, `mmcblk<N>` (not a partition, not `boot0/1`, not `rpmb`);
   - it is `mmcblk0`, the name the fstab uses (so the installer runs with the Android dtb);
   - `/sys/block/<name>/device/type` is `SD` (an eMMC reports `MMC`);
   - its sysfs path is under `f98a4900.mmc` and does not contain `f9824900` (the eMMC host);
   - its size is the size the plan was made for.
3. **After the table is written**, before any image is written, the writer reads
   `/sys/block/mmcblk0/mmcblk0p<N>/start` and `size` for p1 to p6 and compares them with the plan.
   Images go only to the partition nodes (`/dev/mmcblk0p2`, `p3`), never to the whole disk at an
   offset. The only whole-disk writes are the MBR sector and the EBR sectors at the plan's LBAs.
4. **Consent:** as in PL, the install runs only when the image files **and** the marker written
   by the app after the user confirmed "erase" are both on p1.
5. **Off the phone:** `cardplan.py` opens no device and writes no file. It refuses input paths
   under `/dev`, `/sys` and `/proc`, and its selftest parses its own source to reject any writing
   call, `os.*` call outside a short read-only list, non-read `open()`, or import of `subprocess`,
   `shutil`, `fcntl`, `mmap`, `ctypes`, `socket`. A computer-side image tool may write only
   ordinary files and must refuse `/dev` paths, as B2D's `sdcard-write.sh` does.
