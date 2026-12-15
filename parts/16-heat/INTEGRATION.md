# Live fixes put into the source tree (2026-12-12)

Offline work only: no adb, no ssh, nothing staged. Nothing here has run on the phone in this form.

## Summary

| # | Fix | Where now | State |
|---|---|---|---|
| 1 | CPU OPP voltages from the speed fuse (speed1-pvs14-v1) | `parts/02-boot-glue/dts-patches/01-cpu-opp-pvs14.patch` | built, same effect as cool51.dtb |
| 2 | Modem GCC clocks 179/180 protected | `parts/02-boot-glue/dts-patches/02-modem-protected-clocks.patch` | built, same as cool51.dtb |
| 2b | GPU 578 MHz point (was only in the live dtb) | `parts/02-boot-glue/dts-patches/03-gpu-578mhz.patch` | built, same as cool51.dtb |
| 3 | Navigation bar | device overlay `config_showNavigationBar=true` + `qemu.hw.mainkeys 0` fallback in `init.passport.rc` | checker passes; not built |
| 4 | Video fix (minigbm stride, 0014) | `parts/05-graphics/minigbm-patches/` (aospext applies it) | checker passes |
| 5 | Double-tap status bar to sleep on | `passport-bringup.sh double-tap-sleep`, once per /data | checker passes; not run |

## 1, 2: device tree

Source of android.dtb: `parts/02-boot-glue/mk-dtb-android.sh` copies upstream `launcher/dts` and runs upstream's
`mk-dtb.sh` (with the kernel tree's SoC dtsi). The live dtbs (safe, cool50, cool51) were byte patches of a built
android.dtb. `mk-dtb-android.sh` now applies `dts-patches/*.patch` to its copy before the build and stops if one
does not apply (tested: a changed upstream line gives "does not apply", exit 1).

- `krait-8974.dtsi`: `KRAIT_UV(uv, uv14)` now also writes `opp-microvolt-speed1-pvs14-v1 = <uv14 uv14 985000>`.
  Values (MHz:mV) 300:800 384:800 600:800 768:820 960:840 1036:850 1190:870 1267:880 1497:910 1574:920 1728:940
  1958:970 2188:985. The plain `opp-microvolt` stays 985 mV for any other grade; the pvs12 values are unchanged.
  Why the named property and not the plain one (cool51 changed the plain one): the OPP core uses
  `opp-microvolt-<name>` when qcom-cpufreq-nvmem sets a name, else the plain property. The name for this phone,
  checked in `/work/linux` `get_krait_bin_format_b` with the fuse words of README.md (0x80012d99, 0x3822239e):
  redundant_sel 0, PVS = bit31<<3 | bits 8-6 = 8|6 = 14, speed = bits 2-0 = 1, version = bits 5-4 = 1, speed blow
  bit 3 and PVS blow bit 21 set: `speed1-pvs14-v1`. Another Passport with another grade gets 985 mV (safe, hot).
- Board file: `&gcc { protected-clocks = <GCC_MSS_CFG_AHB_CLK>, <GCC_MSS_Q6_BIMC_AXI_CLK>; };` (179, 180 in
  `dt-bindings/clock/qcom,gcc-msm8974.h`).
- `passport-gpu.dtsi`: GPU OPP 578 MHz added. Not in the brief, but every live Android dtb has it (HANDOFF.md,
  2026-12-11), so a build without it would lose the launcher speed-up. Drop the patch file to go back to 200 MHz.

## 3: navigation bar

- `device/blackberry/passport/overlay/frameworks/base/core/res/res/values/config.xml`: `config_showNavigationBar`
  true, `config_navBarInteractionMode` 0 (three buttons, as set live). `device.mk` adds the overlay for every build.
- `init.passport.rc` `on early-boot`: `setprop qemu.hw.mainkeys 0`, the live fix, kept as fallback (bb2droid saw a
  vendor RRO not applied; this property wins over the resource).
- `parts/14-next-boot/passport-extra.rc` (repo copy of the live /vendor file) now has the same `on early-boot`
  lines, so it matches the phone.

## 4: video fix

`0014-gbm_mesa-align-stride-of-spoofed-formats.patch` copied from `parts/05-graphics/videofix/` to
`minigbm-patches/`, sum added to `SHA256SUMS`. `BoardConfigGraphics.mk` already points
`BOARD_MINIGBM_PATCHES_DIRS` there; aospext applies `*.patch` in name order, so 0014 follows GloDroid's 13.
`check-graphics.py`: `MINIGBM_PATCH_COUNT` 13 -> 14 and a check that 0014 is present. Evidence that 0014 applies
on top of the 13: `~/passport-root/videofix/out/build.log` ("patching file gbm_mesa_internals.cpp", no fuzz, in
the aospext tree).

## 5: double-tap to sleep

`passport-bringup.sh double-tap-sleep` (run at boot_completed from `init.passport.rc`): unless
`persist.vendor.passport.dtsleep_done` is 1, it deletes and inserts `double_tap_sleep_gesture=1` in
`content://lineagesettings/system`, then sets the property. So it is on after the first boot and a later choice
in Settings stays. `property_contexts`: `persist.vendor.passport.` now has the `vendor_passport_prop` type (the
live `persist.vendor.passport.sound` falls under it too). An overlay was not used: the lineage-sdk default
resource name could not be checked without the source, and bb2droid saw its lineage-sdk overlay not applied.

## What was run

- `python3 -I parts/04-android-tree/tools/check-tree.py check`: 0 errors, 19 notes (all "outside the tree").
- `check-tree.py selftest`: PASS (41 mutations, passport-bringup.sh host test passes).
- `python3 -I parts/05-graphics/check-graphics.py`: 208 passed, 0 failed; `--selftest`: PASSED.
- `sh parts/02-boot-glue/test.sh`: PASS 174, FAIL 0.
- dtb: `mk-dtb-android.sh` in the `passport-kbuild:trixie` container (KSRC=/work/linux read-only,
  dtc /work/build-m3/scripts/dtc/dtc, a stand-in initrd of the live size so `linux,initrd-end` matches,
  `BOOTARGS_EXTRA=kx.klog=1` as in the live dtb). Built in the container's /tmp; nothing written to /work.
  `python3 -I parts/16-heat/compare-dtb.py ~/passport-root/cool/cool51.dtb built.dtb`: all 13 CPU OPPs have the
  same effective voltage for speed1-pvs14-v1, no other difference (node/property order ignored) -> "same effect".
  The same tool against safe.dtb reports 13 real differences, so it does find differences.
  Raw `dtc` decompile diff against cool51: only (a) property/node order (protected-clocks, opp-578000000),
  (b) named vs plain voltage property, (c) pvs12 named values (live 985 mV by byte patch; source has vendor
  values; this phone never reads them).

## Not verified

- Nothing booted. The named property path (`opp-microvolt-speed1-pvs14-v1`) has not run on the phone; cool50/51
  used the plain property. Check after the first boot with the built dtb: `regulator_summary` S5 below 985 mV at
  idle, as in boot 30. If it stays at 985 mV, the kernel chose another grade name.
- No Android build was run: the overlay, the rc lines, the sepolicy line and the bringup action are checked only
  by the tree checker. The `content` URI (`lineagesettings`, table `system`) and the setting name are from memory
  of lineage-sdk, not read from source.
- `config_navBarInteractionMode` 0: a navigation-mode overlay, if one is enabled by default in this build, wins.
- Which minigbm library runs on the phone now (binary patch or source build) was not checked (offline).

## Left / requests

- Coordinator: commit; add HANDOFF.md rows. A normal build has no `kx.klog=1` (development flag in the live dtb).
- `parts/04-android-tree/source-patches/` (drm-hwcomposer nonblock, Trebuchet square screen) are not listed in
  `patches/series.txt`, so `apply-patches.sh` does not apply them. They are plain diffs without mail headers, so
  `git am` (series action `patch`) would refuse them: they need headers or a new `apply` action. Not done here.
- Upstream v0.3 changes of the card speed (fastsd.dtb) are not in a dts patch (not tested stable; HANDOFF.md).
