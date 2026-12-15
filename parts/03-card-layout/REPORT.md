# Part 03: card layout — report
Date: 2026-12-10   Worked by: coding agent, wave 1. Saved to disk by the coordinating session, which re-ran the self-test (73 passed, 0 failed).

## Summary
The card is MBR:
- p1: FAT32, 1 GiB, at sector 2048. This is exactly Passport Linux's p1, so a Debian card's FAT can be kept.
- p2: system, 4 GiB.
- p3: vendor, 512 MiB.
- p4: extended.
- p5: userdata, the rest of the card, at least 4 GiB.
- p6: optional `passport-root`, only on a card shared with Debian.

Android finds the partitions as `/dev/block/mmcblk0p2/3/5`. That works only because part 02 has to add a DT alias `mmc0 = &sdhc_2` to the Android dtb. Without it, mainline numbers the card by async probe order. I chose this after reading the AOSP android12L sources. They show three things:
- first-stage init mounts its own tmpfs on `/dev`, so wrapper symlinks there are lost;
- first stage matches devices by the basename of `blk_device` against PARTNAME or the uevent path;
- fs_mgr has no `LABEL=`/`UUID=` support.

GPT with partition names is documented as the fallback.

Recommendation on one card or two: a card each for now. The layout already supports one shared card, so that can be added later without changing the Android fstab. Recommendation on how the card is written: on the phone, inside the initrd, as Passport Linux does it today.

## Deliverables
- `DESIGN.md`: the answers to the five questions, with their sources.
- `layout.json`: the layout as data.
- `fstab.passport`: the Android fstab, for both first stage and second stage.
- `cardplan.py`: offers `plan`, `tables`, `check-fstab`, `check-target` and `selftest`. It never opens a device and never writes a file.
- `REPORT.md`: this file.

## What was run
All of this ran on the Mac. Nothing touched a phone or a block device.
- `python3 -I cardplan.py selftest` passes: 73 passed, 0 failed (Python 3.14.5). It covers:
  - a static check of its own source for writing calls;
  - the structure of layout.json;
  - fstab/layout agreement, plus 8 mutations it must catch;
  - card-size minimums, checked against a hand computation (9740 MiB Android only, 17936 MiB shared);
  - accept/refuse for card sizes from 4 GB to 1 TB;
  - MBR and EBR tables built in memory and read back the way Linux numbers partitions;
  - the writer's target rules, with 1 accept case and 8 refuse cases (eMMC, boot area, a partition, the wrong number, USB, wrong size, and so on).
- `cardplan.py plan --card-gb 16` printed the plan. `--card-gb 8` was refused with exit 1 and the reason "needs at least 9740 MiB". `check-fstab` reported agreement. `check-target` refused eMMC-like values with exit 1.
- As an independent check, a scratch script (outside this folder) put the tables for a 32 GB shared plan into a sparse ordinary file in the session scratchpad. macOS `fdisk` read that file back with the same p5 and p6 starts and sizes, and the same EBR link. This was done before p1 was moved from 4 MiB to 1 MiB. The selftest's own read-back covers the current version.
- The AOSP android12L sources and the mainline Linux files listed in DESIGN.md were fetched and read.

## Not verified
- Nothing has run on a phone, and no real card has been written. A passing host test says nothing about the phone.
- **It is not known how BB10 handles an extended partition (0x0f) on the card.** Both known-good cards have only primary partitions. This must be checked on the phone before anything depends on it. If BB10 objects, use p4 primary userdata on Android-only cards with a second fstab, or the GPT fallback.
- The mainline kernel facts (`mmcblk%u` = host index, the alias rule, async probe of sdhci-msm, the msm8974 node names) come from torvalds/linux master. They were not checked in the Passport 7.3.8 tree.
- The AOSP facts were read through a fetch tool that summarises. Exactly which kernel command-line key `GetBootDevices` reads was not clear from it, but this design does not need that key.
- The platform device string `soc/f98a4900.mmc` is inferred, not read from a phone. It is needed only by the GPT fallback and by `check_target`, which uses only the last part, `f98a4900.mmc`.
- The system and vendor sizes are estimates from memory. No LineageOS 19.1 image for this device has been built yet.
- `CONFIG_MSDOS_PARTITION=y` is assumed: it defaults to y and Debian already boots from an MBR card. The defconfig snapshot does not list it because it has `PARTITION_ADVANCED=y`.

## Open questions
- For the user: a card each (recommended for now), or one card for both (needs a card of 32 GB or more and changes to the installers)?
- If the user chooses one card, how big should the Debian root be? 8 GiB is proposed.
- The project licence for new files: `GPL-3.0-or-later` was used, to match Passport Linux.
- Should the FAT stay at 1 GiB? If `android-system.img.xz` with Google apps grows to about 1 GB, it will not fit beside the vendor image on p1.

## Requests to other parts
**Part 02 (boot glue):**
1. Add to the Android dtb: `aliases { mmc0 = &sdhc_2; mmc1 = &sdhc_3; };`. This makes the microSD card `mmcblk0` on every boot. Keep `&sdhc_1` disabled.
2. Put `androidboot.hardware=passport` in the boot arguments, so first stage finds `/fstab.passport`. `androidboot.boot_devices` is not needed.
3. Before exec'ing Android's init, the wrapper must check:
   - `/sys/block/mmcblk0/device/type` is `SD`;
   - `readlink -f /sys/block/mmcblk0` contains `/f98a4900.mmc/` and not `f9824900`;
   - `/sys/block/mmcblk0/mmcblk0p2`, `p3` and `p5` exist.

   If any check fails, write the reason to p1's `INSTALL-LOG.txt` (or the boot log) and call mb-end. Do this after the existing sdhci-msm wait: first stage only polls 10 s for the partitions.
4. Do not rely on anything the wrapper puts in `/dev`. First-stage init mounts a new tmpfs over `/dev` (`first_stage_init.cpp`). It also mounts proc and sysfs again; consider unmounting the wrapper's mounts before the exec.
5. If the install hook lives in the wrapper, follow DESIGN.md section 4 and the target rules in section 5. `cardplan.py check_target()` is the reference for those rules. The writer also needs these busybox applets: `dd`, `xzcat`, `sha256sum`, `blockdev`, `mkdosfs`.

**Part 01 (kernel config):**
1. Confirm in the 7.3.8 tree that the disk name is `mmcblk%u` from `card->host->index` (`drivers/mmc/core/block.c`). Confirm that `mmc_alloc_host` takes `of_alias_get_id(..., "mmc")` (`drivers/mmc/core/host.c`).
2. Keep `CONFIG_MSDOS_PARTITION=y` in the resolved `.config`, `CONFIG_MMC_BLOCK_MINORS` at 7 or more (it is 32), `EXT4` and `VFAT`.
3. Add `CONFIG_ZRAM` with LZ4 or LZO if the zram line in the fstab is to work. Without it, `swapon_all` fails but the boot does not.

**Part 04 (Android tree):**
1. Install `fstab.passport` as `/fstab.passport` in the ramdisk and as `/vendor/etc/fstab.passport`.
2. Set `BOARD_SYSTEMIMAGE_PARTITION_SIZE := 4294967296` and `BOARD_VENDORIMAGE_PARTITION_SIZE := 536870912`, with ext4 images.
3. Use no AVB, no `metadata` partition and no dynamic partitions.
4. No image may carry the ext4 label `passport-root`.

**Part 08 (launcher/installer):**
1. The installer must not reuse upstream `install-card` on an Android card or a shared card, because it rewrites the whole table.
2. For a shared card, Debian needs a new "write p6 only" mode.
3. Use the image names and companions described in DESIGN.md section 4, and the consent marker as in Passport Linux.

**Part 00 (on the phone, when the user is ready):**
1. Under Debian, record `readlink -f /sys/block/mmcblk*` and the `device/type` of each, to confirm `soc/f98a4900.mmc`.
2. Check whether BB10 still mounts p1 of a card that has an extended partition. This needs a spare card and the user's go-ahead.
