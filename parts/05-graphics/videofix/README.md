# videofix: YouTube / video playback kills SurfaceFlinger (YV12 import)

Date: 2026-12-12. Nothing here has run on the phone yet.

## What breaks

```
D skia    : Could not create EGL image, err = (0x3000)
E RenderEngine: Failed to create a valid texture. [..]:[736,1280] .. format:842094169
F RenderEngine: Unable to generate SkImage. isTextureValid:0 dataspace:138477568
```
(`~/passport-root/audio/run/t42.txt`, boot 25.) The chain, with the source read from the build VM's disk:

1. The software decoders always output `HAL_PIXEL_FORMAT_YV12` and pad the width: H.264/HEVC to 32
   (`frameworks/av/media/codec2/components/avc/C2SoftAvcDec.cpp:784-787`, `hevc/C2SoftHevcDec.cpp:775-778`),
   VP9/AV1 to 16 (`vpx/C2SoftVpxDec.cpp:791-803`, `gav1/C2SoftGav1Dec.cpp:666-687`). A 720x1280 H.264
   video becomes a 736x1280 buffer. No property changes this.
2. minigbm's `gbm_mesa` backend cannot allocate YV12 through GBM. It lays the buffer out with
   `drv_bo_from_format(bo, width, ...)`, so the stride is the width: Y 736, Cr and Cb 368 bytes
   (patch 0007, `gbm_mesa_internals.cpp` "spoofed format" branch; `drv_helpers.c` `subsample_stride`).
3. Mesa takes the buffer through the IMapper4 backend ("MESA: Using IMapper v4 API" in the logs):
   `u_gralloc_imapper4_api.cpp` `mapper4_get_buffer_basic_info` reads fourcc YVU420, 3 planes,
   strides 736/368/368. Gralloc reports the planes correctly.
4. `dri2_from_dma_bufs` -> `dri_create_image_from_winsys` (`src/gallium/frontends/dri/dri2.c`) uses the YUV
   lowering: one R8 texture per plane, through `pscreen->resource_from_handle`.
5. **freedreno refuses the chroma planes.** `fd_layout_resource_for_handle`
   (`src/gallium/drivers/freedreno/freedreno_resource.c:1681-1694`) requires the pitch to be a multiple of
   `gmem_align_w` texels; a3xx has `gmem_align_w = 32` (`src/freedreno/common/freedreno_devices.py:39`), so
   an R8 plane needs a pitch that is a multiple of 32 bytes. 368 is not.
6. `droid_create_image_from_native_buffer` (`src/egl/drivers/dri2/platform_android.c:71-114`) returns NULL
   without `_eglError`, hence `err = 0x3000` (EGL_SUCCESS). Skia RenderEngine then aborts:
   `LOG_ALWAYS_FATAL_IF` in `frameworks/native/libs/renderengine/skia/AutoBackendTexture.cpp:110`.

The buffer imports only when the decoder's padded width is a multiple of 64 (1280, 640, 1920 work;
720 portrait (736) and 854 (864) crash).

## The fix: chosen

A minigbm patch, `0014-gbm_mesa-align-stride-of-spoofed-formats.patch`. For formats GBM cannot allocate
(YV12, NV12, NV21, ...), it aligns the first plane's stride to 64 bytes. The YV12 chroma stride is then
a multiple of 32, and NV12's RG88 plane a multiple of 64. Android's YV12 rule
(`c_stride = ALIGN(stride/2, 16)`) still holds. The codec maps the buffer through `lockYCbCr`
(`C2AllocatorGralloc.cpp:545`), so it uses the new stride. Only one file changes on the phone:
`/vendor/lib/libminigbm_gralloc_gd.so`. Mesa and the framework stay as they are.

Two ways to get that file:

| File | How it was made | State |
|---|---|---|
| `out/libminigbm_gralloc_gd-binpatch.so` (sha256 `baae8fa5…bb91`) | `binpatch-minigbm.py` patches the shipped library (sha256 `a0361133…6027`, the same in `gpu2/` and `v3/vendor.img` and in the build output). It changes 68 bytes of `gbm_mesa_bo_create` and drops one verbose log call to make room. Checked by disassembly only | **ready now** |
| `out/libminigbm_gralloc_gd.so` | `build-minigbm.sh`: applies the source patch in the build VM and rebuilds only this library with aospext's ninja tree. Run it from the `passport-android` folder | **not built**: it needs the colima `android` VM, which was not started |

One difference between them: the binary patch aligns `width` to 64. The source patch aligns
`drv_stride_from_format(format, width, 0)` to 64, which also corrects 3-byte formats such as BGR888.
For YV12 and NV12 the result is the same.

For the next full vendor build: copy the patch to `parts/05-graphics/minigbm-patches/` and add it to
`SHA256SUMS`. Also raise `MINIGBM_PATCH_COUNT` in `check-graphics.py` from 13 to 14 (it checks the count).
aospext applies `*.patch` in name order, so 0014 goes after GloDroid's 13.

## Install on the phone (root adb over Wi-Fi)

The phone must still have the original library. Check first:

```sh
adb connect <phone-ip>:5555 && adb root && adb connect <phone-ip>:5555
adb shell sha256sum /vendor/lib/libminigbm_gralloc_gd.so   # must be a0361133b157efb90b605045e64e3753cf71010c6a92884fdc75d35cd8ba6027
```

### Step 1: test, not persistent (bind mount; gone after any restart)

```sh
F=libminigbm_gralloc_gd-binpatch.so        # or libminigbm_gralloc_gd.so once build-minigbm.sh has run
adb push ~/passport-root/videofix/out/$F /data/local/tmp/new-minigbm.so
adb shell 'set -e; B=/data/local/passport-bak; mkdir -p $B
  [ -e $B/libminigbm_gralloc_gd.so.orig ] || cp -a /vendor/lib/libminigbm_gralloc_gd.so $B/libminigbm_gralloc_gd.so.orig
  cp /data/local/tmp/new-minigbm.so $B/minigbm-new.so; chmod 644 $B/minigbm-new.so
  chcon $(ls -Z /vendor/lib/libminigbm_gralloc_gd.so | cut -d" " -f1) $B/minigbm-new.so
  nsenter -t 1 -m mount -o bind $B/minigbm-new.so /vendor/lib/libminigbm_gralloc_gd.so || mount -o bind $B/minigbm-new.so /vendor/lib/libminigbm_gralloc_gd.so
  sha256sum /vendor/lib/libminigbm_gralloc_gd.so
  setprop ctl.restart vendor.graphics.allocator-4-0'   # its .rc restarts surfaceflinger too
```

The screen restarts once. If lmkd then spins at 100 % CPU (HANDOFF.md), run `adb shell 'kill -9 $(pidof lmkd)'`.

Check:

```sh
adb shell 'grep minigbm /proc/$(pidof android.hardware.graphics.allocator@4.0-service.minigbm_gd)/maps | head -1'
adb logcat -c; # play a portrait Short (720x1280) and a 480p video in YouTube, then:
adb logcat -d | grep -E "Could not create EGL image|Unable to generate SkImage|minigbm|GBM-MESA" | tail
adb shell dumpsys SurfaceFlinger | grep -i -m3 "842094169\|YV12"
```

Pass: the video plays, there are no EGL image or SkImage lines, and surfaceflinger keeps its pid.

### Step 2: make it permanent (after step 1 passed)

```sh
adb shell 'set -e; grep -q " /vendor ext4 ro" /proc/mounts
  nsenter -t 1 -m umount -l /vendor/lib/libminigbm_gralloc_gd.so || umount -l /vendor/lib/libminigbm_gralloc_gd.so || true
  mount -o remount,rw /vendor
  cat /data/local/passport-bak/minigbm-new.so > /vendor/lib/libminigbm_gralloc_gd.so
  sync; mount -o remount,ro /vendor; echo 3 > /proc/sys/vm/drop_caches
  sha256sum /vendor/lib/libminigbm_gralloc_gd.so; ls -lZ /vendor/lib/libminigbm_gralloc_gd.so
  setprop ctl.restart vendor.graphics.allocator-4-0'
```

`cat >` keeps the file's owner, mode and SELinux label. The card's vendor partition cksum changes, so
`android-card/update-vendor-gpu.sh` and any later "expected cksum" check must be updated.

### Roll back

- Test mount: `adb shell 'nsenter -t 1 -m umount -l /vendor/lib/libminigbm_gralloc_gd.so || umount -l /vendor/lib/libminigbm_gralloc_gd.so; setprop ctl.restart vendor.graphics.allocator-4-0'`
  (or restart Android: the bind mount does not survive).
- Permanent: `adb shell 'mount -o remount,rw /vendor && cat /data/local/passport-bak/libminigbm_gralloc_gd.so.orig > /vendor/lib/libminigbm_gralloc_gd.so && sync && mount -o remount,ro /vendor && setprop ctl.restart vendor.graphics.allocator-4-0'`
  The original is also in `orig/` here.

## Fallback without new code (stops the crash, the video stays black)

`debug.renderengine.backend=threaded` selects the older GLES RenderEngine. When an EGLImage fails it logs
"Failed to create an EGLImage" and binds an empty image (`gl/GLESRenderEngine.cpp:715-719`); it does not abort.
It changes the compositor for everything, so use it only if the minigbm fix fails:
`adb shell 'setprop debug.renderengine.backend threaded; stop; start'` (lost at restart;
`/vendor/build.prop` has `skiaglthreaded`). To undo: `setprop debug.renderengine.backend skiaglthreaded; stop; start`.

## Options considered

1. **Gralloc stride (chosen).** One library, no Mesa or framework rebuild. Risk: low. It only affects
   buffers GBM cannot allocate; each row grows by up to 63 bytes. Camera YV12 was already 32-aligned and
   now becomes 64-aligned.
2. **Mesa: relax freedreno's pitch rule for sampler-only imports** (the comment there says a3xx's real
   minimum is 16 bytes). This needs a rebuild of `libgallium_dri.so` and a guess at a hardware limit
   nobody has tested. It also misses cases: VP9 426p gives chroma pitch 216, which is not a multiple of 16.
3. **Make the decoder output another format, or set a property:** not possible. YV12 is hard-coded in
   the c2.android decoders (lines above). Changing that means rebuilding the media swcodec APEX.
4. **RenderEngine option:** only the fallback above (no crash, no picture).

## Not verified

- Nothing ran on the phone. The binary patch was checked only by disassembly (`objdump`), against the
  source and the original instructions.
- `build-minigbm.sh` was not run (the `android` VM was not started). Whether the container's ninja
  rebuilds without asking meson to reconfigure is not checked either.
- Not shown on hardware: that Mesa's YUV lowering samples correctly on a3xx once the import passes
  (colours, chroma order). By the code, plane 1 is Cb and plane 2 is Cr, which is correct.
- Other paths that may still fail after this: HDR/10-bit (`RGBA_1010102`, P010), and the FP16 buffer
  that the allocator already refuses at boot (harmless today).

## Result (boot 46, 2026-12-13 23:20)

Step 1 run with the source build (sha256 933694ac...), bind mount. The allocator restart restarts the whole
framework (Wi-Fi back after about 35 s). YouTube Shorts and a normal video played; no "Could not create EGL
image" or "Unable to generate SkImage"; surfaceflinger kept its pid. Not on the card yet.
