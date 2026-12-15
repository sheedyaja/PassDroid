# Part 01: kernel Android config — report
Date: 2026-12-10   Worked by: coding agent, on the host only. Saved to disk by the
coordinating session, which re-ran the self-test (25/25) and the check of
`results/merged-base.config` against `passport_defconfig` (PASS, 250 required, 304 compared).

## Summary
`android.config` merges cleanly onto `passport_defconfig` of the Passport kernel
(main@e82b94abbad06d39715a977ca63c55db3f255ffb, Linux 7.3.8). The merge used the tree's own
`merge_config.sh` and `make ARCH=arm LLVM=1 olddefconfig` in a Linux container. Every fragment
option took the requested value. The checker passes on the merged config. All 304 options that
`passport_defconfig` sets explicitly keep their values. The checker's self-test passes (25/25).

With that config, a zImage, 53 in-tree modules and the dtbs built with clang/lld 19, with 0
warnings. The three out-of-tree modules (`bb10_spf2`, `kpwr-poll`, `passport-usbin`) also built
against it with 0 warnings and vermagic `7.3.8-passport-ge82b94abbad0`. Nothing was booted.
Nothing ran on a phone.

Two AOSP requirements conflict with values that `passport_defconfig` sets: IPv6 (off) and USB
(off). They are not in `android.config`. They are in a separate `android-optin.config`, which was
also merged and checked, and which needs a decision (see Open questions).

## Deliverables
All in `parts/01-kernel-config/`:
- `android.config`: the fragment. Groups: binder; SELinux and audit; BPF; cgroups; PSI;
  memory/accounting; networking core, tc and netfilter; filesystems; card partitions and zram;
  graphics buffers; input; sound core; crypto; USB gadget (pointer only); debugging. Each group
  gives the reason, the source, and the effect on Debian where there is one.
- `android-optin.config`: IPv6 (17 options + `XFRM_INTERFACE`) and USB gadget (6). These change
  `passport_defconfig` values and are not merged by default.
- `check-android-config.py`: `CONFIG [--defconfig passport_defconfig] [--optin]`, or `selftest`
  (needs no kernel tree). Exit 0 pass / 1 fail / 2 usage. Requires 250 options (275 with
  `--optin`); `--defconfig` fails on any changed `passport_defconfig` value. AOSP options held
  back on purpose are printed as warnings only.
- `merge-and-check.sh`: merge + olddefconfig + "not applied" list + checker, inside the container.
- `docker/Dockerfile`: Debian trixie with clang/lld/llvm 19 and the kernel build dependencies.
- `build.md`: exact commands for setup, self-test, merge, zImage/modules/dtbs, module install,
  out-of-tree modules, and copying files out.
- `options-not-in-7.3.md`: every wanted option that is missing, renamed, has a new dependency,
  is held back for Debian, or is held back on purpose, and what replaces it.
- `results/`: merged configs, checker outputs, the negative control, self-test, diffconfigs,
  module list.
- `upstream/passport-kernel`: shallow clone at e82b94ab…. Its `passport_defconfig` is
  byte-identical to `upstream/passport_defconfig.snapshot`. It cannot be built on macOS: APFS is
  case-insensitive, so names such as `xt_TCPMSS.c` and `xt_tcpmss.c` collide. The build uses a
  fresh clone inside the Docker volume `passport-kbuild` (see `build.md`).

Sources, from android.googlesource.com on 2026-12-10, AOSP `kernel/configs` main@bd79f38:
`s/android-5.10/android-base.config`, `s/android-5.10/android-recommended.config` and
`android-recommended-arm.config`, `c/android-6.12/android-base.config`, and the CONFIG_ARM groups
of both `android-base-conditional.xml` files. Groups marked `[part01]` (cpuset/memcg/pids, dma-buf
heaps, pstore pmsg, ftrace events, zram/partitions, legacy-xtables switches) come from general
knowledge; mainline-kernel Android projects for 32-bit ARM were not looked up as a separate source.

## What was run
All on macOS, with Docker through Colima (aarch64, 4 CPUs), which the agent started and left
running.
- Shallow clone: OK, e82b94ab…; case-sensitive clone in the volume: `make kernelversion` 7.3.8.
- `check-android-config.py selftest`: PASS 25/25.
- `merge-and-check.sh base`: 0 not applied; checker PASS (250 required, 304 compared, 11
  advisory warnings).
- `merge-and-check.sh optin`: 0 not applied; PASS with `--optin` (275). Without `--optin`,
  `--defconfig` reports exactly `CONFIG_IPV6` and `CONFIG_USB_SUPPORT` as changed.
- Negative control: the checker on plain `passport_defconfig` FAILS with 143 problems.
- `scripts/diffconfig` plain vs merged: the only option going from on to off is
  `DEFAULT_SECURITY_DAC y -> n`, the other side of choosing SELinux.
- `make -j5 ARCH=arm LLVM=1 zImage modules dtbs`: exit 0, 0 warnings, 635 s. zImage 7,835,056
  bytes (sha256 2e78264a1ca0c6d5…), 53 `.ko`, including `sdhci-msm`, `brcmfmac`, `hci_uart`,
  `qcom-spmi-vadc`, `thermal-generic-adc`, `dm-verity`, `dm-crypt`.
- Out-of-tree modules: all 3 built, 0 warnings, vermagic matches.

Part 03 request 1, from the source:
- `drivers/mmc/core/block.c:2568-2569` (also 2892-2893): disk name `"mmcblk%u%s", card->host->index`.
- `drivers/mmc/core/host.c:525-540`: `alias_id = of_alias_get_id(dev->of_node, "mmc")`; if
  `>= 0`, `index = alias_id`, otherwise above the highest `mmc` alias (`host.c:494-502`).
- The Passport dts and `qcom-msm8974*.dtsi` define no `mmc` aliases today.
  `qcom-msm8974.dtsi:536` has `sdhc_2: mmc@f98a4900`. The lookup happens at probe, so it works for
  the `sdhci-msm` module too.

## Not verified
- No boot of any kind: neither M1 (Debian) nor M2 (Android).
- Android 12L without IPv6, `xt_quota2`, `UID_SYS_STATS` or ashmem: from reading, not observation.
- Android 12's BPF programs on a 32-bit 7.3 kernel.
- Debian's behaviour or boot time with SELinux, audit and the cgroup controllers on.
- The upstream release kernel's compiler version; clang 19.1.7 was used here.
- The `launcher/dts` dtb was not built. The opt-in config was merged and checked but not built.
- No VTS or AOSP compatibility checker was run.

## Open questions
1. **IPv6 (decision needed before M2).** Kept off to keep `passport_defconfig` unchanged. netd,
   clatd, the DNS resolver and tethering expect IPv6, and adb over Wi-Fi depends on networking.
   Recommendation: allow the IPv6 half of `android-optin.config`, or boot M1 both ways.
2. **Debian changes on this kernel:** SELinux active with no policy (allows everything;
   `lsm=capability` leaves it out); audit messages in dmesg/journal; systemd gets the cpu,
   cpuset, memory, pids and freezer controllers (none today); legacy iptables tables available;
   zram available; `PM_WAKELOCKS` on. `STATIC_USERMODEHELPER` and `FHANDLE=n` were not applied
   because they would break Debian.
3. dm-verity, dm-snapshot and dm-crypt can only be modules (`BLK_DEV_DM=m`). Fine without AVB.
4. `xt_quota2` (ACK-only) is missing. If netd aborts on it at M2, carrying it is a kernel source
   change, out of scope here.
5. The upstream initrd runs `modprobe rfcomm`, but `BT_RFCOMM` is not in `passport_defconfig`;
   already absent before this part.

## Requests to other parts
- **Coordinator/user:** decide on `android-optin.config` (IPv6 now, USB later).
- **Part 02:** build this kernel per `build.md`; add the `mmc0`/`mmc1` aliases; any initrd
  compression works; rebuild the out-of-tree modules against this config (`build.md` step 5);
  consider `lsm=capability` for Debian on this kernel.
- **Part 03:** done (naming and alias behaviour confirmed above; the checker requires
  `MSDOS_PARTITION=y`, `PARTITION_ADVANCED`, `MMC_BLOCK`, `MMC_BLOCK_MINORS>=7` (32), `EXT4_FS`,
  `VFAT_FS`; `ZRAM=y` with lz4 and lzo, `SWAP=y`).
- **Part 04:** `sys.use_memfd=true` (no ashmem); no sdcardfs; disable autosuspend or hold a
  wakelock; no verity in the fstab; legacy iptables; expect no `/proc/uid_io` and no
  `CPU_FREQ_TIMES`.
- **Part 09:** the USB gadget options are prepared in `android-optin.config`; they need the USB
  controller driver first.
