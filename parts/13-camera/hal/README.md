# libcamera Android HAL build (part 13)

Out-of-tree armv7 Android (API 31) build of libcamera v0.8.0 (commit df8e348d) with its Android HAL. The
work folder is ~/passport-root/libcamera, mounted as /h in the passport-camhal:trixie image (Dockerfile here:
passport-kbuild:trixie + meson, ninja, pkg-config, python3-yaml/jinja2/ply, lld).

/h layout: src/ (libcamera git), sysroot/ (exported from the synced Lineage 19.1 tree: bionic headers, NDK r23
libc++ static, liblog/libcutils/libhardware headers, libyuv/libjpeg-turbo/libexif/libevent sources;
sysroot/l = link libraries: liblog, libhardware, libcutils, libsync, libutils from out/, libc/libm/libdl
from the phone's runtime APEX, crtbegin_so.o/crtend_so.o), prefix/ (static deps + .pc files), build/.

    docker run --rm -v ~/passport-root/libcamera:/h passport-camhal:trixie bash /h/build-deps.sh
    docker run --rm -v ~/passport-root/libcamera:/h passport-camhal:trixie bash /h/configure.sh

Apply patches/0001 to the libcamera tree first (git apply). It holds:
- thread.cpp: bionic has no pthread_setaffinity_np(); use sched_setaffinity() on the thread's kernel id.
- post_processor_yuv.cpp: the tree's old libyuv has no NV12Scale(); scale Y and UV planes (LIBCAMERA_OLD_LIBYUV).
- process.cpp: turn fdsan off in the forked IPA child (Android aborted it when it closed inherited fds).
- ipa_manager.cpp: no crypto library on this build, so trust IPA modules only from IPA_MODULE_DIR
  (/vendor/lib/libcamera/ipa, read-only vendor); others run isolated.
- camera_hal_config.cpp: LIBCAMERA_HAL_CONFIG env var for tests (default stays /vendor/etc/camera_hal.yaml).
- simple.cpp: filling in the default bufferCount (0 -> 4) no longer marks the configuration Adjusted (the HAL
  refuses any Adjusted configuration, so configure_streams failed with -22).
- camera_device.cpp createFrameBuffer(): never read data[i] past numFds (a one-fd NV12 handle gave plane 1 a
  random fd: "Failed to mmap plane: No such device").
- generic_frame_buffer_allocator.cpp: no dlclose() of a missing gralloc module (crash at stream close).
  build-deps.sh now writes libhardware.pc, so the HAL links the real libhardware.
- ipa_manager.cpp (again): the build signs IPA modules (openssl program on the host) but the phone has no
  crypto library ("Public key not valid"); then the Android trust rule applies too. LIBCAMERA_IPA_TRUST_DIR
  (root only) trusts a test folder.
- software_isp/debayer_cpu: NV12 output (RGBX lines, then BT.601 full-range Y + UV). Android needs NV12 for
  IMPLEMENTATION_DEFINED and YCbCr_420_888; the soft ISP had RGB only.

rt/: emutls.c (NDK r23 libc++ uses emulated TLS; Debian clang has no Android compiler-rt) and
crtend_android.S. Build volume camhal-build (/b) avoids the clock skew of the shared folder.

Status 2026-12-12 (boot 43, from /data/local/tmp/camhal with LD_LIBRARY_PATH and LIBCAMERA_* paths):
- Build: libcamera-base.so 180 KB, libcamera.so 1.7 MB, libcamera-hal.so 756 KB, ipa_softisp.so 407 KB,
  softisp_ipa_proxy; libc++_shared.so (NDK r23) beside them. No errors.
- tools/haltest: HAL module "libcamera camera HALv3 module", init 0, 1 camera, facing back, orientation 0,
  device version 3.3, hardware level LIMITED. The simple pipeline found sensor -> csiphy0 -> csid0 -> ispif0
  -> vfe0_rdi0 with 2096x1560 and 4208x3120. The IPA runs isolated from /data (proxy works after the fdsan fix).
- Missing: IMX135 camera sensor helper and static properties in libcamera (black level 64, gain 256/(256-c),
  unit cell 1.12 um, delays); tuning file imx135.yaml; no capture through the HAL yet; the image has no
  camera provider service yet.

Capture through the HAL, 2026-12-12 boot 43 (tools/cam3test.c: camera3 client, YCbCr_420_888 into
/dev/dma_heap/system buffers, one fd per buffer):
- 1920x1080, 30 of 30 frames, first frame 0.20 s after the first request, 22.4 fps (one request in flight),
  IPA in-process. Hottest zone 45 -> 53 C. No kernel errors.
- Picture right way up, straight, neutral grey (grey-world AWB). Dark (Y median 39, p99 102): no IMX135 sensor
  helper, so AE has no gain model. Soft: fixed focus. 1920x1080 is a centre crop of the 2096x1560 mode.
- Isolated IPA (signature path) crashes the proxy with SIGBUS BUS_ADRALN in ControlSerializer::deserialize
  (unaligned access in the IPC data). Not used now (IPA in-process); fix before anything needs isolation.
  Isolation also needs user namespaces (avc denied create user_namespace for su; enforcing would refuse).
- "Control 0x271a is not valid": an Android control the IMX135 has no V4L2 match for (harmless, check later).

Auto exposure, 2026-12-12 boot 43 (patch 0001 now also has these):
- libipa camera_sensor_helper: "imx135" helper, black level 64 (4096 at 16 bits), analogue gain
  256 / (256 - code), code 0-224 (1x-8x).
- camera_sensor_properties: "imx135" entry: unit cell 1.12 um, test pattern modes (driver menu order 0-4),
  delays exposure 2 / gain 1 / vblank 2 / hblank 2 (the imx219 values; not measured).
- libipa agc: the soft ISP did not drive VBLANK, so exposure stopped at 1635 lines (frame length at 45 fps).
  Now the AGC takes the exposure margin (frame height - max exposure at default VBLANK), allows exposure up
  to the longest frame, and computes VBLANK per frame. Default max frame duration 66.7 ms (15 fps floor) when
  the app sets no FrameDurationLimits. Frames without statistics keep a frame long enough for their exposure
  (upstream used the shortest frame, so the kernel clamped the exposure on every such frame).
- softisp: sends V4L2_CID_VBLANK with exposure and gain.
- simple pipeline: VBLANK in DelayedControls (priority write); with no frame-start event (our case) VBLANK
  is written first, in its own call: the kernel checks all values of one call against the old exposure range.
- Result, dim room at night, 1920x1080, 60 frames: sensor at exposure 4975 / VBLANK 3420 / gain 8x
  (tools/ctlget reads them from /dev/v4l-subdev17 during streaming). Mean Y 44 -> 80, steady from frame 9
  (about 0.6 s). Frame: Y median 70 (was 39), p5 34, p99 174, no clipping, U/V 127/127 (neutral).
  14.9 fps (15 fps floor, the AGC wanted 1.9x more). Hottest zone 45-47 C. No crash.
- Still open: Android AE_TARGET_FPS_RANGE is not mapped to FrameDurationLimits (the HAL echoes it);
  imx135.yaml tuning (CCM, lens shading); digital gain is not applied by the soft ISP.
