# Camera HAL plan (part 13, 2026-12-12)

Goal: Android apps see the rear camera. Base: the clean kernel modules (KERNEL-PLAN.md 25-26) give
/dev/media0, the IMX135 sub-device and vfe0_rdi0 with SRGGB10P 2096x1560 frames (stride 2624).

## Choice: libcamera Android HAL (camera3 module), not the mainline AIDL HAL

| | mainline HAL (hardware/mainline/common) | libcamera Android HAL |
|---|---|---|
| Interface | AIDL camera provider V4 (Android 15+) | camera3 `camera_module_t`, loaded by the HIDL provider@2.4 legacy wrapper |
| On LineageOS 19.1 (Android 12L) | does not build: no AIDL camera provider before Android 13 | builds: hardware/interfaces/camera/provider/2.4/default is in the tree |
| Raw Bayer, CAMSS | basic CPU soft ISP | simple pipeline + soft ISP, first made for qcom-camss; amami's patches (black level, AWB, contrast AF) apply |
| Work | port ~6,000 lines from AIDL to HIDL | build + configure + small IMX135 helper |

The mainline HAL is the better design for a new Lineage branch. On 19.1 it is a port of the whole
provider/device/session layer. libcamera is the short path.

## Build: out-of-tree, prebuilt into the vendor image

- Compiler: clang 19 (passport-kbuild image) with target armv7a-linux-androideabi31.
- Sysroot and libraries from the synced Lineage tree (volume passport-android-src, VM colima "android"):
  bionic and libc++ (prebuilts/ndk r23, libc++ 11, static), libhardware/camera3 headers, system/media
  camera_metadata, external/libyuv, libjpeg-turbo, libexif. Shared system libraries link against stubs
  from out/target/product/passport.
- Risk: libcamera needs C++20; libc++ 11 has only part of the C++20 library. Fallback: a newer NDK
  (download, ask first).
- Meson options: `-Dandroid=enabled -Dandroid_platform=generic -Dpipelines=simple -Dipas=simple
  -Dsoftisp=enabled -Dv4l2=false -Dcam=disabled -Dqcam=disabled -Dgstreamer=disabled -Dtest=false
  -Ddocumentation=disabled`.
- Output: /vendor/lib/hw/camera.libcamera.so, /vendor/lib/libcamera*.so, IPA module + tuning file
  (/vendor/lib/libcamera/ipa, /vendor/share/libcamera/ipa/simple/imx135.yaml), /vendor/etc/camera/camera_hal.yaml.
- Android side: PRODUCT_PACKAGES android.hardware.camera.provider@2.4-service + -impl,
  ro.hardware.camera=libcamera, camera permission xml, sepolicy for /dev/media* /dev/video* /dev/v4l-subdev*.

## IMX135 for libcamera

- Sensor helper (src/ipa/libipa/camera_sensor_helper.cpp): black level 4096 (16-bit scale = 64 at 10 bit),
  analogue gain 256 / (256 - code), code 0-224.
- Sensor properties: unit cell 1.12 um, test pattern modes.
- Tuning file: simple soft ISP defaults (Agc, Awb, BlackLevel, Lut), then CCM later.
- Media graph: the simple pipeline must accept qcom-camss on msm8974 (check the supported-devices list)
  and route sensor -> csiphy0 -> csid0 -> ispif0 -> vfe0_rdi0.

## Steps

1. Get libcamera source (download: needs the user's OK).
2. Cross-build libcamera + HAL for armv7 Android; fix the C++20 gaps.
3. On the phone, without a new image: run libcamera's `cam` (build it too for the test) to list and capture
   through the simple pipeline + soft ISP.
4. Load the HAL in a running boot (bind-mount over /vendor/lib/hw, or a test vendor overlay) and open the
   Camera app.
5. Put the prebuilts in the device tree (camera.mk) and build the image.
6. Image quality: AE/AWB tuning, lens shading, CCM; focus motor (amami's contrast AF patch); front camera.

## Reference: nghoang's full-eMMC LineageOS 19.1 (read 2026-12-12)

- Repository has only README + oslo.json; no kernel or device source (README credits BBAndroids, no link).
- Newest release v88-r1 (2026-12-08, pre-release): "Fixed camera, open the camera fast". No other camera
  detail in the README, the 4 releases or the 4 open issues.
- Their kernel is downstream (3.4-era, Qualcomm PIL, converted eMMC). Its camera stack is then Qualcomm's
  msm_camera driver + mm-camera blobs, which talk VIDIOC_MSM_* ioctls. Those blobs cannot run on our mainline
  CAMSS, so their HAL is not a shortcut for us.
- What their image could still give (only by reading its files, never flashing; download 791 MB needs the
  user's OK): the rear and front sensor names, AF actuator type and its I2C address, flash LED driver,
  orientation and facing, supported sizes (media_profiles), camera power order. Blobs and tuning stay local,
  never in git.
- Facts from their v88-r1 image (zip sha256 eb6c3686..., matches the release page; read on the Mac only, kept
  local under ~/passport-root/ref-nghoang; no blob or tuning file copied into git):
  - boot.img: downstream kernel, 6 dtbs (Wolverine, Wolverine V5+, Wichita, Oslo 1.1 / 2.5 / 6.1), cmdline
    permissive userdebug.
  - Rear (camera@0): imx135, CCI master 1, slave 0x20 (7-bit 0x10), chip id 0x0016 = 0x0135, CSIPHY0/CSID0,
    lanes mask 0x1f, lane assign 0x4320. GPIOs: 15 MCLK, 23 reset, 27 LDO enable (the same as our driver).
    Supplies: vdig = PM8941 L3 1.05 V, vio = PM8941 LVS3. Power order: reset low, standby (27) low then high,
    vdig, vio, MCLK, reset low then high (delays 1-5 ms). MCLK cfg value 0xf42400 = 16 MHz there
    (we run what BB10 set up; check our rate if timing ever looks wrong). Mount angle 0 on Oslo 2.5 / 6.1,
    90 on Oslo 1.1.
  - Focus actuator: "rumba_sa" (libactuator_rumba_sa*.so), CCI master 1, address 0x48 (7-bit 0x24). An EEPROM
    "bbryimx135" (OTP calibration, 9 blocks) answers at the same address.
  - Front (camera@1): "a2030", CCI master 0, slave 0x6c (7-bit 0x36), chip id reg 0x3000 = 0x1501, CSIPHY1/CSID1,
    2 lanes (mask 0x03). GPIOs: 17 MCLK, 14 reset, 27 LDO enable (shared with the rear). vio = LVS3 only.
    Two module makers (chromatix "lgit" and "semco"); OTP "bbrya2030" in the sensor.
  - Flash: qcom,camera-led-flash, type 1, torch source and two flash sources = PM8941 flash LEDs.
  - Their HAL: Qualcomm QCamera2 camera.msm8974.so + mm-qcamera-daemon, through
    android.hardware.camera.provider@2.4-impl-legacy (the same provider wrapper we will use for libcamera).
  - media_profiles: rear camcorder profiles up to 3840 wide (4K) and 1920x1080; front up to 1280x720.
  - The image stays in the colima volume nghoang-sys (2.7 GB) for the AF step (actuator tables); delete it after.
- Issue #2 notes for our own build later: their image is userdebug + permissive, adb root open, apps signed
  with the AOSP test key; a root sh loop with "sleep 30" costs standby battery. We avoid all of these.

## Progress 2026-12-12 (boot 43)
- HAL builds, lists the camera, captures 1920x1080 at 15-22 fps with the in-process IPA.
- Auto exposure works: IMX135 helper + properties, VBLANK control in the AGC (details in hal/README.md).
- Next: camera provider in the image (provider@2.4 legacy wrapper, ro.hardware.camera, vendor files,
  sepolicy); map AE_TARGET_FPS_RANGE; imx135.yaml tuning; AF actuator; front camera; flash.

## Camera provider in the device tree (2026-12-12, Mac)
- Checked first: nghoang's v88-r1 declares android.hardware.camera.provider@2.4 legacy/0 as passthrough (32-bit,
  cameraserver loads the QCamera2 module in its own process) and installs
  android.hardware.camera.flash-autofocus.xml + android.hardware.camera.front.xml. We use the binderized AOSP
  android.hardware.camera.provider@2.4-service (service vendor.camera-provider-2-4, user cameraserver, group
  camera): libcamera stays out of cameraserver, and its threads and the soft ISP run in hal_camera_default.
- hal/package.sh: makes the camera-hal/ input folder from the libcamera install (stripped: 2.6 MB in all, was
  7.4 MB) with SHA256SUMS. Files: /vendor/lib/hw/camera.libcamera.so (libcamera-hal.so), libcamera.so,
  libcamera-base.so, libc++_shared.so (NDK r23, its own soname beside the platform libc++.so; only the C camera3
  interface crosses), lib/libcamera/ipa/ipa_softisp.so, share/libcamera/ipa/softisp/uncalibrated.yaml.
  Compiled-in paths need no environment: IPA_MODULE_DIR /vendor/lib/libcamera/ipa, config
  /vendor/etc/libcamera/camera_hal.yaml, IPA data /vendor/share/libcamera/ipa.
- Part 04:
  - build/stage-inputs.sh: optional camera-hal/ (all files, SHA256SUMS must match) -> vendor/passport-camera-hal.
    Fake-tree test: no folder, good folder, changed file, missing file: all as expected.
  - camera/camera.mk: with the HAL staged: provider 2.4 impl + service, ro.hardware.camera=libcamera (vendor
    property), the HAL files, camera_hal.yaml, android.hardware.camera.passport.xml (camera + camera.any only:
    no autofocus, no flash, no front camera yet).
  - BoardConfig.mk: with the HAL staged: camera/manifest_camera.xml (hwbinder 2.4 legacy/0) and
    camera/sepolicy (labels /dev/media* and /dev/v4l-subdev* as video_device; AOSP labels only /dev/video*.
    AOSP hal_camera already allows video_device and the system dma heap).
  - passport-camera.sh sets vendor.passport.camera.up=1 when the sensor is up; init.passport.camera.rc then
    restarts vendor.camera-provider-2-4 (libcamera has no udev here, so it looks for cameras only at start).
  - check-tree: 0 errors; selftest PASS. Names checked in the LineageOS 19.1 tree.
- Not done: no image built with the HAL; no test of the provider on the phone (camera runs need the user there).
- Enforcing later: collect hal_camera_default avc lines (sysfs walk of the media graph is expected).

## Not a phone stop (boot 43, 2026-12-12 ~22:33-22:46)
- At 22:37 adb was "offline" and neither address answered ping; no BB10 USB link (expected while Android runs).
  At 22:46 the phone answered on <phone-ip>: uptime 62 min (no restart since the 21:42 launch). It had moved
  to the other Wi-Fi network. No kernel errors except brcmf "fail to get arp ip table" at the network change.
- One short peak to 64 C at the reconnect, 50-54 C a minute later, CPU idle, no camera process left.
- So boot 43 did NOT stop after captures. Boot 42's "stop" (no ping, adb offline) may also have been a network
  change: not proven either way (boot 42 had no mb-end line, and the user later saw the BB10 home screen).

## Provider binaries build stopped (2026-12-12 ~22:45)
- build.sh android.hardware.camera.provider@2.4-service android.hardware.camera.provider@2.4-impl (log
  21-...): soong regenerated its globs (89 of 90 steps), and the Docker VM disk grew on the Mac. The space guard
  stopped the build at 2 GiB free on the Mac. Nothing new was installed. fstrim in both VMs gave space back
  (4.7 GiB free after). The Android VM is stopped.
- Any build in the Android VM needs more free space on the Mac first (soong rewrites its large build files).
  The next image with the camera HAL waits for that. Without a build, the provider service is not in vendor.img.

## Provider binaries built (2026-12-13)

- `run.sh` measured the Mac disk, not the external data disk. Fixed (commit 8ce0b48).
- The inputs folder had m1 modules. It now has the m3 tree (57 modules). The m1 tree is in `android-inputs-modules-m1`.
- `soong_build` was killed (out of memory): two VMs used 20 GiB on a 16 GiB Mac. Stop the libcamera VM during Android
  builds. The Android VM has a 16 GiB swap file on the external data disk (`swapon` again after a VM restart).
- Build 23: `android.hardware.camera.provider@2.4-service`, its rc and `-impl.so` built (rc=0, 426 s). VM free 38 GiB.
- Not done: vendor.img. Building it from the inputs drops the sound and camera module sets (no `sound-modules/`,
  no `camera-modules/` in the inputs). Next: stage both sets, or add the camera files to the boot 43 vendor.img.

## Camera added to the boot 43 vendor.img (2026-12-13)

- `hal/patch-vendor.sh` adds the camera to a copy of an existing vendor.img with debugfs (no full build):
  provider service + rc, -impl, 19 vendor libraries it needs (camera HIDL interfaces and device impls; the rest are
  VNDK/LLNDK in /system), the libcamera HAL, camera_hal.yaml, feature xml, vintf fragment, init.passport.camera.rc,
  passport-camera.sh, the 17 camera modules (m3), and `ro.hardware.camera=libcamera` in build.prop.
- Labels from plat_file_contexts + the image's vendor_file_contexts. A self-check compares the matcher with 8 files
  already in the image and stops on a difference. The service gets hal_camera_default_exec.
- Base: `v3/vendor.img` (the last image written to the card, update-vendor-v3.sh). Result: e2fsck clean,
  582 inodes, 15923 of 131072 blocks used. The HAL file hash agrees with the package SHA256SUMS.
- The modules load only by name (modules.load is not read), so the camera stays off until
  `persist.vendor.passport.camera=1`. The provider starts at boot and sees no camera until the rc restarts it.
- Not verified: that the card still holds v3/vendor.img (the card-update script stops if it does not), the camera
  modules in camera-k/out against the phone's /data/local/tmp/cam/clean set, and anything on the phone.

## Boot 44: provider on the phone (2026-12-13)

- The card held a newer vendor image than v3 (RIL, lights, audio HAL, GPU rc). patch-vendor.sh ran on a read copy
  of the card partition; only the camera files and one build.prop line differ. Written with update-vendor-cam.sh
  (user yes), read back OK.
- Boot 44: `ro.hardware.camera=libcamera`; vendor.camera-provider-2-4 running as u:r:hal_camera_default:s0;
  lshal lists ICameraProvider/legacy/0 and cameraserver uses it; 0 camera devices (camera off, as planned).
- avc denials (permissive): hal_camera_default on /dev/binderfs/vndbinder (read write open ioctl map). Needs
  `vndbinder_use(hal_camera_default)` in camera/sepolicy before enforcing.
- Next, with the user present: setprop persist.vendor.passport.camera 1, start vendor.passport-camera, check that
  the provider restarts and the camera count is 1, then one capture in the camera app.

## Boot 44: first camera app run, phone stopped (2026-12-13)

- persist.vendor.passport.camera=1 + start vendor.passport-camera: modules loaded, IMX135 found, the rc restarted
  the provider. The provider then saw 0 cameras: /dev/media0 and /dev/v4l-subdev* were root 0600 (the card's
  vendor ueventd.rc is older than the tree and has no camera lines). After chown system:camera + chmod 0660 by hand
  and a provider restart: 1 camera, facing back.
- `am start -a android.media.action.STILL_IMAGE_CAMERA` (com.android.camera2): adb went offline within ~10 s, no
  ping; the phone went back to BB10. No kernel log: the live log script followed <phone-ip>, which was not the
  Passport (boot44/auto.sh found another adb device there). Before: battery 30 °C, CPU 64 °C.
- Fixed for the next image: patch-vendor.sh adds the three camera lines to /etc/ueventd.rc (commit da2c9e2).
- persist.vendor.passport.camera is still 1 on the phone: the next Android boot loads the camera modules after
  boot_completed. No app opens the camera by itself.
- Next: keep a kernel log that survives (dmesg -w to a file on the Mac from the right device, or pstore/ramoops),
  then capture with cam3test through the provider path (not the app) at 1920x1080 first, then the app. Check the
  launch script: accept an adb device only when ro.product.device is passport.

## Boot 45: no adb, back in BB10 after ~20 min (2026-12-13)

- Launched 09:48 (battery 37 °C, radio OFF), hand-off 09:48:41. No Passport adb on <lan-ip> or <hotspot-ip>
  until 10:41. BB10 boot time 10:09:42, so Android ran about 20 minutes and then the phone reset.
- Not known: whether Android joined any Wi-Fi (the phone hotspot had left; the home Wi-Fi network may not be saved on
  the Passport), and what reset it. persist.vendor.passport.camera was still 1, so the camera loader likely ran
  after boot_completed. No log: the live log needs adb.
- boot45/auto.sh and livelog.sh accept only a device with ro.product.device=passport, set the camera autostart to
  0 first, and copy /sys/fs/pstore. They need the Passport on a network the Mac can reach.

## Boot 45, run 2 (2026-12-13 22:11, home Wi-Fi)

- Launch 22:11:32 (battery 32 C, radio OFF), hand-off 22:12:07, adb found 22:14:47.
- The camera loader ran before the script set `persist.vendor.passport.camera` to 0 (loader state `stopped`,
  imx135 and qcom_camss loaded). The ueventd lines work: `/dev/media0` and `/dev/video0` are `system camera 0660`,
  cameraserver lists 1 camera with no manual fix.
- First minutes: GMS sync used about 240 % CPU, CPU zones 85-92 C, frequency throttled to 1.73 GHz by the
  75 C passive trip (critical trip 115 C). Load, not a fault.
- pstore was empty: the earlier reset left no ramoops.
- The earlier 20-min run left its logs on the card FAT (`android-logs/boot-44`, copied to the Mac, local only):
  Wi-Fi up (dhcp bound at 74 s, no internet), boot_completed at 108 s, alive-loop started at 36 s. kmsg ends at
  1253 s with normal healthd lines, no panic or oops. So the 1200 s boot budget is not the cause (it applies only
  before boot_completed). One odd event at 421 s: `spmi cleanup_irq apid=55` and `unexpected IRQ trap at vector 21`.
  Candidates: the TZ secure watchdog kick (every 240 s) or the PMIC pets (1 s). Not proven.
- This run streams dmesg and logcat to the Mac, so a second reset leaves its last lines.

## Boot 45 run 2: first live preview and photo in the camera app (2026-12-13 22:23-22:45, user present)

Test tool: `ndkcam` (camera2 NDK, one YUV stream, saves the last frame), built with the AOSP clang against the
build tree (source kept outside git). A native camera2 client must start a binder thread pool
(`ABinderProcess_startThreadPool`), or cameraserver waits forever in `dequeueBuffer` into the client's
BufferQueue.

Faults found and fixed in the HAL (patch `hal/patches/0002-passport-gralloc-buffers-and-one-stream.patch`,
on top of 0001; tested on the phone with a bind mount over `/vendor/lib/hw/camera.libcamera.so`, not yet on
the card):

1. `Discontiguous planes are not supported`, then FATAL `Failed to create CameraBuffer`: minigbm gives each
   plane its own fd (a dup of one dmabuf). The HAL now reads the cros_gralloc handle (magic 0xABCDDCBA):
   checks that all plane fds are the same dmabuf (fstat), takes offsets, sizes and strides from the handle,
   warns when the gralloc stride is not the libcamera stride.
2. `Software ISP does not support multiple processed streams` (camera app: preview + still stream): the HAL
   keeps the largest NV12 stream as the libcamera stream and makes the smaller NV12 streams from it with the
   YUV post-processor (Mapped streams, down-scaling).
3. Output capped at 2048x1536 (binned sensor mode 2096x1560). Measured with ndkcam: 1280x960, 1600x1200 and
   2048x1536 at about 16 fps. The full mode (2100x1560 and up, sensor 4208x3120) does not start: camss gives
   3 of 4 raw buffers (`Not enough buffers provided by V4L2VideoDevice`), and the gralloc stride (4224) is
   not the libcamera stride (4200).
4. YUV streams were dropped from the static metadata by the CTS 30 fps rule (all sizes report 43 ms). Rule
   lowered to 10 fps. `aeAvailableTargetFpsRanges` is now [2 23] [23 23] (was garbage).
5. The HAL-internal source buffer (preview request without the still buffer) failed: the only gralloc0
   module is `gralloc.default.so`, which cannot allocate YUV (-EINVAL). Internal NV12 buffers now come from
   `/dev/dma_heap/system` (CPU use only).

Result: ndkcam frames are correct (1280x960, stride 1280, neutral colour, no skew). The camera app shows a
live preview (user), and the shutter saved a 2048x1521 JPEG. CPU 72 C with the preview on, 70 C after.
Photos and frames stay on the Mac only.

Side faults:
- cameraserver SIGSEGV in `VendorTagDescriptorCache::writeToParcel` when two providers were registered at
  the same time (my manual restarts). Do not run a manual provider next to the init service.
- Autofocus does not work (user): no VCM actuator driver yet; the lens stays at rest (far focus).

Uptime passed 1470 s with no reset, so the earlier 21-min silent reset did not repeat in this run.

Next: rebuild the camera vendor image with HAL patch 0002 (card write needs the user's yes); sepolicy for
hal_camera_default (vndbinder, dmabuf_system_heap_device); AF actuator; imx135 tuning file.

## Boot 46: fixed HAL on the card (2026-12-13 22:50-22:58)

- New camera vendor image: the boot 45 card image with only `/lib/hw/camera.libcamera.so` replaced by the
  HAL with patch 0002 (sha256 caed0f8b...; mode 0644, root, `vendor_file`). e2fsck clean. Written with the
  user's yes: card 570385979 -> 346393002, VENDOR OK. (debugfs 1.45 `write` needs `cd` into the folder; a
  target path makes the file in the wrong place.)
- Boot 46: launch 22:54:21 (battery 38 C, radio OFF), adb 22:55:52. Camera autostart set to 1 after boot;
  the loader ran, 1 camera. The camera app shows a live preview from the card image (user). No crash.
- CPU 85 C right after boot with the preview on (boot load + GMS); close the app when not in use.

## Autofocus step 1: actuator facts and a read-only probe (boot 46, 2026-12-13 23:00-23:20)

Shared references checked (memory rule): local notes, BBAndroids dts (harvest), nghoang v88-r1 (read only,
local), postmarketos-amami (BU64296 VCM driver 0101/0102, libcamera contrast AF 0007). bb2droid and
qcom-volte have no camera AF.

From nghoang v88-r1 (dts + `libactuator_rumba_sa*.so` copied out of its system image, kept local, never in git):
- Downstream dts: `qcom,actuator@48` on CCI master 1, no own supply or GPIO; the EEPROM "bbryimx135" uses the
  same address. The sensor node lists only GPIO 15/23/27 and L3/LVS3.
- Actuator params: module "peacock" (the OIS controller), actuator "rumba_sa", 8-bit address 0x48 (7-bit
  0x24), 16-bit register addresses, 1-byte data, 10-bit position, position register 0x0062.
- Init: 0x0061=0x02, 0x02cc=0x02, 0x02d0=0x00, 0x02c0=0x40, 0x02c1=0x00, 0x0060=0x01 (no delays).
- Tuning: AF codes 120 (far) to 619 (macro); table 120, 240, 315, 375, 405, 420, 430, 455, 465, 619.

Probe (tool `i2c16`, 16-bit register read over I2C_RDWR, source outside git): during a stream the imx135
answers (0x10 reg 0x0016 = 01 35), but 0x24 does not answer (CCI "master 1 queue 0 timeout" = NAK). So the
actuator / OIS controller has no power with GPIO 27 + L3 + LVS3 only. BB10 powers the camera as GPIO 26 high,
then GPIO 27 high (FINDINGS.md). GPIO 26 is most likely the AF/OIS supply enable. Hard rule: GPIO 26 is never
touched without the user's word. Blocked here until the user decides.

## Autofocus step 2: GPIO 26 in BB10 order (boot 46, 2026-12-13 23:05-23:15, user's yes)

- imx135.c: new `allow_af` parameter (default 0). With it, GPIO 26 goes high 1 ms before GPIO 27 at power-on
  and low after GPIO 27 at power-off (BB10 order). rear.dts: `passport,af-en-gpios = <tlmm 26>`. Until the
  camdt blob with that property is on the card, the driver takes GPIO 26 ("fd510000.pinctrl" line 26)
  through a gpiod lookup table. camdt nodes cannot change at runtime (no unload), so the dts part needs a
  new card image.
- Tested by unbind + rmmod + insmod of the new imx135.ko (other modules byte-identical). Probe log "AF/OIS
  supply GPIO in use"; during a stream GPIO 23/26/27 are all high; the sensor streams normally.
- Result: 0x24 still does not answer (NAK), while 0x10 answers before and after. So GPIO 26 alone does not
  wake the actuator / peacock OIS controller. Candidates: a PMIC rail that BB10's sensor library enables
  (for example a 2.8 V VCM LDO), a reset line, or a firmware load into peacock first.
- CCI trap: a full bus scan (many NAKs in a row) leaves CCI master 1 stuck until the stream restarts. Only
  single reads.
- During the tests the user opened YouTube: CPU 96 C, adb dropped briefly; Android stayed up.
- Next: decode the BB10 IMX135 / peacock library power sequence (copied BB10 sensor libraries, local) for
  extra rails or reset lines before any more power changes.

## Boot 47: video, audio and AF-power changes on the card (2026-12-13 23:40 - 2026-12-14 00:05)

- Vendor image vendor-v47.img = card image 346393002 plus (made by loop mount + `cat >`, so inodes,
  owners and labels stay; e2fsck clean):
  - lib/libminigbm_gralloc_gd.so: videofix 0014 source build (933694ac...), same_process_hal_file
  - lib/hw/audio.primary.passport.so: speaker boost HAL (64e436f6...), vendor_file
  - lib/modules/imx135.ko: allow_af / GPIO 26 (b4cc853b...), vendor_file
  - etc/media_codecs.xml (new): slow-cpu variant, vendor_configs_file, 0644 root
  - bin/passport-camera.sh: `i imx135 "allow_power=1 allow_af=1"` (label, mode, owner copied from the old one
    after `sed -i` lost them)
- /data/local/tmp/snd/sound-boot.sh (userdata, backup .b47): sets lo_gain 0x24 and dvol_db 0 before `card`.
- Card written with the user's yes, from BB10: 346393002 -> 143995703, VENDOR OK.
- Boot 47: launch 23:49:42 (battery 34 C, radio OFF), adb 23:51:13. The live log stops at uptime 88 s
  (23:52:40); no error before it (camera loader and sound had not started yet). After that: no Wi-Fi, no
  BB10 over USB, and the Mac sees no Passport USB device, for at least 12 minutes. User asleep, phone not
  touched. Not known: Wi-Fi drop (seen at about 80 s in boots 29/30) or a reset/hang.
- Next, with the user: look at the screen; if in BB10, read android-logs/boot-N on the card FAT (kmsg,
  logcat) for what happened after 88 s. Rollback for vendor: write vendor-cam2.img (346393002) back.

## Boot 47 result (2026-12-14)

- Android ran all night (uptime 8 h 09 min). No crash.
- All card fixes are live: minigbm 933694ac, audio HAL 64e436f6, imx135.ko b4cc853b with allow_af=Y ("AF/OIS supply GPIO in use" at 112 s), media_codecs.xml slow-cpu, lo_gain 0x24, dvol_db 0.
- The adb loss at 88 s was Wi-Fi, not a hang. The bootstrap Wi-Fi (passport-wifi) was stopped at 107 s and the framework took over.
  The framework did not join: the home Wi-Fi 5 GHz signal was -84 dBm and it filters networks below its entry threshold
  ("Networks filtered out due to low signal strength"). The user toggled Wi-Fi in the morning; it joined at -78 dBm.
- Possible fix: a vendor overlay with lower Wi-Fi entry/exit RSSI thresholds, or keep the phone nearer the router.
  The kernel also logs "brcmf: Firmware rejected country setting" (check the regulatory domain later).

## Wi-Fi overlay fix and a silent reset (2026-12-14, morning)

- Idle heat: the high SurfaceFlinger/SystemUI load at idle was the quick-settings Internet panel left open.
  With it closed the CPU is idle at 53-55 C. No fix needed.
- PassportWifiOverlay was never applied (overlay state STATE_NO_IDMAP). Two faults:
  1. no android:targetName="WifiCustomization" (idmap2: "no resources were overlaid"; with --ignore-overlayable it maps);
  2. after adding it, a hand-built APK without <application> is rejected by PackageManager.
- New overlay (parts/07-connectivity-power/rro/PassportWifiOverlay): targetName, <application hasCode=false>, and
  RSSI thresholds 8 dB lower (5 GHz entry -85, bad -88; 2.4 GHz entry -88, bad -91). Strict idmap2 create maps all 9.
  Built with aapt2 + apksigner (AOSP test key) in passport-android-build; sha256 81146c67...
- Live test by bind mount + zygote restart: the second restart came up (boot_completed, launcher), then the phone
  reset silently about 22 s later and came back to BB10. No panic, no watchdog or alive-loop line in kmsg.
  It is the open silent-reset issue. Two zygote restarts in 15 min may be a trigger; avoid that in tests.
- vendor-v48.img = vendor-v47.img + this overlay (label vendor_overlay_file kept, e2fsck clean),
  cksum 2009655301 536870912. Script android-card/update-vendor-v48.sh (OLD = v47). Not written yet.

## Boot 48 (2026-12-14 08:38)

- vendor-v48.img written (143995703 -> 2009655301, VENDOR OK). Battery 33 C, radio OFF. adb at 08:39:59.
- PassportWifiOverlay: STATE_ENABLED. Lookups give 5 GHz entry -85, bad -88; 2.4 GHz entry -88.
- After the hand-over the framework joined home Wi-Fi 5 GHz at -84 dBm (boot 47 filtered it out at -84).
- imx135 with allow_af=Y, lo_gain 0x24: all as boot 47.

## Autofocus step 3: BB10 power-on order and OIS firmware (2026-12-14, Mac only)

Decoded from the user's BB10 sensor library libSony_IMX135_13M_Bayer_302.so (local, not in git), Ghidra:
- Sensor writes use 8-bit address 0x20 (= 7-bit 0x10), so the OIS/AF address 0x48 is 7-bit 0x24. The probe
  address was right; the chip really does not answer.
- PrePowerOn: I2CInit, ResetN(0), SetInterface(MIPI), reset delay, wait 1 ms, I2C master = CameraSensorGetI2cMaster(0)
  (the OIS is on the sensor's own CCI master).
- PostPowerOn: SetMClk(16 MHz), MCLK delay, wait 1 ms, ResetN(1), reset delay, wait 3 ms, then ONCE per process
  "checking peacock FW": peacock_ois_FW_update({I2CSetSlaveAddr, I2CSetMethod, I2CReadMultiple, I2CWriteMultiple}).
  The updater gets its own slave-address setter, so it likely talks to a boot-loader address first.
- OIS_Enable: I2CWriteAtomic(0x48, reg16 0x0002, 1 byte, 0/1).
- peacock_ois_FW_update is not in this library, libCameraPlatform_asic_BF.so, libCameraDriver_asic_BF.so,
  a2030.so, cfg-windermere.so or proxy.so (resolved at run time). The autoloader .exe has no plain copy (packed).
- Theory: the peacock MCU holds no valid firmware after a cold power-up (or waits in its boot loader) and answers
  only after the BB10 update/start step. That matches the NAK at 0x24 with GPIO 23/26/27 high.
- Next (needs the phone in BB10, read only over USB ssh): find the library that exports peacock_ois_FW_update
  (grep -l over /usr/lib /lib /base/usr/lib and the camera service binary), copy it local (chmod 600, not in git),
  decode the boot-loader address, the start command and the firmware blob location.
  No I2C writes to the OIS until that is decoded and the user agrees.

## Autofocus step 4: OIS protocol and BB10 power-up (2026-12-14, Mac only)

Read only, local copies, nothing from them in git: nghoang's libmmcamera2_sensor_modules.so (peacock_ois_FW_update
and helpers), and the user's BB10 libCameraPlatform_asic_BF.so, cfg-windermere.so, libSony_IMX135_13M_Bayer_302.so.

OIS MCU "peacock" protocol (nghoang lib, high confidence):
- One address only: 8-bit 0x48 (7-bit 0x24), 16-bit register address, 8-bit data. No boot-loader address and no
  wake-up command: the code expects the MCU to answer as soon as the camera has power.
- First access: write 0x0000=0, wait 20 ms, read 0x0001 (0x01 = idle). FW version: 4 bytes LE at 0x00FC; HW id at 0x00F8.
- Mode: 0x0002 = 0x11 (camera) / 0x12 (camcorder); enable 0x0000 = 1. Calibration 0x0200-0x03FF with a 16-bit sum at 0x03FE.
- Firmware in flash on the MCU; the update runs only if the file is newer (boot block 4 KiB + prog block 24 KiB).
  A NAK at 0x24 makes the update path give up; it never recovers a silent chip.

BB10 rear power-up (high confidence for GPIOs; rails not visible):
1. GPIO 26 high, GPIO 27 high (board power enables, no delay between them).
2. MMPM power request (the rail list lives in the MMPM server config, not in these libraries).
3. CCI init, 400 kHz, master index 1 for sensor and OIS.
4. GPIO 23 (XCLR) low, wait 1 ms; MCLK 16 MHz; wait 1 ms; GPIO 23 high; wait 3 ms; first OIS access.
- No OIS-only GPIO, delay or enable. GPIO 24 appears unused in the board table (low confidence).
- nghoang powers the 0x48 node with GPIO 15/23/27 + L3 + LVS3 only (no GPIO 26), MCLK 16 MHz.

Differences in our driver: MCLK 19.2 MHz (msm8974 RCG without M/N), and our earlier probe ran during streaming.
Most likely cause left: a rail (for example a 2.8 V VCM/OIS LDO) that BB10's MMPM enables and our dts does not.

Prepared (not run; camera tests only with the user present):
- imx135.c `af_probe` (0644, default 0): after each power-on, read 0x24 reg 0x0001 and 0x00FC at 3 ms and at 100 ms.
  No writes. Built clean (imx135.ko sha256 3ca14d49...; all other modules byte-identical).
- Test: unbind 4-0010, rmmod, insmod with allow_power=1 allow_af=1 af_probe=1, read dmesg.
- Next in BB10 (read only, USB ssh): find the library that exports peacock_ois_FW_update and any MMPM config file
  for the camera rails.

## Autofocus step 5: read-only OIS probe at power-up (2026-12-15, boot 76)

- imx135.ko with `af_probe=1` (sha256 3ca14d49...), loaded with allow_power=1 allow_af=1 after camera services stop,
  unbind 4-0010 and rmmod. Power-up as BB10: GPIO 26 and 27 high, L3 1.05 V and LVS3 on, MCLK, XCLR (GPIO 23).
- Result: 0x24 does not answer at 3 ms or at 100 ms after power-up (CCI "master 1 queue 0 timeout", -110).
  The sensor read that followed (0x10 reg 0x0016) also timed out, so a NAK at 0x24 leaves CCI master 1 stuck
  until the next power cycle. af_probe must run after the sensor ID check, or reset the CCI master after a NAK.
- Restored: the vendor imx135.ko reloaded, "IMX135 found", camera provider running.
- Our power-up now matches nghoang's (GPIO 15 MCLK, 23, 27, L3, LVS3) plus GPIO 26. Left as causes: the 16 MHz
  vs 19.2 MHz MCLK, a rail outside this list that BB10 MMPM turns on, or an MCU that needs a start step from BB10.
- Next: in BB10 (read only, USB ssh), find the MMPM camera rail config and the library that exports
  peacock_ois_FW_update.

## Autofocus step 6: BB10 rear camera rails (2026-12-15, BB10 read only)

- BB10's MMPM (`libmmpm2_asic_8974.so`) powers the camera through the PMIC NPA client `/pmic/client/camera_back`.
  Its rail list is in the board config `dalconfig-windermere.so` (local copy only, not in git):
  `pm_pam_camera_back_rails_info` = 2 rails, `pm_pam_camera_back_a_ldo3` and `pm_pam_camera_back_a_vs3`.
- RPM requests in the "on" state: L3 swen=1, 1 050 000 uV, 200 mA (head-room 200); LVS3 swen=1, 1.8 V, 250 mA.
  This is the same as our rear.dts (cam_vdig L3 1.05 V, cam_vio LVS3). The other camera supplies come from
  GPIO 26/27 (board LDO enables), which we also drive.
- So the rails are not why 0x24 is silent. Causes left: MCLK (BB10 16 MHz, ours 19.2 MHz), a start step from
  BB10's camera service, or an OIS/AF part that is not at 0x24 on this module. `peacock` (the nghoang OIS name)
  does not occur anywhere in BB10.
- Next: decode the OIS/AF calls in BB10's `libCameraPlatform_asic_AF.so` (local copy) for the address and the
  first access; then a test with MCLK as close to 16 MHz as the RCG allows.

## Autofocus step 7: BB10 drives 0x24 the same way; the CCI bus hangs, it is not a NACK (2026-12-15)

- BB10 `libSony_IMX135_13M_Bayer_302.so` (local copy only): the focus/OIS chip is 8-bit 0x48 (7-bit 0x24) on every
  module. After the full sensor set-up (`SonyIMX135_InitializeRegisters`) BB10 writes 0x48: 0x0061=2, 0x02d0=0,
  0x0060=1; focus position = 16-bit write to 0x0062 (`AF_Move_Focus_DAC`). On module supplier 0 (OIS module) it also
  writes an OIS mode first (0x0002=0x11 on revision >= 7). BB10 never reads 0x48. Two module makers exist (LGIT, SEMCO).
- Our "no answer" is not a NACK: `i2c-qcom-cci` reports a NACK as -ENXIO, but we got "master 1 queue 0 timeout"
  (-ETIMEDOUT) and the sensor read after it timed out too. Something holds the bus, most likely the OIS MCU
  stretching SCL.
- Mainline CCI v1.5 (msm8974) runs with `scl_stretch_en = 0`. BlackBerry's msm8974 camera tree (BBAndroids,
  msm8974-common.dtsi) sets `qcom,hw-scl-stretch-en = <1>` and fast-mode timings on master0 and master1. BB10 also
  runs CCI at 400 kHz; our camdt uses 100 kHz.
- Built: `kernel/0001-i2c-qcom-cci-stretch-param.patch`, a `stretch` module parameter (default 0, no change).
- Test, boot 77: the camera stack was reloaded with stretch=1 and af_probe=1 right after boot completed. The phone
  reset to BB10 about one minute later. The card log stops at 123 s (before the test), so the cause is not proven;
  the timing points at the test (CCI module reload while CAMSS is bound, or the probe).
- Boot 78 then failed before Android init (no card entry; hand-off seen). The USB cable was faulty at the same time
  (the Mac did not see the phone until the cable was changed). Cause not known.
- Next: retest with the live kernel log over Wi-Fi kept on, and load `i2c-qcom-cci stretch=1` at boot instead of
  reloading it (no rmmod of the CCI driver while CAMSS holds it).

## Autofocus step 8: the AF/OIS chip answers with SCL clock stretching (2026-12-15, boot 79)

Done in small steps with the live kernel log on; the phone stayed up through all of them:
1. Camera services stopped, imx135 unbound and unloaded.
2. `rmmod i2c_qcom_cci` (refcount 0): adapters i2c-3/i2c-4 went away.
3. `insmod i2c-qcom-cci.ko stretch=1` (patch `kernel/0001-i2c-qcom-cci-stretch-param.patch`): adapters back.
4. Normal imx135.ko: "IMX135 found". Stretching does not disturb the sensor.
5. imx135.ko with af_probe=1 (read only):
   - at 3 ms after XCLR high: CCI timeout (the MCU is still starting), but the bus recovers now;
   - **at 100 ms: 0x24 answers, state 0x01 (idle), firmware 4846**; then "IMX135 found".
6. Normal imx135.ko again, camera provider running.

So the chip was never absent: mainline CCI had clock stretching off (BlackBerry turns it on), and the MCU needs
more than 3 ms after power-up. The boot 77 reset is still not explained; this time the same reload worked.

Next:
- Load `i2c-qcom-cci stretch=1` by default (vendor rc), and wait about 100 ms (or poll 0x0001) before the first
  0x24 access.
- Focus control: V4L2_CID_FOCUS_ABSOLUTE in imx135.c, writing 0x48 0x0062 (16-bit, big-endian DAC 0-1023) after
  BB10's start writes 0x0061=2, 0x02d0=0, 0x0060=1. These are writes to the OIS MCU: they need the user's yes.

## Autofocus step 9: first focus writes (2026-12-15, boot 79, user's yes)

- With the camera app open (sensor powered), toybox `i2cset` on i2c-4 (CCI master 1, stretch=1), BB10's start
  writes to 0x24: 0x0061=2, 0x02d0=0, 0x0060=1. All three were ACKed; no CCI error.
- Lens moves to 0x0062 (DAC 0, 300, 600, 1023 as 16-bit big-endian) were ACKed too. Preview screenshots (local
  only): a scene at DAC 300 and 600 (centre sharpness 1.48 and 1.25), black frames at 0 and 1023. A second sweep
  gave black frames after the first one, then the camera provider got SIGPIPE (signal 13) and init restarted it.
- Not proven: whether the lens moved, and why frames went black. Direct writes from user space bypass the
  driver and may collide with the HAL's own sensor writes on the same CCI master; that may also explain the stall.
- Next: focus through the driver (V4L2_CID_FOCUS_ABSOLUTE in imx135.c, same mutex as the sensor writes, start writes
  after power-on + 100 ms), then a sweep with frames from the HAL, and the user watching the preview.

## Autofocus step 10: focus control in imx135.c; GPU lockup and RPM timeouts in the test (2026-12-15, boot 79)

- `kernel/src/imx135/imx135.c`: new `af_ctl` (0444, default 0, needs allow_af). After power-on it polls the MCU
  (0x0001 == 0x01, 20 ms steps, up to 200 ms), sends BB10's start writes and the current lens position.
  V4L2_CID_FOCUS_ABSOLUTE 0-1023 (default 300) writes 0x0062 big-endian under the control lock, only while powered.
  Test hook `af_pos` (0644) sets the control from the shell. Built clean (W=1), sha256 1c3c56d8...
- On the phone (CCI stretch=1): the camera opened, `af_pos` read "300 ready" (MCU ready, start writes OK).
- First move (300 -> 0): the preview froze (user). Kernel: "hangcheck detected gpu lockup rb 0" from 768 s, every
  second, no recovery; from 786 s "qcom_icc_rpm_smd_send ... error -110" every 5 s (the RPM no longer answers
  interconnect votes). Camera app: fatal error dialog. The phone was restarted to BB10 on purpose.
- Two suspects, not separated yet: (a) the lens move (current step of the VCM from 300 to 0 at once), (b) the GPU
  bus-vote kernel (gpu-pm/04, new since boot 75), whose icc votes go to the same RPM; camera + GPU load together
  was not tested on it before. The direct-write sweep earlier in boot 79 stalled the preview with no GPU lockup.
- Next: (1) camera preview for 2 min on this kernel with no lens moves; (2) if clean, lens moves in small steps
  (300 -> 320 -> 340) with the user watching; (3) if (1) locks up, the same on zImage.pre-bw.
