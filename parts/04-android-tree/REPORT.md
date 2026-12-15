# Part 04: Android tree — report

Date: 2026-12-10   Worked by: coding agent, on the computer only

## Summary

The LineageOS 19.1 device tree `device/blackberry/passport`, its build environment and a static checker are
written. The checker passes on the tree as assembled from parts 02–07. It also passes without parts 05–07, and its
selftest catches all 41 deliberate breakages.

Nothing was synced, built or booted:
- this Mac has about 42 GB free, and a build needs about 200 GB (see "Build host");
- no `lunch` was run;
- nothing touched a phone.

Main choices:
- **The official LineageOS 19.1 manifest** (aosp android-12.1.0_r22), not LineageOS-UL. LineageOS-UL exists for
  3.x kernels without eBPF; part 01's 7.3.8 kernel has BPF, cgroups and binder.
- **A Treble build** (`BOARD_VNDK_VERSION := current`), unlike bb2droid. `sys.use_memfd` is only honoured with a
  numeric `ro.vndk.version` of 29 or higher, and part 01 has no ashmem.
- **No kernel or boot.img** (`TARGET_NO_KERNEL`). `m ramdisk` gives part 02's `mk-android-initrd.sh` a ramdisk
  whose only file is `/fstab.passport`.
- **Software rendering for M2** (SwiftShader, `gralloc.default` on fb0, HWC2-on-FB composer). Part 05 replaces
  it with one switch, `PASSPORT_GFX=mesa`.
- **Headless bring-up:**
  - adbd is started at post-fs-data with TCP port 5555, and restarted when `sys.usb.config` goes to none.
  - Each init stage writes a `passport-init:` line to the kernel log.
  - logcat and dmesg snapshots go to the card's FAT partition.
  - Wi-Fi comes from part 07's `passport-network/wifi.txt` on the FAT partition.
- **No autosuspend:** a wake lock is held from `on init`.
- **The IPv6 decision stays open.** The tree works either way, but adb over Wi-Fi very probably needs IPv6 (see
  "IPv6").

## Deliverables

All paths are under `parts/04-android-tree/`.

| Path | What |
|---|---|
| `manifests/passport.xml` | Local manifest. It only removes 62 projects that a 32-bit ARM device does not need: Pixel kernels and modules, prebuilt GKI kernels, webview for other architectures, emulator. Generated from bb2droid's `q20-trim.xml`, sections 1–6. Adds no project |
| `build/Dockerfile` | Ubuntu 20.04 amd64 build image. Adapted from bb2droid, plus meson 1.4.2, mako and PyYAML for part 05's aospext |
| `build/run.sh` | Starts the container with volumes `passport-android-{src,out,ccache}`. The repository is mounted read-only at `/passport`; the optional build inputs at `/passport-inputs` (read-only) |
| `build/sync.sh` | bb2droid's shallow sync (plan, init, sync, one, size) pointed at the official manifest. Installs `passport.xml`, and part 05's manifest only with `PASSPORT_GFX=mesa`. A full sync needs `PASSPORT_SYNC_CONFIRM=1` |
| `patches/apply-patches.sh`, `series.txt`, 2 patches | bb2droid's patch runner (tag `passport-base`). Two bb2droid patches are kept: ART low-4GB allocator (`required`; only matters under Rosetta) and the Soong javac-shard header jar (`recommended`). The series says why each other bb2droid patch was dropped |
| `build/tree-map.txt` | Which part supplies which file of `device/blackberry/passport` (required: 04, 02, 03; optional: 05 `graphics/`, 06 `input/`, 07 `connectivity/`) |
| `build/install-device-tree.sh` | Assembles the tree from `tree-map.txt`. Modes: `--manifest`, `--tree`, `--check` (drift), `--stage <folder>` |
| `build/stage-inputs.sh` | Copies part 01's modules (one kernel release, one vermagic, every module a script loads) and the wireless-regdb files into `vendor/passport-kernel/modules` and `vendor/passport-firmware`. It refuses the user's BB10 firmware files |
| `build/build.sh` | `lunch lineage_passport-userdebug` (or eng) and `m`. Before building it checks: the tree is free of drift; `check-tree.py` passes; the build inputs are staged; there is enough free space; `PASSPORT_BUILD_CONFIRM=1` is set |
| `build/export.sh` | Copies `system.img`, `vendor.img` and `ramdisk.img` out of the volume. Produces `android-{system,vendor}.img.xz` plus three-line `.sha256` files in the format part 08 asked for |
| `device/blackberry/passport/BoardConfig.mk` | arm / armv7-a-neon / krait; no kernel, bootloader or recovery; vendor modules plus blocklist; VNDK `current`; ext4 sizes from part 03 (4294967296 / 536870912); `/sbin` → `/vendor/bin/passport-sbin` root symlink; sepolicy; `MALLOC_SVELTE`. The include points for parts 05 and 07 are here |
| `.../AndroidProducts.mk`, `lineage_passport.mk` | Lunch choices: userdebug and eng only. Product inherits `common_mini_tablet_wifionly` |
| `.../device.mk` | Shipping API 31; fstab into the ramdisk and `/vendor/etc`; part 02's rc and scripts; `/sbin/reboot` and `/sbin/poweroff`; regdb; `PASSPORT_GFX` switch; parts 06 and 07 via `inherit-product-if-exists`; health fallback; software KeyMint and Gatekeeper; audio stub; `PASSPORT_ADB_KEYS` |
| `.../gfx-sw.mk`, `manifest_graphics_sw.xml`, `overlay-sw/` | The M2 software graphics path, and screen-timeout-off / no-keyguard defaults. All of it is replaced by part 05 |
| `.../input.mk` | Installs part 06 (daemons, kl/kcm/idc, excluded devices) when `input/keysd/Android.bp` exists |
| `.../manifest.xml` | VINTF target level 6; audio 6.0 and configstore entries |
| `.../rootdir/etc/init.passport.rc` | Imports part 02's and part 07's rc files; kernel-log progress lines; wake lock; `mount_all` early and late; `/mnt/vendor`; adbd over TCP; FAT logcat; zram swap; IME default |
| `.../rootdir/etc/ueventd.passport.rc` | Installed as `/vendor/etc/ueventd.rc`: `modalias_handling disabled` |
| `.../rootdir/bin/passport-bringup.sh` | Bring-up helper with three commands: `logcat` to the FAT (rotated, synced every 30 s), `dmesg NAME`, and `ime-default` (sets the value only while it is unset). `androidboot.passport.fatlog=0` turns the FAT log off |
| `.../rootdir/bin/passport-sbin/{reboot,poweroff}` | `exec mb-end-android` (part 02) |
| `.../modules.blocklist` | qcom-spmi-keypad, rmi_core, rmi_i2c, kpwr-poll |
| `.../sepolicy/vendor/` | `vendor_passport_prop` for `vendor.passport.*`. Everything else runs as `su` under permissive (part 02's choice) |
| `.../system.prop`, `vendor.prop` | `sys.use_memfd=true`; binary XML off; no dex2oat swap. Nothing sets sdcardfs |
| `tools/check-tree.py` | The static checker and its selftest (below) |

### Build steps (inside `build/run.sh`)

1. `sync.sh init`, then `PASSPORT_SYNC_CONFIRM=1 sync.sh sync`.
2. `apply-patches.sh /lineage`.
3. `install-device-tree.sh /lineage --tree`.
4. `PASSPORT_INPUTS=<folder> run.sh ... stage-inputs.sh /passport-inputs /lineage`.
5. `PASSPORT_BUILD_CONFIRM=1 build.sh` with targets `systemimage vendorimage ramdisk`.
6. On the host: `export.sh <new folder>`.
7. Part 02's `mk-android-initrd.sh` takes the exported `ramdisk.img`; part 08 takes the `.xz` and `.sha256` files.

### What parts 05–07 replace or must provide

| Part | Replaces or provides | How it is wired |
|---|---|---|
| 05 graphics (M3) | `gfx-sw.mk`, `manifest_graphics_sw.xml` and `overlay-sw/` are replaced by `graphics/device-graphics.mk`, `graphics/BoardConfigGraphics.mk`, its VINTF fragments, sepolicy and overlay. The Adreno firmware goes in `vendor/passport-firmware/qcom/` | `PASSPORT_GFX=mesa` for sync, install and build. `BoardConfig.mk` `include`s and `device.mk` `inherit-product`s part 05's files. `sync.sh` installs its manifest |
| 06 input | `input.mk` is part 04's stand-in for a makefile part 06 does not ship; part 06 may supply its own and part 04 would inherit it instead. Part 06's IME default is set by `passport-bringup.sh ime-default` | `input/` via `inherit-product-if-exists`; `input/sepolicy` when `passport_input.te` exists |
| 07 connectivity | Wi-Fi, Bluetooth and health. While part 07 is absent, `device.mk` adds the health 2.1 service itself; that fallback goes away when part 07 lands | `connectivity/device-connectivity.mk` via `inherit-product-if-exists`; `-include connectivity/BoardConfig-connectivity.mk`; `init.passport.rc` imports its rc |
| 09 later hardware | Replaces the audio stub (`audio.primary.default`), and the software KeyMint and Gatekeeper if that is ever possible |  |
| all (user builds) | Every `seclabel u:r:su:s0` (part 02, 04, 07) needs a real domain before an enforcing build. The `su` domain exists only in debuggable builds |  |

### IPv6

Part 01 kept `CONFIG_IPV6` off. Nothing in this tree needs IPv6:
- no rc or prop refers to it;
- part 07's ip rule is IPv4;
- the tree has no IPv6 setting, so the same tree builds and boots with either kernel config.

What breaks without IPv6:
- **adb over TCP, probably entirely.** libcutils `socket_inaddr_any_server` opens only `socket(AF_INET6, …)` and returns -1 with no IPv4 fallback. This was read in `libcutils/socket_inaddr_any_server_unix.cpp` at android-12.1.0_r22. That adbd's TCP listener goes through this helper is [memory]: the adb sources could not be fetched. If it does, adbd listens on nothing. adb over Wi-Fi is the M2 debug path, and there is no USB gadget (part 01).
- **netd** runs `ip6tables-restore` at start. Whether netd survives that failure on 12L is unknown (part 01 says the same). If netd dies, ConnectivityService and app networking fail; part 07's headless Wi-Fi runs below netd and may still associate.
- **DNS resolver, clatd and tethering** expect IPv6 sockets. Expect errors in the log. Their effect is not known.

Recommendation: enable the IPv6 half of part 01's `android-optin.config` before M2.

If IPv6 must stay off, there are two fallbacks:
- the FAT logs of this tree (logcat, dmesg, the `passport-init:` lines), which need no network;
- a small patch giving libcutils and adb an `AF_INET` fallback. That patch was not written.

### Build host

- x86_64 Linux with Docker.
- At least 250 GB free for source, output and ccache. bb2droid measured about 200 GB.
- 32 GB RAM or more; 16 GB works with swap and `-j` lowered.
- Apple Silicon works only through Rosetta, with the ART patch. That case was measured by bb2droid, not here.
- This Mac (about 42 GB free) cannot hold a sync.

## What was run

All on this Mac (darwin), on host files only:
- `python3 -I tools/check-tree.py check`: **0 errors**, 119 files assembled, 19 notes. The notes are external paths
  that cannot be checked here (frameworks/…, vendor/lineage/…, staged inputs). Part 03's
  `cardplan.py check-fstab` passed inside the check.
- `python3 -I tools/check-tree.py selftest`: **PASS**:
  - the real tree passes;
  - 41 mutated copies each fail in the expected check (makefile references, map, rc, ueventd, fstab, sizes,
    ramdisk, props, flags, modules, overlay, safety);
  - the tree passes with parts 05, 06 and 07 removed;
  - `passport-bringup.sh` passes a host test with fake `getprop`, `logcat`, `dmesg`, `settings`, `sync` and
    `sleep`. That test covers: the log is written; the name is sanitised; the user's IME choice is kept; fatlog=0
    turns logging off; nothing is written without a boot folder; an unknown command exits 2; kernel-log lines
    appear;
  - `sh -n` passes on the device scripts.
- `install-device-tree.sh --stage` into a temporary folder: 118 files assembled from parts 02–07.
- `bash -n` on every script in `build/` and `patches/`; `sh -n` on the device scripts; `xmllint` on all XML files.

The checker checks these things:
- every `device/blackberry/passport/...` path in the makefiles of parts 04, 05 and 07 resolves. This includes
  `foreach` expansions; `ifeq`/`ifneq ($(wildcard …),)` conditionals are decided against the assembled tree;
- rc syntax, duplicate services, and that imports and `/vendor/bin` programs are installed (including Soong
  `sh_binary`/`cc_binary` and `init_rc`);
- `modalias_handling disabled`;
- the fstab and image sizes match `layout.json`;
- part 02's ramdisk rules: only `/fstab.passport` goes into the ramdisk; no ramdisk modules; no `/bin`, `/sbin`,
  `/lib`, `/tmp`, `/fat` or `/android-init` in it; `TARGET_NO_KERNEL`; `/sbin` targets installed; `on shutdown` runs
  `mb-end-android`;
- memfd and VNDK; no sdcardfs; no `init.svc_debug.no_fatal`; the wake lock;
- no AVB, verity, dynamic, metadata or A/B variables; lunch choices userdebug/eng only;
- the blocklist; every module a script modprobes is required by `stage-inputs.sh`;
- overlay name clashes;
- SPDX headers; no hand-off driver writes; no adb, ssh, dd, diskutil, fastboot or `/dev` in host scripts; no block
  device in device scripts.

## Not verified

- **No repo sync, no build, no `lunch`, no boot.** A passing checker says the files agree with each other and with
  parts 02, 03, 05, 06 and 07. It says nothing about whether Soong and Kati accept them or whether the phone boots.
- The Docker image was not built. `export.sh` and `stage-inputs.sh` were not run: there is no output volume and no
  module set here. `apply-patches.sh` was not run against a tree.
- These were checked against android-12.1.0_r22 sources by a research agent, not by me, and are cited in the
  files:
  - `BOARD_ROOT_EXTRA_SYMLINKS` puts `/sbin` in the root of system.img;
  - ueventd reads `/vendor/etc/ueventd.rc`;
  - modalias handling is off by default;
  - `BOARD_VENDOR_KERNEL_MODULES` and the blocklist install;
  - adbd's port properties;
  - `sys.use_memfd` needs a numeric VNDK;
  - permissive only in debuggable builds;
  - `krait` is a valid CPU variant.
- From memory, marked `[memory]` in the files:
  - `BUILD_BROKEN_VENDOR_PROPERTY_NAMESPACE`;
  - `PRODUCT_ADB_KEYS` for 12L;
  - the `vendor_internal_prop` macro;
  - UsbDeviceManager's switch through `none`, the reason for the adbd restart rule;
  - AOSP ueventd's default device modes;
  - the SettingsProvider resource names;
  - that LineageOS userdebug keeps `ro.adb.secure=1`;
  - that adbd's TCP listener uses `socket_inaddr_any_server`.
- The SwiftShader + `gralloc.default` + HWC2OnFbAdapter path on the msm DRM fbdev emulation (`/dev/graphics/fb0`) is
  bb2droid's design on another kernel. That fbdev is present on the Passport is not checked.
- The audio stub, software KeyMint and the health service on this hardware: not run.
- Part 05's libdrm bump (2.4.109) against the other libdrm users in the tree: not built (part 05 asks).
- The javac-shard patch may not be needed on official 19.1. It was kept on by default.

## Open questions

1. **IPv6 (user):** turn on part 01's IPv6 opt-in before M2, or accept adb over Wi-Fi probably not working? See
   "IPv6".
2. adb keys: the user's public key reaches the phone from the card (part 07) or from `PASSPORT_ADB_KEYS` at build
   time. Which one should the install instructions use?
3. Is `BOARD_USERDATAIMAGE_PARTITION_SIZE` (4 GiB) wanted at all? /data is formatted on the phone (`formattable`),
   so `userdataimage` need not be built or shipped.
4. Density: `ro.sf.lcd_density=480` in both graphics paths (part 05 open question 5).

## Requests to other parts

- **Part 01**:
  - IPv6, as above.
  - The module set handed to `stage-inputs.sh` must be one `modules_install` tree for one release. It must include
    `bb10_spf2`, `kpwr-poll` and `passport-usbin` (all three are checked).
- **Part 02**:
  - None blocking. The tree installs `init.passport.boot.rc`, `passport-boot.sh`, `mb-end-android` and
    `passport-modprobe` exactly as asked. `init.passport.rc` creates `/mnt/vendor` before part 02's
    `passport-fat`/`passport-fw` mkdirs (same trigger; this file runs first).
  - Part 07's request that `fw-import` call `passport-fw.sh import` (one implementation) is between parts 02 and 07.
    Either way the tree installs both scripts.
- **Part 05**:
  - Its overlay and part 07's both use `SettingsProvider/res/values/defaults.xml`, with different names (checked: no
    clash). They merge.
  - The VINTF target level is set by part 04's `manifest.xml` (6), as asked.
  - Host tools meson 1.4.2, mako and PyYAML are in the Dockerfile; bison, flex and rsync come with the bb2droid base
    image list.
- **Part 06**: ship a makefile of your own if `input.mk` should not be part 04's. Part 04 would then inherit it and
  drop `input.mk`.
- **Part 07**:
  - `manifest_health.xml` may duplicate the VINTF fragment that `android.hardware.health@2.1-service` already
    installs [memory]. Check with `assemble_vintf` at the first build and drop one.
  - `passport-net.sh` should stay a userdebug-only path: it starts adbd on TCP and imports keys from the card.
- **Coordinator**: update the part 04 row in `HANDOFF.md`. This session wrote only inside `parts/04-android-tree/`.

## First real run (coordinator, 2026-12-10)
Build host: the user's Mac (M1 Pro, 16 GB) with a Colima VM (`colima -p android`: vz, Rosetta, 8 CPUs, 12 GiB)
whose Docker data disk is a 280 GiB raw file on an external SSD (`passport-build/lima/_disks/colima-android`,
linked from `~/.colima/_lima/_disks/colima-android`). 24 GiB swap file in the VM (`/var/lib/docker/swapfile`;
`swapon` must be repeated after a VM restart).
- `run.sh`: new `PASSPORT_HOST_DISK_DIR` so the host-free check measures the drive that holds the VM disk.
- `sync.sh init` + `sync`: OK, ~40 min, 1083 projects, 83 GiB used.
- `apply-patches.sh`: both patches applied. `install-device-tree.sh --tree`: OK.
- `stage-inputs.sh`: 57 modules of `7.3.8-passport-m1-ge82b94abbad0` (the kernel that passed M1) + regulatory.db
  from Ubuntu 20.04's `wireless-regdb 2026.05.30-0ubuntu1~20.04.1`.
- `build.sh nothing` failures fixed in the device tree:
  1. `phone-xxhdpi-3072-dalvik-heap.mk` does not exist in android-12.1.0_r22 → `phone-xhdpi-2048-dalvik-heap.mk`.
  2. `TARGET_USES_64_BIT_BINDER` required for shipping API ≥ 28 → set true (mainline binder is 64-bit ABI only).
  3. soong_build OOM-killed at 11.5 GB RSS → swap added. Then `build.sh nothing` rc=0 (6 min 18 s).
- Full build `systemimage vendorimage ramdisk` started with `PASSPORT_JOBS=6`.

Full build, 2026-12-10/11 (coordinator):
- Run 1 stopped at 46% on boringssl `ssl_cipher.cc` (apex29) with no compiler message and no OOM kill. Cause not
  established; a one-off crash under Rosetta is suspected. Run 2 resumed and did not report it again.
- Run 2 stopped at 43,826/48,282: duplicate `ro.hwui.use_vulkan` in /vendor/build.prop (empty from build/make's
  main.mk, `false` from gfx-sw.mk). Fix: `TARGET_USES_VULKAN := false` in BoardConfig.mk.
- Run 3 started with `-k` (collect all remaining errors) and `PASSPORT_MIN_FREE=50` (86 GiB free, default is 120).
- Run 3 ended with one step (a file copy) that segfaulted, most likely Rosetta again. Run 4 finished: rc=0, 2026-12-11 08:13.
  Exported to the user's Mac, ~/passport-root/android-out (system .xz 382 MB, vendor .xz 20.5 MB, ramdisk.img).
- Phone kit built (part 08 mk-android-kit.sh) in ~/passport-root/android-kit: zImage-m1, modules -m1, initrd 3179996
  bytes, dtb initrd-end 0x124085dc. mk-android-initrd.sh gained BUSYBOX_RUN (Apple silicon cannot run armhf). Part 02
  and part 08 tests pass. Not copied to the phone.
