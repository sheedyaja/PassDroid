# Part 05: graphics design

GPU-rendered Android 12L (LineageOS 19.1, 32-bit ARM) on the Passport's 1440x1440 command-mode DSI panel, with the
mainline 7.3.8 msm DRM driver. Marks used below: **[read]** = read from a source on 2026-12-10 (listed at the end);
**[host]** = checked by a command on this computer on 2026-12-10; **[memory]** = from general knowledge, not
re-checked; **[open]** = nobody knows yet, the build host or the phone decides.

## 1. The stack

| Layer | Choice | Built by | Module(s) |
|---|---|---|---|
| Kernel | msm DRM (MDP5 + DSI + A330), one node pair `/dev/dri/card0`, `renderD128` | part 01 | — |
| GL driver | Mesa **26.2.7** freedreno (gallium, a3xx), + upstream's two a3xx patches | aospext (meson) | `libEGL_mesa`, `libGLESv1_CM_mesa`, `libGLESv2_mesa`, `libgallium_dri`, `libgbm_mesa`, `dri_gbm` |
| GLES level | OpenGL ES 3.0 (`ro.opengles.version=196608`), no AEP, **no Vulkan** | — | — |
| Gralloc | **minigbm** (AOSP commit dd9c864 + 13 GloDroid patches), backend **gbm_mesa** | aospext (meson) | `android.hardware.graphics.allocator@4.0-service.minigbm_gd`, `android.hardware.graphics.mapper@4.0-impl.minigbm_gd`, `libminigbm_gralloc_gd`, `libgbm_mesa_wrapper` |
| Allocator / mapper HAL | HIDL allocator **4.0** (binderized), mapper **4.0** (passthrough) | — | vintf fragments in `vintf/` |
| Composer | **drm_hwcomposer** from the tree (aosp android-12.1.0_r22) as `hwcomposer.drm`, behind the HIDL **composer 2.4** passthrough service | Soong | `hwcomposer.drm`, `android.hardware.graphics.composer@2.4-impl`, `android.hardware.graphics.composer@2.4-service` |
| SurfaceFlinger RenderEngine | `skiaglthreaded` (Android 12's default) | — | property |
| HWUI | Skia GL (`debug.hwui.renderer=skiagl`, `ro.hwui.use_vulkan=false`) | — | property |
| Microcode | linux-firmware `qcom/a330_pm4.fw`, `qcom/a330_pfp.fw` in `/vendor/firmware/qcom/` | build host copy | `firmware.md` |

Files: `manifest-graphics.xml` (sources), `BoardConfigGraphics.mk` (build switches), `device-graphics.mk`
(packages, properties, firmware, overlay), `init/`, `vintf/`, `sepolicy/`, `overlay/`, `mesa-patches/`,
`minigbm-patches/`. Part 04 copies the folder to `device/blackberry/passport/graphics/` (the default of
`PASSPORT_GRAPHICS_DIR`), adds the manifest to its local manifests, includes the two makefiles, and leaves out
`BRIEF.md`, `REPORT.md` and `check-graphics.py` if it wants (they define no modules).

## 2. Why each choice

### Mesa 26.2.7, not the tree's Mesa

- The tree's `external/mesa3d` at android-12.1.0_r22 is Mesa **20.3.4** [host]. Neither a3xx patch applies to it
  [host], and a3xx fixes since 2020 (including the lockup upstream backported, mesa#12634) would be missing.
- Upstream Passport Linux made and tested both patches on Debian's mesa **26.2.7-1** (`image/inputs.sha256`,
  `image/src/mesa/build-armhf.sh`) [read], with the same 7.3.8 kernel. Using the same Mesa release keeps the one
  combination that is known to run this GPU without faults (`launcher/docs/status.md`: 16 game launches,
  8 terminal launches, 2 glmark2 runs with no fault after the kernel fixes) [read].
- Both patches apply to mesa-26.2.7 [host]. 0002 is upstream from 26.3.0 on, and on 26.3.2 `patch` would apply it a
  second time without error [host]; `mesa-patches/README.md` has the table. Moving to 26.3 later means dropping 0002.
- `FD_MESA_DEBUG=inorder`: upstream runs every client with it (GTK4 flicker) [read]. Kept as an `init` export for a
  start (`init/init.passport.graphics.rc`); it is a candidate for removal after a test.

### Building Mesa with aospext

Mesa removed its Android.mk build long ago; current Mesa builds with meson. Three ways exist to get a meson build
into an AOSP tree:

1. Mesa's own `android/Android.mk` (gated by `BOARD_MESA3D_USES_MESON_BUILD`) [read: present in mesa-26.2.7].
   It builds the tree as checked out, so the two patches would need a Mesa fork or a pre-build patch step.
2. **GloDroid aospext** (`meson_mesa3d.mk`, gate `BOARD_BUILD_AOSPEXT_MESA3D`) [read]: same idea, plus
   `BOARD_MESA3D_PATCHES_DIRS`, applied with `patch -f -p1` at build time [read: `tools/makefile_base.mk`], and the
   same tool builds minigbm (below). It adapts its outputs to the Mesa version (no `libglapi` from 25.0,
   `libgallium_dri` location from 24.2) and to the SDK (`libgbm_mesa` name and IMapper 4 linkage for SDK >= 30).
3. Mesa's documented NDK out-of-tree build (`docs.mesa3d.org/android.html`) [read]: builds prebuilt libraries
   outside AOSP. Workable but leaves us maintaining prebuilts.

Chosen: 2, because the patches stay plain files in this folder and Mesa and minigbm share one mechanism (and one
set of `libdrm`/`libgbm_mesa` pkg-config stubs). Mesa's own `android/Android.mk` stays inert: nothing sets
`BOARD_MESA3D_USES_MESON_BUILD` (`check-graphics.py` checks it). AOSP's 20.3.4 project is removed from the
manifest so its module names cannot collide (GloDroid does the same) [read: GloDroid `glodroid.xml`].

`libdrm`: Mesa 26.2.7 requires libdrm >= 2.4.109 [host: `meson.build` `_drm_ver`]; android-12.1.0_r22 ships
2.4.104 [host], and aospext takes the version for its pkg-config stub from `external/libdrm/meson.build` [read].
So `external/libdrm` moves to android-13.0.0_r1 (2.4.109), whose top-level `Android.bp` is identical to r22's
[host]. Whether the whole project builds in 12L is [open]; libdrm is used by other modules in the tree too.

### Gralloc: minigbm with the gbm_mesa backend

| Option | Verdict |
|---|---|
| **gbm_gralloc** | Rejected. A gralloc0 HAL module only, so Android 12 would run it through the deprecated allocator/mapper 2.0 passthrough shims; GloDroid replaced it with minigbm years ago (v0.7.x already ships minigbm gralloc4) [read]; it is not maintained for Android 12 [memory]. |
| **AOSP minigbm, `msm` backend** (`*.minigbm_msm`) | Rejected. Written for later Adrenos: linear pitch aligned to 64 bytes and UBWC buffers unless compression is off [host: `msm.c` at r22]. Mesa's freedreno refuses to import a buffer whose pitch is not a multiple of `gmem_align_w` pixels (32 on a3xx [memory]; `fd_resource_from_handle` check [host]), and a3xx has no UBWC. Odd-width buffers would fail or render garbage. |
| **minigbm + gbm_mesa** | **Chosen.** Buffers are allocated by Mesa's own GBM, so the layout is always the one freedreno expects; gralloc4 (allocator/mapper 4.0) metadata is standard, which drm_hwcomposer reads through `BufferInfoMapperMetadata` [host: drm_hwcomposer r22 `BufferInfoGetter.cpp`]. GloDroid's production stack [read]. |

Source: AOSP minigbm at dd9c864 plus GloDroid's 13 patches (gbm_mesa backend, meson build, backend property),
built by aospext's `meson_minigbm.mk`, exactly as GloDroid master does on Android 13 [read]. All 13 apply to that
commit [host]. A second copy of the same AOSP project at `vendor/passport/minigbm` keeps the tree's Soong
`external/minigbm` untouched; the dd9c864 tree has no `Android.bp`/`Android.mk` [host], so nothing is defined twice.

Why not GloDroid's Android-12-era fork (`glodroid_forks` tag `minigbm-v0.7.2`, Soong-built
`*.minigbm_gbm_mesa`) [read]: its `libgbm_mesa_wrapper` links `libgbm_mesa` as a Soong dependency. In GloDroid
0.7.x that came from a hand-written `Android.bp` in their Mesa 22.2 fork [read]; with Mesa 26 built by aospext,
`libgbm_mesa` is a Make prebuilt, and Soong modules cannot depend on Make modules [memory]. Building minigbm with
aospext too keeps both sides in Make.

`vendor.gralloc.minigbm.backend=gbm_mesa` is set because the patched meson build also compiles minigbm's `msm`
backend, which the default `auto` would select on an msm kernel [read: patches 0010, 0011].

### Composer: the tree's drm_hwcomposer behind composer 2.4

- drm_hwcomposer at android-12.1.0_r22 (LineageOS's pin) builds only HAL modules (`hwcomposer.drm` and
  variants); it has no composer service of its own [read]. Android 12's `hardware/interfaces` has the HIDL
  composer 2.4 passthrough (`graphics/composer/2.4/default`, `android.hardware.graphics.composer@2.4-service.rc`)
  [read]. GloDroid 0.7.x shipped exactly `composer@2.4-impl` + `composer@2.4-service` + `hwcomposer.drm` with
  `ro.hardware.hwcomposer=drm` [read: glodroid_device v0.7.6 `device-common.mk`].
- `hwcomposer.drm` (not `hwcomposer.drm_minigbm`): it uses gralloc4 metadata first (`BufferInfoMapperMetadata`),
  so it works with any IMapper 4 gralloc [host].
- It opens `/dev/dri/card%` (`vendor.hwc.drm.device`), sets universal planes and atomic, and keeps vsync with
  `drmWaitVBlank` [host]. The msm command-mode CRTC delivers vblank events from the ping-pong done interrupt
  [memory]; Phosh with atomic page flips works on this panel upstream [read], so atomic commits are known to work.
- `vendor.hwc.drm.use_overlay_planes=0` for bring-up: only the primary plane is used and the GPU composes
  everything [host: property in `DrmHwcTwo.cpp`]. The Passport kernel lowered the display bandwidth vote
  (commit 10) [read], MDP5 on 8974 has few pipes and the RGB/VIG/DMA split, and fewer moving parts make the first
  picture likelier. Turning overlays on is a later measurement.
- A newer drm_hwcomposer (aospext `meson_drmhwcomposer.mk`, GloDroid's `hwcomposer.drm_gd`) is the fallback if
  the r22 one misbehaves; it needs the GloDroid drm_hwcomposer patches as well.

### EGL / GLES and HWUI

- `ro.hardware.egl=mesa`: Android's EGL loader then loads `/vendor/lib/egl/lib{EGL,GLESv1_CM,GLESv2}_mesa.so`
  [memory]. Mesa's Android platform finds the msm render node and uses its `u_gralloc` (IMapper 4 on SDK 30-34)
  to read buffer layouts [read: aospext links mapper@4.0 for SDK < 35].
- `ro.opengles.version=196608` (3.0): a3xx freedreno exposes GLES 3.0 [memory: Mesa's feature matrix]. No
  `android.hardware.opengles.aep.xml`, no Vulkan feature files, `BOARD_MESA3D_VULKAN_DRIVERS` empty: Adreno 3xx
  has no Vulkan driver in Mesa (turnip starts at a6xx) [memory]. Non-GMS Android 12 does not require Vulkan
  [memory].
- HWUI: `debug.hwui.renderer=skiagl`, `ro.hwui.use_vulkan=false` [memory: Android 12 HWUI properties]. RenderEngine:
  `skiaglthreaded`, Android 12's default [memory]; `gles` is the fallback value if Skia RenderEngine misbehaves.
- `ro.surface_flinger.*`: no wide colour, no HDR, no colour management, no background blur (expensive on a3xx),
  three framebuffer buffers [memory: names from Android 12 `SurfaceFlingerProperties`].

### Density

The panel is 1440x1440 on a 4.5-inch diagonal: side 4.5 / sqrt(2) = 3.18 in (80.8 mm), so 452.5 ppi. Candidates:

| `ro.sf.lcd_density` | Width in dp | Note |
|---|---|---|
| 420 | 549 | small UI |
| 440 | 524 | |
| 453 (true) | 509 | physically correct, odd bucket |
| **480** (xxhdpi) | **480** | chosen: a standard bucket (exact xxhdpi assets), UI about 6 % larger than true size, still a phone layout (smallest width < 600 dp) |
| 560 | 411 | typical phone width; text very large for a 3.2-inch-wide screen |

Square screen: no rotation needed; part 04 may lock orientation. The kernel reports 68 x 68 mm (a guess in the
panel driver); only `xdpi`/`ydpi` come from it (`kernel-requests.md`).

### Screen off

Broken upstream, power button dead: Android must not blank the panel by itself during bring-up. `screen-off.md`.

## 3. How it is built in the 12L tree

1. Manifest: `manifest-graphics.xml` adds `vendor/passport/{mesa3d,minigbm,aospext}`, removes
   `external/mesa3d`, moves `external/libdrm` to 2.4.109.
2. Kati reads `vendor/passport/aospext/Android.mk`, which includes `meson_mesa3d.mk` and `meson_minigbm.mk`;
   both are active through `BoardConfigGraphics.mk`. At build time each copies its source to `out/`, applies the
   patch folder, writes pkg-config stubs for the AOSP libraries, runs meson + ninja with AOSP's clang and sysroot,
   and installs the results as prebuilt modules [read: aospext].
3. `device-graphics.mk` pulls the modules into the vendor image and copies the rc files, vintf fragments (via
   `DEVICE_MANIFEST_FILE`), sepolicy labels, overlay and the two firmware files.
4. Host tools the build host needs for aospext + Mesa 26.2.7 [read: Mesa `meson.build`; rest memory]: meson
   >= 1.4.0, ninja, python3 with `mako` and `pyyaml`, bison, flex, pkg-config, rsync. Python packages may need
   `pip install --user` on the build host's container (part 04's Docker image).

## 4. Risks, most likely first

| Risk | Effect | Fallback |
|---|---|---|
| Mesa 26.2.7 does not compile with Android 12's clang (r416183b, LLVM 12) or bionic at API 31 [open] | No GL driver | Point aospext at a newer prebuilt clang (aospext takes `LLVM_PREBUILTS_PATH`); else Mesa 24.x/25.x with the patches rebased |
| aospext main does not work on SDK 31 [open] | No build | An older aospext commit (GloDroid v0.8.2 pins 44a971c for Android 13) |
| libdrm 2.4.109 breaks another module in the tree [open] | Build errors elsewhere | Keep r22 libdrm for Soong and give aospext a separate newer libdrm only for Mesa |
| GloDroid's minigbm patches assume Android 13 APIs (gralloc4 metadata types, `libgralloctypes`) [open] | Allocator fails to build | Drop to `minigbm-v0.7.2`'s gbm_mesa sources as patches on the same commit |
| DPMS off/on breaks the panel (expected, `screen-off.md`) | Dark screen | Never blank; doze knob experiment |
| drm_hwcomposer r22 vs. MDP5 command mode (vsync, first commit) [open] | No picture though GL works | `vendor.hwc.backend_override`, newer drm_hwcomposer via aospext |
| GPU faults under Android's client mix (HWUI, RenderEngine threads) [open] | Lockups | Upstream's kernel recovery (commits 17, 18, 20) is in; logscan finds them; `FD_MESA_DEBUG` options |

## 5. On the phone (M3), in order

Needs M2 (shell over Wi-Fi adb). Nothing here has run.

1. `dmesg | grep -i a330` shows the firmware loaded at the first DRM open; `ls /dev/dri`.
2. `logcat -b all | grep -i -E 'gralloc|minigbm|gbm_mesa|EGL|hwc|SurfaceFlinger'`: backend `gbm_mesa`, EGL on
   `freedreno`/`FD330`.
3. Boot animation, then launcher visible.
4. Done criterion: ten app launches, then save `dmesg` to a file and run
   `python3 check-graphics.py logscan dmesg.txt` on the computer: it must report no GPU faults, hangs, SMMU faults
   or display timeouts.

## Sources

Read on 2026-12-10:

- `upstream/Blackberry-10-Linux-Passport` (015cc4b): `launcher/dts/passport-display.dtsi`, `passport-gpu.dtsi`,
  `launcher/docs/how-it-works.md`, `status.md`, `using.md`; `image/src/mesa/patches/*`, `build-armhf.sh`,
  `image/inputs.sha256`, `image/mk-rootfs.sh`, `image/files/usr/local/bin/passport-session`.
- `upstream/passport-kernel`: `drivers/gpu/drm/panel/panel-blackberry-passport.c`,
  `drivers/gpu/drm/msm/adreno/{a3xx_catalog.c,adreno_gpu.c}`, `drivers/gpu/drm/msm/msm_drv.c`, `msm_gpu.c`,
  `drivers/iommu/arm/arm-smmu/qcom_iommu.c`, `drivers/gpu/drm/msm/disp/mdp5/*`, `dsi/dsi_host.c`.
- LineageOS manifest: github.com/LineageOS/android, branch lineage-19.1, `default.xml` (aosp remote at
  android-12.1.0_r22; projects mesa3d, minigbm, drm_hwcomposer, libdrm from aosp).
- AOSP (android.googlesource.com), tag android-12.1.0_r22: `external/mesa3d/VERSION` (20.3.4),
  `external/drm_hwcomposer` (whole tree: `Android.bp`, `DrmHwcTwo.cpp`, `drm/*`, `bufferinfo/*`),
  `external/minigbm/{Android.bp,msm.c}`, `external/libdrm/{meson.build,Android.bp}`; android-13.0.0_r1
  `external/libdrm/{meson.build,Android.bp}`; `external/minigbm` commit dd9c864; tag android-12.1.0_r25
  `hardware/interfaces/graphics/composer/{2.1,2.4}/default/` (directory listings),
  `external/minigbm/cros_gralloc/gralloc4/Android.bp`.
- Mesa (gitlab.freedesktop.org/mesa/mesa): tags mesa-26.2.0 .. 26.3.2; at mesa-26.2.7: `VERSION`, `meson.build`,
  `android/Android.mk`, `src/gallium/drivers/freedreno/a3xx/fd3_{draw.c,emit.c,emit.h,resource.c}`,
  `freedreno_resource.c`; `fd3_emit.c` at 26.2.8, 26.3.0, 26.3.1, 26.3.2. docs.mesa3d.org/android.html.
- GloDroid (github.com/GloDroid): `aospext` main (`meson_mesa3d.mk`, `meson_minigbm.mk`,
  `meson_drmhwcomposer.mk`, `aospext_cross_compile.mk`, `tools/makefile_base.mk`); `glodroid_manifest` master
  (`glodroid.xml`, `aosp.xml`: Android 13) and tags v0.7.6, v0.8.0, v0.8.1; `glodroid_device` master
  (`common/graphics/{device.mk,board.mk,*.rc,*.xml,sepolicy/vendor/file_contexts}`, `patches/vendor/minigbm/*`)
  and v0.7.6 `common/device-common.mk`; `glodroid_forks` tags `minigbm-v0.7.2` (`Android.bp`,
  `gbm_mesa_driver/Android.bp`, `cros_gralloc/gralloc4/Android.bp`) and `mesa3d-v0.7.6` (`Android.bp`, `VERSION`).
- linux-firmware (git.kernel.org): `qcom/a330_pm4.fw`, `qcom/a330_pfp.fw` (hashed only), `WHENCE`.
- Search results only (not opened): Linaro Connect LVC21-319 GloDroid talk; drm-hwcomposer issues #61 (minigbm
  on Android 12 under virgl) and #76 (db845c regression).

Not read, so the statements resting on them are [memory]: AOSP init documentation (`export`, rc order), Android 12
HWUI and SurfaceFlinger property code, SettingsProvider resource names, Mesa's feature matrix for a3xx.
