# Adreno 330 microcode

Never committed to this repository (AGENTS.md rule 5). This page says what the files are, where they come from,
where they go, and how the kernel finds them.

## The files

| Kernel name | Size | sha256 (linux-firmware, 2026-12-10) |
|---|---|---|
| `qcom/a330_pm4.fw` | 9220 bytes | `2057bff39ad2ab0b4d4ad755c52bf9d0c139293aa823bde992094ce27304b000` |
| `qcom/a330_pfp.fw` | 2212 bytes | `e4ee76b287961f56e6a606ed5baf7127d9fd9a0d421b516af32fa655f1fdb5de` |

- Source: linux-firmware, `qcom/` (git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git, HEAD
  32e190be1d34 on 2026-12-10). The sums above were taken from that HEAD; the files were downloaded to a temporary
  folder only to hash them and then deleted.
- Licence: linux-firmware `WHENCE`, section "Driver: adreno": "Redistributable. See LICENSE.qcom and NOTICE.qcom".
  Shipping them in a vendor image is allowed by that licence; keeping them out of this repository is our rule.
- Debian packages the same files in `firmware-qcom-soc` (upstream Passport Linux installs that package and puts
  the two files in its initrd: `launcher/docs/using.md`). Whether Debian's copy is byte-identical to the sums
  above was not checked.
- Which names the kernel asks for: `drivers/gpu/drm/msm/adreno/a3xx_catalog.c` in `upstream/passport-kernel`,
  chip id 0x03000512: `[ADRENO_FW_PM4] = "a330_pm4.fw"`, `[ADRENO_FW_PFP] = "a330_pfp.fw"`. No zap shader
  (a3xx has none).

## Where they go in the build

`device-graphics.mk` copies `$(PASSPORT_GPU_FIRMWARE_DIR)/qcom/a330_{pm4,pfp}.fw` (default
`vendor/passport-firmware/`, outside every git project of the tree) to `/vendor/firmware/qcom/`. If either file
is missing, the build stops with an error that names this page. The build host operator fetches them once:

```
mkdir -p vendor/passport-firmware/qcom
# copy a330_pm4.fw and a330_pfp.fw from a linux-firmware checkout, then:
sha256sum vendor/passport-firmware/qcom/a330_*.fw   # compare with the table above
```

`check-graphics.py --firmware-dir DIR` checks names and sums of a directory before a build.

## How the kernel finds them on the phone

1. `adreno_load_gpu()` runs at the first `open()` of any DRM node (`msm_drv.c` `msm_open` -> `load_gpu`), not at
   probe. On Android that is the composer or the allocator service, long after `/vendor` is mounted.
2. `adreno_request_fw()` (`adreno_gpu.c`) uses `request_firmware_direct()`: first `qcom/<name>`, then `<name>`.
   Direct means no user-mode helper, so ueventd's firmware directories are **not** used. The kernel only looks in
   its built-in paths (`/lib/firmware/...`, which Android does not have) and in `firmware_class.path`.
3. Part 02 sets `firmware_class.path=/mnt/vendor/passport-fw` in the boot arguments (`mk-dtb-android.sh`) and
   fills that tmpfs from `/vendor/firmware` in `on post-fs` (`init.passport.boot.rc`, `passport-boot.sh
   fw-import`), before any HAL or SurfaceFlinger starts. With the files in `/vendor/firmware/qcom/`, the GPU finds
   `/mnt/vendor/passport-fw/qcom/a330_pm4.fw`. Nothing more is needed from part 02 (see `kernel-requests.md`).
4. If the files are missing, the kernel logs `failed to load a330_pm4.fw` and the GPU is not created; `load_gpu`
   retries at the next open. Mesa then has no GPU and EGL fails: SurfaceFlinger restarts in a loop and the screen
   stays black. `check-graphics.py logscan` reports that line.

Not verified: any of this on the phone. The order of fw-import before the first DRM open is read from part 02's
files and AOSP's class order, not observed.
