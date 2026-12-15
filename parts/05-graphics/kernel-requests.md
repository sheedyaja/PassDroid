# Requests from part 05 (graphics) to parts 01 and 02

Short version: graphics needs **no kernel driver change** and **nothing new** from parts 01 and 02 beyond what
their files already contain on 2026-12-10. The items below are "keep as is" requests and two checks.

## Part 01 (kernel config)

| # | Request | Why | State on 2026-12-10 |
|---|---|---|---|
| 1 | Keep `CONFIG_DRM_MSM=y`, `CONFIG_DRM_PANEL_BLACKBERRY_PASSPORT=y`, `CONFIG_BACKLIGHT_QCOM_WLED=y`, `CONFIG_MSM_IOMMU=y`, `CONFIG_INTERCONNECT_QCOM_MSM8974=y` | The display and GPU path upstream proved under Debian | In `upstream/passport_defconfig.snapshot` |
| 2 | Keep `CONFIG_SYNC_FILE=y` | Fences between Mesa, gralloc, SurfaceFlinger and drm_hwcomposer (`IN_FENCE_FD`/`OUT_FENCE_PTR` in atomic commits) | In part 01 `android.config` |
| 3 | Keep `CONFIG_DEBUG_FS=y` | `/sys/kernel/debug/dri/0/` (GPU state after a hang, MDP tear-check counter for the screen-off experiments) | In the snapshot |
| 4 | Firmware loading built in (`CONFIG_FW_LOADER`, default y), no `CONFIG_EXTRA_FIRMWARE` with the Adreno files | The microcode is read at runtime from `firmware_class.path`; building it into the kernel would put firmware in the kernel image we publish | Check in the merged `.config` that `CONFIG_FW_LOADER=y` (not listed explicitly in either file; it is selected by drivers that use it) |
| 5 | No `CONFIG_DRM_MSM_*` option needs to change for Android. Dma-buf heaps are not used by the graphics stack (buffers come from Mesa's GBM on msm GEM) | Information | — |

Not requested: `CONFIG_DRM_FBDEV_EMULATION` can stay as it is. drm_hwcomposer takes DRM master and the fbdev
console stops drawing; if the fbcon text ever shows through on top of Android, turn it off then.

## Part 02 (boot glue)

| # | Request | Why | State on 2026-12-10 |
|---|---|---|---|
| 1 | Keep `firmware_class.path=/mnt/vendor/passport-fw` and the `fw-import` copy of `/vendor/firmware/.` (recursive, so `qcom/` comes along) in `on post-fs` | The GPU reads `qcom/a330_pm4.fw` and `qcom/a330_pfp.fw` with `request_firmware_direct()` at the first DRM open (`firmware.md`) | Done in `mk-dtb-android.sh` and `init.passport.boot.rc` |
| 2 | Keep fw-import before any `class hal` / `class core` service starts | The allocator and composer services are the first DRM openers; a missing file at that moment means no GPU until the next open | `on post-fs` runs before `late-init` starts the classes (AOSP init order, from memory) |
| 3 | No other boot argument for graphics | — | — |

## Other parts (not kernel, listed here so nothing is lost)

- Part 06: during bring-up no keyboard key may be mapped to `POWER` or `SLEEP` (`screen-off.md`).
- Part 07: owns the screen-off experiment 2 (doze knob service) if DPMS off/on fails on the phone.
- Information only, not a request: the panel driver reports a 68 x 68 mm panel ("guess"); the real 4.5-inch
  square panel is about 81 x 81 mm. Android takes density from `ro.sf.lcd_density` and only `xdpi`/`ydpi` from the
  connector size, so nothing breaks; a driver change is not justified by graphics.
