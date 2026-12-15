# Part 13: rear camera, kernel side — plan

Date: 2026-12-12. Offline work only: no adb, no ssh, nothing on the phone.
Nothing in this file has run on the phone. A clean build says nothing about the phone.

## 1. Summary

- The running kernel (zImage-5, `7.3.8-passport-m3-ge82b94abbad0`, build-m3) has no camera support:
  `MEDIA_SUPPORT` is off, `I2C_QCOM_CCI` is off, no CAMSS, no IMX135 driver.
- No new zImage and no new dtb are needed. The full camera stack is built as **16 external modules**
  for the running kernel (vermagic and symbol CRCs from build-m3).
- The camera device-tree nodes are added **at run time** by two small modules (same method as
  `passport-slimdt.ko`), because the kernel has no `CONFIG_OF_OVERLAY`:
  - `passport-camdt-core.ko`: enables the stock CCI node, adds CAMSS. Drives no GPIO, no rail.
  - `passport-camdt-rear.ko`: adds pm8941 L3/LVS3, the MCLK0 pin states, the IMX135 node and
    the CAMSS port. Drives nothing.
- `imx135.ko` is new (no IMX135 driver exists in mainline). It powers the sensor **only** with
  `allow_power=1`. Without it, probe touches nothing and fails with `-EPERM`.
- Build: W=1, 0 compiler warnings, 0 modpost warnings. DT: the fragment merged into the
  decompiled running dtb gives 0 new dtc warnings, and every phandle resolves.

## 2. Findings

### 2.1 Kernel (build-m3 config, source `/work/linux` = snapshot `/work/linux-camk`)

| Item | State | Effect |
|---|---|---|
| `MEDIA_SUPPORT`, V4L2, videobuf2 | off | built as modules (mc, videodev, v4l2-async/fwnode/cci, vb2-*) |
| `I2C_QCOM_CCI` | off; driver has `qcom,msm8974-cci` (cci_v1_5_data) | built as module, unchanged |
| CCI node | in the running dtb at `/soc/cci@fda0c000`, status `disabled`, pins gpio19-22 | enabled by camdt-core |
| CAMSS | no msm8974 support in 7.3.8; Kconfig needs `IOMMU_DMA` (not on ARM32) | ported (2.3) |
| IMX135 driver | none in mainline (imx111/208/214/219/258... only) | new bring-up driver |
| `OF_OVERLAY` / `OF_DYNAMIC` | off / off | runtime node injection by module |
| `I2C_CHARDEV`, `GPIO_CDEV`, `DYNAMIC_DEBUG` | on | `/dev/i2c-N` for the CCI buses; debug prints |
| CMA | `CMA_SIZE_MBYTES=64` | binned RAW10 buffer ~4.1 MB; full 13 MP ~16.4 MB each: full size needs more CMA (boot arg `cma=`, later) |
| MCLK RCGs (`mmcc-msm8974.c`) | no `.mnd_width`; table still lists 6/8/16/24/32 MHz entries that need M/N | **only 4.8, 9.6, 19.2 MHz are real.** 24 MHz comes out as 120 MHz (amami 0090). The driver accepts only 19.2 MHz |
| `/work/linux` vs running build | no source file newer than zImage-5 | the snapshot equals the running kernel's source |

### 2.2 Wiring, checked against BlackBerry's `msm8974-camera-sensor-oslo.dtsi`

| | Rear IMX135 | Front A2030 (not in this task) |
|---|---|---|
| CCI master | **1** (`i2c-bus@1`) | 0 |
| I2C address (7-bit) | 0x10 (downstream 0x20); ID reg 0x0016 = 0x0135 | 0x36 (0x6c); reg 0x3000 = 0x1501 |
| CSIPHY / CSID | 0 / 0 | 1 / 1 |
| Lanes | lane-mask 0x1F, assign 0x4320: **4 data lanes on PHY lanes 0,2,3,4, clock on PHY lane 1** | lane-mask 0x03 = PHY lane 0 + clock: **1 data lane** (harvest said 2: probably wrong) |
| MCLK | GPIO 15 = `cam_mclk0` = `CAMSS_MCLK0_CLK`; downstream asks 16 MHz (not available, see 2.1) | GPIO 17 = `cam_mclk2` = `CAMSS_MCLK2_CLK` (not MCLK1) |
| Reset | GPIO 23 (`CAM_RESET1`), active low | GPIO 14 |
| LDO enable | GPIO 27 (`CAM_LDO_EN`), **shared by both sensors** | GPIO 27 |
| Rails | `cam_vdig` = pm8941 **L3 1.05 V**, `cam_vio` = pm8941 **LVS3** | `cam_vio` = LVS3 |
| Power-up (downstream) | reset low, LDO_EN low, 1 ms, LDO_EN high, 1 ms, L3, 1 ms, LVS3, 1 ms, MCLK, 1 ms, reset high, 5 ms | similar |
| Extra parts | EEPROM "bbryimx135" and actuator, both 8-bit 0x48 (7-bit 0x24) on CCI master 1; flash = PM8941 flash0/1 + torch | EEPROM "bbrya2030" 0x6c |

- The harvest summary (CCI1 0x10, 4 lanes, GPIO 15/23/27, L3 1.05 V + LVS3) is correct.
- The older guesses in `camss/camss-passport.dtsi` (IMX135 on CCI master 0, A2030 on MCLK1) are wrong.
- GPIO 26 (BB10 raises it before 27) is not in the oslo dts. Its role is unknown (AF/OIS supply?). Nothing here uses it.
- None of GPIO 14-17, 23-27 is used by any node of the running dtb.
- L3 is set to 1.05 V board-wide in `msm8974-common.dtsi`: the camera is its user.

### 2.3 CAMSS port: why amami's, not ours

`camss/camss-msm8974.patch` (earlier agent) and postmarketos-amami `0085/0086` use the same
register map and IRQs (0xfda0ac00..., SPI 78-80, 51-55, 57-58). They differ in method: ours adds a
CSID "v2.0" path (CORE_CTRL bits from memory), VBIF table, ocmemnoc clock, VFE0 only. Amami uses
the stock CSID 4.1 / VFE 4.1 code with 2 VFEs, and it **streamed on a real msm8974** (TPG at
20 fps, IMX200 photos). So the modules use a port of amami 0085 + 0097 (`qcom,hs-settle-ns`) +
0099 (16-bit CSID/VFE clock sizing) + 0115 (contiguous buffers without an IOMMU) + 0116 (RDI
write masters line-based, msm8974 only). Port: `kernel/src/patch-camss.py` (every edit must match
once). One change: no `DMA_ATTR_NO_KERNEL_MAPPING`, because amami needs their core fix 0118 for it
and a module cannot carry that; buffers keep a kernel mapping (vmalloc limits full-size frames).
Our old patch stays in `camss/` as reference; it is not used.

### 2.4 IMX135 driver (`kernel/src/imx135/imx135.c`)

- Power sequence from oslo (above), chip ID check, SMIA-standard streaming registers, controls
  LINK_FREQ, PIXEL_RATE, HBLANK (read-only), VBLANK, EXPOSURE (lines), ANALOGUE_GAIN (Sony code
  0-224), TEST_PATTERN (0x0600: off, solid, bars, fade bars, PN9), orientation from DT.
- Modes: 4208x3120 and 2104x1560 (2x2 binned), RAW10 (`SRGGB10_1X10`).
- PLL for INCK 19.2 MHz: pre-div 2, mult 75 = 720 MHz VCO = 720 Mbit/s per lane = link 360 MHz.
- **UNVERIFIED:** Bayer order, PLL/pixel-rate model, line length 4572, exposure offset, lane-count
  register (not written; the sensor default is assumed to be 4 lanes), INCK register 0x011E.
- **Missing:** Sony's manufacturer init ("global") registers. Amami's IMX200 showed that without
  them the test pattern streams but the real image may be black or wrong. No GPL source with IMX135
  tables is on this Mac (NVIDIA Tegra flounder `imx135.c`, antmicro `imx135_v4l2.c`). Getting
  one needs the user's yes to download.

## 3. Built files

Built 2026-12-12 in `passport-kbuild:trixie` by `kernel/prep.sh` then `kernel/build.sh`.
Output: `~/passport-root/camera-k/out/` (not in git). Full SHA-256 list:
`kernel/SHA256SUMS.built` (copy of `out/SHA256SUMS`).
vermagic of all: `7.3.8-passport-m3-ge82b94abbad0 SMP preempt mod_unload modversions ARMv7 p2v8`.

| File | SHA-256 (first 16) | Depends on |
|---|---|---|
| `mc.ko` | `c40ac636bc218096` | - |
| `videodev.ko` | `10a9883eea2cd588` | mc |
| `v4l2-dv-timings.ko` | `e140990f44af9791` | - (not needed; built by the same Makefile) |
| `v4l2-async.ko` | `c56bc542d745460a` | videodev, mc |
| `v4l2-fwnode.ko` | `59f40f540551970c` | v4l2-async, videodev |
| `v4l2-cci.ko` | `420ab433feb233b1` | - |
| `videobuf2-common.ko` | `22b1bb30a00ddf6d` | mc |
| `videobuf2-memops.ko` | `0a15988846a0d937` | videobuf2-common |
| `videobuf2-v4l2.ko` | `a5780f71178f2018` | videobuf2-common, mc, videodev |
| `videobuf2-dma-contig.ko` | `4dd840f4123dd218` | videobuf2-memops, -common |
| `videobuf2-dma-sg.ko` | `42f9d2da23a471c1` | videobuf2-memops, -common |
| `i2c-qcom-cci.ko` | `74a916602af0b3e1` | - |
| `qcom-camss.ko` | `d7e3c760f8906fa5` | mc, videodev, v4l2-async, v4l2-fwnode, vb2 common/v4l2/dma-contig/dma-sg |
| `imx135.ko` | `d413fcfa67275421` | videodev, v4l2-fwnode, v4l2-cci, mc, v4l2-async |
| `passport-camdt-core.ko` | `d0800b9eded39240` | - |
| `passport-camdt-rear.ko` | `987e1ec01df3479a` | - |
| `dt/core.dtb`, `dt/rear.dtb` | `c77b08cd8223b792`, `189c5e6ca9c108b8` | embedded in the camdt modules |

Checks run: W=1 build of all modules: 0 warnings, 0 errors (`camera-k/logs/build.log`). modpost
against build-m3's `Module.symvers`: no undefined symbols. The config used for the modules differs
from build-m3 only in media/V4L2/CCI options (diff printed by `prep.sh`); vmlinux is not rebuilt.
DT: `core.dts` + `rear.dts` merged into `~/passport-root/cool/a.dts` (sha256 `d1d1fb9f...`) and
compiled with all dtc checks: 0 new warnings (the only filtered class is "cell N is not a phandle
reference", which every numeric phandle gives; a.dts alone has 276 of them).

DT sources: `kernel/src/camdt/core.dts`, `rear.dts`, `live-phandles.h`. The same nodes as a
fragment for a future boot dtb (path references, numeric phandles of a.dts):
`kernel/camera-passport-live.dtsi` (generated; not used now).

The camdt modules refuse to load if a live phandle does not match (`passport,expect`: GIC 0x01,
TLMM 0x1f, MMCC 0x57, L12 0xa1, CCI pin states 0xaa/0xab), if a new phandle (0xc010-0xc031) is in
use, if a parent is missing, or if they were loaded before. The phandle map is that of a.dts
= c50/c51/c51b.dts (cool50/cool51 dtbs). **cool.dts and safe.dts have a different map**: with those
dtbs the modules refuse to load.

## 4. Every GPIO, rail and clock a probe or load would touch

[APPROVAL] = needs the user's yes in the conversation before the step.

| Step | GPIO / pin | Rail | Clock / power domain |
|---|---|---|---|
| insmod media core, vb2, v4l2-* | none | none | none |
| insmod passport-camdt-core | none (only DT nodes) | none | none |
| insmod i2c-qcom-cci (probe) | gpio19/20/21/22 muxed to `cci_i2c0/1` (default state); `gpio` function with pull-down in sleep state | none | camss_top_ahb, cci_ahb, cci (19.2 MHz) while active |
| insmod qcom-camss (probe) | none | camss `vdda` = L12 (already always-on) | at stream only: CSI/PHY/VFE clocks, `CAMSS_VFE_GDSC` |
| insmod passport-camdt-rear | none | registers L3, LVS3 (no RPM message until enable) | none |
| insmod imx135 (no option) | none (probe fails `-EPERM`) | none | none |
| [APPROVAL] insmod imx135 `allow_power=1` | **GPIO 27 out** (CAM_LDO_EN, low then high; shared with front camera), **GPIO 23 out** (reset, low then high), GPIO 15 muxed to `cam_mclk0` (off state: `gpio` + pull-down) | **L3 on at 1.05 V**, **LVS3 on** (RPM requests) | MCLK0 = 19.2 MHz (refused if it reads back as anything else) |
| stream (STREAMON) | as above | as above | CSIPHY0 timer, CSID0, ISPIF, VFE0, GDSC |

GPIO 26: never touched by these files. GPIO 27 is never driven by anything automatic: the only
code that requests it is imx135.ko with `allow_power=1`. The modules have OF modaliases; keep
them out of `/vendor/lib/modules` and any `modules.load` so nothing loads them at boot.

## 5. On-phone steps (for later; each needs the user to ask for phone work)

Files go to `/data/local/tmp/cam/` (adb push, by hand). Load order matters. A wrong register
base or clock can hang the AHB bus, which resets the phone back to BB10: say so to the user before
step A2.

- **A0. Copy** the 16 `.ko` files; check SHA-256 on the phone against `SHA256SUMS.built`.
  Check the running dtb is the cool50/cool51 family (camdt refuses otherwise).
- **A1. Core, no sensor.** `insmod` in order: mc, videodev, v4l2-async, v4l2-fwnode, v4l2-cci,
  videobuf2-common, -memops, -v4l2, -dma-contig, -dma-sg, passport-camdt-core, i2c-qcom-cci.
  Expect two adapters "Qualcomm-CCI" (`ls /sys/bus/i2c/devices`, `/dev/i2c-N`).
  [APPROVAL] for the bus test only: a read at 0x10 on the master-1 adapter (toybox
  `i2ctransfer`/`i2cget`, if present) should fail fast with NACK (sensor unpowered). A fast NACK
  proves CCI clocks, pins and IRQ 50. A timeout means a CCI problem: stop.
- **A2. CAMSS probe.** [APPROVAL: first access to CAMSS registers] `insmod qcom-camss.ko`.
  Expect `/dev/media0`, `/dev/v4l-subdev*` (msm_csiphy0-2, msm_csid0-3, msm_ispif0-3,
  msm_vfe0/1_*). Then CSID test pattern -> ISPIF -> VFE0 RDI0 at 640x480 RAW10 (needs
  media-ctl/v4l2-ctl/yavta or our own tool: not on Android, see 7).
- **B0. Prepare rear.** `rmmod qcom-camss i2c-qcom-cci` (the CAMSS port and the sensor node must
  exist before they probe), `insmod passport-camdt-rear.ko`, `insmod i2c-qcom-cci.ko`,
  `insmod qcom-camss.ko`, `insmod imx135.ko` (no option: must print "not powering").
- **B1. Rear power, chip ID.** [APPROVAL: drives GPIO 27 and 23, enables L3 1.05 V and LVS3,
  runs MCLK0 19.2 MHz] `rmmod imx135; insmod imx135.ko allow_power=1`. Expect "IMX135 found
  (model id 0x0135)". Any other ID or an I2C error: the sensor powers off; stop and report.
  Read GPIO/rail state after (`/sys/kernel/debug/gpio`, `/sys/kernel/debug/regulator/...`).
- **B2. Stream the sensor test pattern.** [APPROVAL] Links msm_csiphy0 -> msm_csid0 ->
  msm_ispif0 -> msm_vfe0_rdi0, 2104x1560 `SRGGB10_1X10` on every pad, sensor `test_pattern=2`,
  capture 3 frames (`pRAA`). Check the bars. If no frames: try `qcom,hs-settle-ns` (amami needed
  30 ns, then settle 2) in `rear.dts`; that needs a rebuild of camdt-rear and a new boot.
- **B3. Real image.** Needs the IMX135 manufacturer init table (see 7). Stop here until then.
- **Undo:** the camdt modules cannot be removed (no exit). Everything is gone after the next
  start of Android. The user decides when to restart; never restart for this.

## 6. What bb2droid's `v4l2.c` (camera HAL) needs for CAMSS

Read in `~/passport-root/ref-bb2droid/devices/classic/android/device/camera/v4l2.c`:

1. **Node discovery:** it scans `/dev/video*` and matches `QUERYCAP.card` "q20-rear". CAMSS video
   nodes all report "Qualcomm Camera Subsystem". Find the node through `/dev/media0`
   (`MEDIA_IOC_G_TOPOLOGY`, entity "msm_vfe0_video0" = RDI0) instead.
2. **Multi-planar:** CAMSS queues are `V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE`. `ENUM_FMT`, `G/S_FMT`
   (`fmt.pix_mp`), `REQBUFS`, `QUERYBUF`, `QBUF`/`DQBUF` need `planes[1]` and `length = 1`; the mmap
   offset is `planes[0].m.mem_offset`; the stride is `plane_fmt[0].bytesperline` (msm8974 RDI:
   aligned to 16 bytes by the ported 0116). `STREAMON/OFF` with the MPLANE type.
3. **Media links and formats:** before `S_FMT` on the video node, enable the links
   sensor -> msm_csiphy0 -> msm_csid0 -> msm_ispif0 -> msm_vfe0_rdi0 (`MEDIA_IOC_SETUP_LINK`) and set
   the same `SRGGB10_1X10` size on each pad (`VIDIOC_SUBDEV_S_FMT`). The sensor itself is linked by
   camss at probe (async).
4. **Modes:** from the sensor subdev (`VIDIOC_SUBDEV_ENUM_FRAME_SIZE`), not from the video node
   (CAMSS gives a continuous range there). Frame interval = pixel rate / ((width + HBLANK) x
   (height + VBLANK)), from the subdev controls.
5. **Controls on the sensor subdev** (`/dev/v4l-subdevN`), not on the video node: `V4L2_CID_EXPOSURE`
   in lines (convert from µs with line time = (width + HBLANK) / PIXEL_RATE), `V4L2_CID_ANALOGUE_GAIN`
   (Sony code, gain = 256 / (256 - code)) instead of `V4L2_CID_GAIN`, `V4L2_CID_VBLANK` for the
   frame rate, `V4L2_CID_TEST_PATTERN`. No `FOCUS_ABSOLUTE` until an actuator driver exists.
6. **Format:** RDI gives `V4L2_PIX_FMT_SRGGB10P` (`pRAA`), already in its table (`Q20_RAW10_MIPI`).
   Bayer order is UNVERIFIED for IMX135.
7. **Buffers:** CMA, physically contiguous; use 3 buffers at 2104x1560 (~4.1 MB each). The HAL's
   "fewer buffers on ENOMEM" fallback is useful as is.
8. **Permissions:** `/dev/media0`, `/dev/v4l-subdev*` for cameraserver (ueventd rc + sepolicy).
9. **Fake driver for host tests** (`hosttest/fake_v4l2.c`) must learn mplane and the media ioctls.

## 7. Not verified, open questions, follow-ups

- Not run on the phone: module load, CCI, CAMSS register access, the runtime DT method for these
  nodes (passport-slimdt uses it for SLIMbus), the RPM regulator second instance, the sensor driver.
- Not verified: Bayer order, PLL/pixel-rate model, IMX135 lane-count default, D-PHY settle.
- Needs the user's yes (download): a GPL IMX135 register table (NVIDIA Tegra flounder or antmicro
  linux-tk1). Without it, only the test pattern is expected.
- Userspace tools: Android has no media-ctl, v4l2-ctl or yavta. Options: static v4l-utils (source
  download: user's yes) or a small C tool written here (no download).
- GPIO 26: role unknown (BB10 raises it with 27). Decode BB10 before it is used.
- Later: front A2030 (CCI0 0x36, 1 lane per lane-mask, MCLK2 on GPIO 17, reset GPIO 14, GPIO 27
  shared), actuator/EEPROM at 0x24 on CCI1, OIS ("peacock", BB10 only), PM8941 flash/torch driver,
  CMA size for 13 MP, `DMA_ATTR_NO_KERNEL_MAPPING` (needs amami 0118 in a new zImage).

## 8. First run on the phone (boot 35, 2026-12-12 13:45-13:48, user's yes for A2 and B1)
- A0: 16 modules pushed to /data/local/tmp/cam, all SHA-256 match.
- A1: core + camdt-core + i2c-qcom-cci: CCI node "okay", adapters i2c-3 and i2c-4 "Qualcomm-CCI". No GPIO, no rail.
- A2: qcom-camss probes, no hang: csiphy0-2, csid0-3, ispif0-3, vfe0/1 rdi0-2, /dev/media0, 6 video nodes.
- B0: camdt-rear adds the nodes; 4-0010 (imx135) is created but never probes: fw_devlink waits for the run-time
  pin-state node cam-mclk0-off-state as if it were a device ("wait for supplier"). Fix: src/camfix/passport-camfix.c
  marks the two MCLK0 state nodes not-a-device (fw_devlink_purge_absent_suppliers), then
  `echo 4-0010 > /sys/bus/i2c/drivers_probe`. The probe then refuses as designed (-EPERM, no allow_power).
  Better later: do the same inside camdt-rear right after it adds the pinctrl state nodes.
- B1: `insmod imx135.ko allow_power=1`: **"IMX135 found (model id 0x0135)"**. Sensor then runtime-suspended (powered
  off). GPIO 27/23, L3/LVS3, MCLK0 19.2 MHz all worked. GPIO 26 untouched. Phone stayed up, no reset.
- Next: B2 (test pattern stream) needs a small V4L2/media capture tool (no media-ctl on Android): write it here.

## 9. B2 (test pattern stream), boot 35, 13:50-14:05: blocked at ISPIF reset
- tools/camtest.c (own tool, no download): media links csiphy0>csid0>ispif0>vfe0_rdi0 OK, 2104x1560 SRGGB10 set on all
  pads OK, sensor test pattern 2 OK, video S_FMT pRAA stride 2640 size 4118400 OK, REQBUFS/QBUF OK.
- STREAMON: -EIO, "ISPIF for VFE0 reset timeout", ISPIF IRQ (GIC 87 = SPI 55) count 0.
- Debug builds of qcom-camss (only on the phone, /data/local/tmp/cam/qcom-camss-dbg*.ko; source edits only in the
  build volume /work/camk-src, not in patch-camss.py):
  1. Status after timeout: VFE0/VFE1 IRQ_STATUS_0 = 0: the reset does not finish in hardware (not a lost IRQ).
  2. Reset-done bit 27 unmasked before reset: no change. Mask registers read back 08000000: ISPIF registers work.
  3. vfe_ahb + vfe_axi added to clock_for_reset: no change.
  Clock rates during the test: csi0 200 MHz, csi1-3 19.2 MHz, vfe0 200 MHz, vfe1 19.2 MHz, vfe_axi 291.75 MHz.
- Not yet tried: camss_vfe_vfe_ocmemnoc_clk (downstream VFE "alt bus" clock, not in the node, off); ISPIF 8x96
  handler/layout (xperia-sirius docs say msm8974 is ispif-v3.0 and belongs on the 8x96 side; amami chose 8x16);
  the downstream msm_ispif.c 8974 reset sequence (not on disk: download needs the user's yes).
- Also learned: reloading qcom-camss needs `echo 4-0010 > /sys/bus/i2c/drivers/imx135/unbind` first, then
  drivers_probe after the insmod; otherwise imx135 probes too early and the CCI read times out (-110).
- Downloaded (user's yes, 2026-12-12): LineageOS android_kernel_lge_hammerhead (lineage-16.0),
  drivers/media/platform/msm/camera_v2/ispif/{msm_ispif.c, msm_ispif.h, msm_ispif_hwreg_v1.h, msm_ispif_hwreg_v2.h},
  GPL-2.0, in ~/passport-root/harvest/dl-ispif (not in git). Finding: for msm8974 its ISPIF init NEVER writes RST_CMD
  and never waits for reset-done; msm_ispif_reset only writes CTRL_0 = BIT(6), clears/masks IRQs, INPUT_SEL = 0,
  INTF_CMD_0/1 = 0xAAAAAAAA (stop immediately), CID masks and crops 0.
- Test 4 (qcom-camss-dbg5.ko): msm8974 does that soft init instead of the strobed reset. Result: the phone stopped
  answering at 13:55:17 during camtest's STREAMON (last line "IMX135 found"); live log lost. So the pipeline went
  past the ISPIF step and something later hung the bus (VFE start, the CSID/ISPIF route, or the AXI write without
  the OCMEM NOC clock). Not repeated. Next: a stepwise test that stops before VFE start, with dmesg flushed to the
  Mac after each step.

## 10. Stepwise stream start (prepared 2026-12-12, not run)
- camss-video.c video_start_streaming starts the blocks in this order: vfe0_rdi0, ispif0, csid0, csiphy0, imx135.
  Debug build qcom-camss-step.ko (build volume only, plus the dbg5 ISPIF soft init) adds module option `stopat=N`:
  start only the first N blocks, log each with pr_emerg "camss-step:", stop them, return -EINTR.
- Mac: ~/passport-root/camera-k/step/step.sh boot (full module load after a fresh Android start), then
  step.sh 1 .. 5, one run each; the kernel log goes to the Mac after each run. If the phone hangs at step N,
  block N (or the data flow at 5) is the cause.

## 11. Stepwise result, boot 36 (2026-12-12, user's yes)
- Load (step.sh boot): all modules OK, "IMX135 found", /dev/media0.
- Step 1 (VFE0 RDI0 start only): OK, ret 0; at stop "VFE sof timeout" and "reg update timeout" (expected: no data).
  Phone stayed up.
- Step 2 (VFE + ISPIF stream on): the phone hung inside STREAMON (adb gone, BB10 not back). So the hang is in
  ispif_set_stream, before CSID, CSIPHY and the sensor start.
- Checked offline: mainline ISPIF register offsets equal the downstream msm_ispif_hwreg_v2.h (used for 8974); the
  clock mux code is the same; the IRQ is edge-triggered in both. So the cause is not a wrong offset.
- Next build (ready): module option ispif_sub=K does only the first K ISPIF stream-on actions
  (1 clock mux at 0xfda00020+8, 2 status read, 3 INPUT_SEL, 4 CID mask, 5 IRQ mask, 6 INTF_CMD), then stops.
  On error the started blocks are now stopped too. Run: step.sh boot, then step.sh i1 .. i5.

## 12. ISPIF sub-steps, boot 37 (2026-12-12 16:19, user's yes)
- i1 (VFE start + ISPIF RDI clock mux write): OK, phone up. The write changes no bit here (CSID 0 into a 0 field).
- i2 (+ validate status: read of ISPIF_VFE_0_RDI_INTF_0_STATUS at 0x2D0): phone hung. So a plain READ of that
  register never completes: the bus slave does not answer, which usually means its clock or power domain is off.
  Earlier reads at 0x208/0x21c (IRQ mask/status, AHB domain) worked. The status register is in the interface
  (CSI/VFE side) domain.
- Downstream 8974 clocks: ISPIF itself enables only ispif_ahb; CSID enables csi_ahb, csi_src, csi, csi_phy,
  csi_pix, csi_rdi; VFE enables vfe and csi_vfe. In downstream the CSID is configured before ISPIF (sensor init),
  in mainline CSID s_stream comes after ISPIF s_stream (power is on from open).
- Next build (ready): ispif_hold_ms holds the pipeline at the i1 point; phone-step.sh "h" reads clk_summary and
  pm_genpd during the hold, to find the clock or domain that is off.

## 13. Clock check, boot 38 (2026-12-12 16:35-16:46, user's yes for the launch)
- "h" (hold at the i1 point, no status read): phone up. During the hold: csi0 (200 MHz), csi0_pix/rdi/phy,
  vfe0, csi_vfe0, vfe_ahb, vfe_axi, top_ahb, ispif_ahb on; camss_vfe GDSC on. OFF: camss_micro_ahb,
  csi1/2/3_ahb, vfe1/csi_vfe1, camss_vfe_vfe_ocmemnoc, mmss_mmssnoc_ahb/bto_ahb. csi1-3 pix/rdi are on at 19.2 MHz
  (the mainline ISPIF list enables them) while their AHB clocks are off.
- Build qcom-camss-xclk.ko: option ispif_xclk (bits: 1 micro_ahb, 2 vfe_ocmemnoc, 4 csi1-3 ahb, 8 vfe1+csi_vfe1,
  16 mmssnoc ahb+bto) turns these on through of_clk_get_from_provider before the ISPIF stream-on, and off at ISPIF
  power-off.
- "xc" (xclk=31, stop BEFORE the status read, 4 s hold): all 9 extra clocks turned on (rates OK). After the hold,
  the stop path ran ("stop msm_vfe0_rdi0", "VFE sof timeout") and then the phone hung (no "reg update timeout"
  line). It reset by itself to BB10 within about 2 min (battery 39 C). Suspect: the VFE stop with vfe1/csi_vfe1
  on, or turning the extra clocks off (mmssnoc ahb/bto). The status read itself was NOT done in this run.
- Lesson: "safe" runs are not safe when they change clocks; treat every camera run as a possible hang, only with
  the user present.
- Next (needs the user present): xc again with smaller masks (1, then 4, then 2) to find which extra clock is
  harmless, then "x" (do the status read) with those clocks on.

## 14. Clock masks, boot 39 (2026-12-12 19:41-19:48, user's yes for the launch)
- Boot fine; adb at 19:43, CPU below 60 C at 19:46. qcom-camss-xclk.ko loaded, IMX135 found.
- phone-step.sh now takes the mask in the mode name: "xcN" (stop before the status read) and "xN" (do the read).
- xc1 (micro_ahb), xc4 (csi1-3 ahb), xc2 (vfe_ocmemnoc), xc8 (vfe1 + csi_vfe1), xc15 (all four): all passed. The
  stop path ran to "VFE reg update timeout" (the normal end with no data); phone alive after each.
- So bit 16 (mmss_mmssnoc_ahb + bto_ahb) caused the boot 38 hang. clk_summary: mmss_mmssnoc_ahb_clk has enable
  count 0 but hardware state Y (the bootloader leaves it on). Our enable + disable drops it to 0 and Linux really
  gates it, so the whole MMSS register bus stops. Rule: never put that clock under a driver's on/off; if a driver
  needs it, it takes it and never releases it (or it is marked critical).
- x15 (four safe clocks on, then the RDI0 status read at 0x2D0): the phone hung. The live log ends early (at the
  first "xclk on" line, the stream loses the last lines), so the exact stop point is not proven, but the run is
  the same as i2 (boot 37) plus clocks. The missing clocks are not the cause of the read hang.
- Phone reset to BB10 by itself.
- Next (Mac first): build an option to skip the status read (ISUB 2 becomes a no-op), then run i3..i6 (csid, cid,
  irq, cmd) to see if the rest of the ISPIF start works without it. Also check the 0x2D0 offset against the
  8974 downstream msm_ispif_hwreg_v1.h (the v1 header may hold 8974's real layout) before more phone runs.

## 15. No-status-read build (2026-12-12, Mac only)
- Offset check: downstream msm_ispif.c uses msm_ispif_hwreg_v2.h unless CONFIG_MSM_ISPIF_V1. v2 has IRQ_MASK_0 at
  0x208 and RDI_INTF_0_STATUS at 0x2D0; v1 has them at 0x100 and 0x28. Our reads at 0x208/0x21c work, so 8974 is
  v2 and 0x2D0 is the right address. Downstream reads the same register with only ispif_ahb from ISPIF (the
  CSID and VFE clocks are already on from sensor init). So the address is not the problem; the cause of the
  hang is still open (a state that downstream sets before this read and we do not).
- Mainline reads the status register in two places: the start check (ispif_validate_intf_status) and the stop
  wait (ispif_wait_for_stop, readl_poll_timeout). Both would hang.
- qcom-camss-nostat.ko: new option ispif_nostat=1 skips both reads (the stop wait becomes a 50 ms sleep). Built
  against 7.3.8-passport-m3-ge82b94abbad0; source copy /work/camss-ispif.c, backup /work/camss-ispif.c.pre-nostat.
- phone-step.sh modes (all with nostat=1 and the four safe clocks, mask 15):
  - nload: swap in the nostat build;
  - n3, n4, n5: VFE + ISPIF up to select csid / select cid / config irq, then stop;
  - n6: the full ISPIF start (frame-boundary command), then the stop path (no status read);
  - s3, s4, s5: full ISPIF and then +csid0, +csiphy0, +imx135 (stream start only, stopped at once).
- Run order at the next launch (user present only): nload, n3, n4, n5, n6, s3, s4, s5. Stop at the first hang.
  If n3..n6 pass, the read is the only bad access, and the real fix is to drop the read for 8974 (or do it
  after CSID start, as downstream does).

## 16. Boot 40 (2026-12-12 20:09, user's yes): no Android, no camera run
- BB10 checks passed (radio OFF, 32 C); launch at 20:09:31, hand-off at 20:10:12. Then no adb on either network
  for 20 min, and no BB10 USB link. The card's ANDROID-BOOT-LOG.txt has no "init: boot 40" line (last: boot 39), so
  the start stopped before Android's first-stage init wrote the card (kernel or hand-off stage). No camera
  module was loaded; this is not a camera result.
- The phone came back on BB10 by itself, but the Mac saw no USB device until the user removed the battery and
  plugged in again (BB10 at 20:34).
- Next: launch again (boot 41) and run the section 15 order.

## 17. No-status-read runs, boot 41 (2026-12-12 20:36-20:47, user's yes for the launch)
- Boot fine: adb at 20:39 on the phone hotspot, CPU 49 C at 20:42. nload: IMX135 needed the second probe (the
  known -110 race).
- All with ispif_nostat=1 and clock mask 15. Every run passed, phone alive after each:
  - n3, n4, n5: VFE + ISPIF up to csid / cid / irq.
  - n6: full ISPIF start "msm_ispif0 ret 0", then the stop path (stop wait skipped). First ISPIF start on this
    phone.
  - s3 (+csid0 ret 0), s4 (+csiphy0 ret 0), s5 (+imx135 ret 0): the whole chain started and stopped cleanly.
- So the RDI0 status read (start check and stop wait) is the only access that hangs. Everything else in the
  mainline ISPIF start is fine on 8974.
- First real capture (stopat 0, camtest 2 1, 15 s limit): streaming with 3 buffers ran for 3.5 s, then "frame 0:
  timeout", "VFE sof timeout". No hang.
- /proc/interrupts after the capture: csiphy0 119678, csid0 8, vfe0 16, ispif 0, cci 54. The PHY sees a storm of
  interrupts while the CSID gets almost none: the sensor signal reaches the PHY, but no packets reach the CSID.
  Likely PHY error interrupts (start-of-transmission or lane errors): lane count, lane map, clock lane, or
  settle count differ from what the sensor sends.
- Next (Mac first):
  - make the fix permanent: no RDI status read on CAMSS_8x74 (patch-camss.py);
  - add a debug dump of the CSIPHY0 interrupt status registers (which error bits) and the CSID0 status;
  - compare lane count, lane map, data-lane order and settle count (camdt rear endpoint, csiphy timer) with
    BB10's sensor settings and downstream 8974 msm_csiphy values.

## 18. Error dump build and lane check (2026-12-12, Mac only)
- Lane map check: rear.dts has CSIPHY0 clock-lanes <1>, data-lanes <0 2 3 4>. The 2ph-1-0 driver puts the clock
  on PHY lane 1 (fixed) and the data on the given positions; CSID lane_assign = 0x4320, lane count 4. This is the
  same as BlackBerry's downstream wiring (lane_assign 0x4320, lane_mask 0x1f). So the map is not the suspect.
- Suspects left: the sensor side. imx135.c has an UNVERIFIED PLL (19.2 / 2 x 75 = 720 Mbps per lane), never
  writes CSI_LANE_MODE 0x0114, and writes no Sony vendor init registers. The BB10 sensor library
  libSony_IMX135_13M_Bayer_302.so has no plain (reg, value) table for 0x0305/0x0307; a deeper search is running.
- patch-camss.py (kernel/src): the two ISPIF fixes are now permanent for CAMSS_8x74: the downstream-style soft
  init instead of the strobed reset, and no PIX/RDI status reads (start check returns 0, stop wait is a 50 ms
  sleep). Applied to a clean 7.3.8 camss copy and compiled: no errors.
- Debug build qcom-camss-dbg2.ko (work tree, sources /work/*.c, backups /work/*.pre-dbg2):
  - phy_dbg=1: logs settle count, timer rate and lane mask at PHY start, the first 6 interrupt snapshots
    (8 status registers), and the OR of all bits with the count at stop;
  - csid_dbg=1: unmasks all CSID interrupts at stream-on, logs the first 8 status values and the OR at stop;
  - csid_tg=N: forces the CSID test generator (pattern N), so frames do not need the sensor.
- phone-step.sh: dload (load dbg2 with nostat, clocks 15, both logs), cap (real capture, 15 s limit), tgN
  (capture from the test generator).
- Run order (user present): dload, cap (which PHY error bits), tg1 (does the CSID -> ISPIF -> VFE -> memory half
  give a frame). If tg1 gives a frame, the fault is only between the sensor and the CSID.

## 19. BB10's IMX135 settings (2026-12-12, Mac only)
- Source: the BB10 10.3.3 sensor library from the user's own phone, libSony_IMX135_13M_Bayer_302.so (not in
  the repo). It has no data table: each register is one I2CWriteAtomic call with immediate values, in named
  functions (SonyIMX135_InitializeRegisters, SetSensorMode0-4, StartStream, PostPowerOn). Decoded from the
  disassembly; high confidence for the values, medium for the meaning of 0x0304 and 0x0306/0x0307.
- Findings:
  - BB10 sets MCLK to 16 MHz (PostPowerOn SetMClk(16000000); EXCK_FREQ 0x011e/0x011f = 0x10 0x00).
  - PLL: 0305 = 8, MPY 030c:030d = 440, OPSYCK_DIV 030b = 1: 16 / 8 x 440 = 880 Mbps per lane, 4 lanes. Mode 0
    (4708 x 3398 at 22 fps = 351.9 Mpixel/s) matches exactly.
  - 4 lanes are set by 0x0108 = 3; 0x0114 is never written.
  - About 40 Sony registers in the global init, MIPI D-PHY timing 0x0830-0x083b, and per-mode values.
- Our old driver: PLL guess with 030c:030d never written (rate unknown), no 0x0108, no Sony registers, no MIPI
  timing. This explains a PHY that sees activity but a CSID that gets no packets.
- imx135.c now writes BB10's sequence: global init, PLL, mode-common registers (MIPI timing, gains), per-mode
  frame/line length, window, output size (also 0x0354 and 0x3310), binning, 0x331c, then 0x3a43 = 1 and 0x0100 = 1.
  MCLK stays 19.2 MHz (this SoC cannot make 16 MHz), so 0305 = 10 and MPY = 458: 879.36 Mbps per lane, PLL input
  1.92 MHz (BB10: 2 MHz). Modes: 4208 x 3120 (BB10 mode 0) and 2104 x 1560 2x2 binned (BB10 mode 2 binning and
  0x331c, full array height). Line length 4708. Link frequency 439.68 MHz (imx135.c and rear.dts).
- Built: imx135-bb10.ko and passport-camdt-rear-bb10.ko (no warnings), with qcom-camss-dbg2.ko.
- phone-step.sh "bboot": loads the whole camera stack with these at a fresh boot (rear DT must be the new one
  before camss probes). Then: cap (real capture, with PHY/CSID logs), and tg1 if no frame.

## 20. Baseline error dump, boot 41 (old sensor values, 2026-12-12 ~20:55)
- dload + cap: "csiphy link_freq 360000000 timer 100000000 Hz settle_cnt 11 lane_mask 0x1f". The CSIPHY timer
  runs at 100 MHz (not 200). Interrupts: ~94000 in 3.5 s; status registers 0-4 (all five lanes, clock lane 1
  included) show only bit 0x04; registers 5-7 zero. Same pattern from the first interrupt on. No frame.
- tg1 (CSID test generator, pattern 1): no frame either, VFE sof timeout, and "csid stop: 0 irqs, status OR 0"
  with all CSID interrupts unmasked. So the CSID -> ISPIF -> VFE half also fails on its own, independent of the
  PHY and the sensor. Two faults to fix: the sensor link (PHY bit 0x04) and the back half.
- Next: boot 42 with the BB10 sensor values (does bit 0x04 go away?). Back half, Mac side: check that the TG
  really runs (CSID TG registers, clocks csi0_pix/rdi), the ISPIF routing writes (INPUT_SEL, CID mask, INTF_CMD)
  and the VFE RDI0 setup against downstream 8974.

## 21. BB10 sensor values, boot 42 (2026-12-12 20:59-21:10, user's yes)
- Restart from boot 41 with adb reboot; BB10 up 20:58 (radio OFF, 30 C). Launch 20:59, adb 21:02 (adb not root
  at first: "adb root" fixed it), CPU 59 C at 21:02, 50 C at the capture.
- bboot: camera stack with imx135-bb10.ko, rear DT at 439.68 MHz, qcom-camss-dbg2.ko. IMX135 found.
- First capture refused before start: "Pixel clock is too high for CSID". The amami 0099 rule (16 bits a CSID
  clock) needs 220 MHz for 880 Mbps x 4 lanes; csi0 goes up to 200 MHz. BB10 runs this link, so the CSID must
  move more than 17.6 bits a clock: the rule is now 32 bits a clock (inference), in the work tree (dbg3) and in
  patch-camss.py (test-applied).
- Capture with dbg3:
  - csiphy: link_freq 439680000, timer 200 MHz, settle_cnt 23. ONE PHY interrupt (bit 0x04 on lane 0 at start),
    then none. Before (boot 41, old values): 94000 interrupts with bit 0x04 on all lanes. The PHY now locks.
  - csid0: 508211 interrupts in ~3.5 s, every status 0x000000dd, no higher bits. Likely per-lane
    start/end-of-transmission flags (bits 0,2,3 and 4,6,7 = PHY lanes 0,2,3; lane 1 is the clock lane;
    inference, no bit map on this Mac). So packets reach the CSID; no error bits seen.
  - ispif 0 interrupts, vfe0 3, "VFE sof timeout", no frame. Matches section 20: the CSID -> ISPIF -> VFE half
    fails even with the test generator.
- Result: the sensor side now works with BB10's values. Remaining fault: between CSID output and VFE.
- Next (Mac first): the back half. Check the CSID CID/LUT setup (data type 0x2b RAW10, ISPIF_EN/RDI_EN),
  the ISPIF routing writes and the csi0_rdi clock mux, and the VFE RDI0 setup, against downstream 8974
  (msm_csid, msm_ispif, msm_isp40) and amami's camss port (which streams on msm8974).

## 22. FIRST FRAMES: CSI clock-gating overrides (boot 42, 2026-12-12 21:05-21:20, Mac study + live)
- amami (same SoC, same camss port) hit "nothing reaches the ISPIF or VFE" on a clean link and fixed it with
  the sensor's init table and a short CSIPHY settle. Here a live settle option (phy_settle) showed: settle 5
  clean link, no frame; 4 and 3 PHY/CSID errors, no frame. So not our cause.
- Live dump mid-capture (read only): ISPIF INPUT_SEL, RDI0 CID mask, INTF_CMD, clock muxes, CSID CID LUT
  (0x2b) and CID_0_CFG (ISPIF_EN | RDI_EN) all correct; CSID packet counter 280k, ECC 0. All camera clocks on
  (csi0 200 MHz, vfe0 266 MHz), all MMCC camera BCRs 0, no "stuck" clocks. Strobed ISPIF reset with every
  extra clock on: still times out. So the ISPIF core did not run although its clocks were on.
- BB10 libCameraPlatform_asic_BF.so: CAMSS_CSICGCOn writes the CAMSS top block next to the clock muxes:
  +0x24 = 0xf, +0x2c = 0x3f (CSI PIX / RDI clock-gating overrides), +0x34/+0x3c/+0x44 = 3 (CSIPHY 0-2).
  On the Passport +0x24 and +0x2c read 0; the CSIPHY ones read 3. Mainline never writes them.
- With 0xfda00024 = 0xf and 0xfda0002c = 0x3f: frames. 8 frames in a row (seq 0-7), RAW10 2104x1560 buffers,
  no errors, ISPIF and VFE interrupts now arrive. Also works with the computed settle (23); no override needed.
- Fix (patch-camss.py, compiled clean with W=1): ispif_select_clk_mux writes the two overrides on msm8974
  when it enables an interface. Verified live (dbg6): registers cleared to 0 first, the driver set them,
  frames came.
- New sensor-side issue: lines are 5264 bytes (4208 px RAW10) in the 2104 "binned" mode: the sensor does not
  bin, the frame shows the left part of a real scene at stride 5264. Next: imx135 binning (compare BB10
  SetSensorMode2 fully; 0x0900/0x0901 vs 0x0390/0x0391), or use the full 4208x3120 mode first.
- Debug options still only in the work tree: phy_settle, ispif_hwreset, phy_dbg, csid_dbg, csid_tg,
  ispif_nostat, ispif_xclk. Not needed for frames: ispif_xclk (check next boot without it), phy_settle.
- Frames stay local (they show the room); not in git.

## 23. Binned mode fixed: 2096 x 1560 (boot 42, 2026-12-12 21:20-21:30)
- Sensor readback (debug log in imx135, cci_read after stream-on): output 2104x1560, binning 0x0390=1,
  0x0391=0x22, 4 lanes, RAW10, frame counter runs. So the sensor did bin.
- Real fault: the frames held lines of 2632 bytes packed together, while V4L2 said stride 2640. msm8974's
  VFE write master sets the line width in pairs of 64-bit words (IMAGE_SIZE field). 2104 px RAW10 = 2630
  bytes = 329 words (odd), so the VFE took 330 words a line and sheared every line by 8 bytes.
- BB10 SetSensorMode2 (extracted from the sensor library): same binning, x window 8..4199, 2096 px wide.
  2096 px = 2620 bytes = 328 words (even). imx135.c mode 1 is now 2096 x 1560 with x_start 8 (new field;
  crop rect follows). camtest width 2096 (built with stub compiler.h / compiler_types.h headers: the inc/uapi
  copy is now raw kernel uapi).
- Result: stride 2624, test bars straight, real image straight. Raw image is dark (p99 79 of 1023):
  exposure and gain defaults need work.
- Rule for later modes: line bytes must be a whole, even number of 64-bit words (width x 10/8 rounded up to
  8 bytes, then an even count), or add a VFE-side fix.

## 24. Exposure and gain check (boot 42, 2026-12-12 21:30-21:40)
- camtest now takes EXPOSURE_LINES GAIN_CODE VBLANK_LINES and prints 10-bit stats of the saved frame
  (line by line: the 2624-byte stride is not a multiple of 5, so a flat sample drifts into the padding).
- Correction to section 23: the image was dim, not broken. Black level 64 on all four Bayer phases.
- Dim room (night), 2096x1560 binned:
  - gain 0: exposure 100 / 800 / 1536 lines -> median 64 / 67 / 70: linear.
  - 1536 lines, gain 224 (8x): median 106, p99 236.
  - vblank 6440 (frame 8000 lines, ~9 fps), exposure 7990 (~107 ms), gain 224: median 284, p99 960. Good
    exposure; raw colour is green-tinted (no white balance yet).
- Driver defaults unchanged (exposure 1536 of max 1635 at 45 fps, gain 0). Brightness in Android comes
  from automatic exposure in libcamera; it sets EXPOSURE, ANALOGUE_GAIN and VBLANK per frame. The libcamera
  helper needs: black level 64, gain = 256 / (256 - code), code 0..224 (8x).
- Next: move the debug fixes into the permanent build, then libcamera (simple pipeline + soft ISP).

## 25. Permanent build and Android loader (2026-12-12, Mac)
- kernel/build.sh now also builds passport-camfix (src/camfix, in Kbuild). One clean build of all 17 modules from
  the repo sources (patch-camss.py with every msm8974 fix, imx135.c 2096 mode, rear.dts 439.68 MHz): no
  warnings with W=1, merged-tree DT check 0 new warnings. SHA256SUMS.built updated. The debug work tree is
  kept in the build volume as /work/camk-src.dbg (build.sh wipes /work/camk-src).
- Not needed any more (debug only, not in the clean build): phy_settle, ispif_hwreset, ispif_xclk, phy_dbg,
  csid_dbg, csid_tg, stopat, the imx135 readback log.
- NOT TESTED YET on the phone: the clean set. Boot 42 stopped answering (no ping, adb offline, no BB10 USB
  link) right before the swap; the last capture before it was fine at 45 C. First job of the next boot: load
  the clean set from a fresh start (passport-camera.sh steps) and capture; this also tests that the extra
  clocks (ispif_xclk) are not needed.
- Android wiring (part 04):
  - build/stage-inputs.sh: optional camera-modules/ folder (all 17 or none, same vermagic, replaces a module
    of the same name). Shared opt_set function for sound and camera. Fake-tree test: no folder, full set
    (replaces mc, videodev), missing module, vermagic mismatch, sound + camera together: all as expected.
  - device/.../camera/: passport-camera.sh (load order of boot 42, imx135 allow_power=1, probe retry),
    init.passport.camera.rc (after boot completed, only with persist.vendor.passport.camera=1, off by default),
    camera.mk; device.mk inherits it. ueventd: /dev/media*, /dev/video*, /dev/v4l-subdev* 0660 system camera.
  - check-tree: 0 errors; selftest PASS.
- No camera HAL yet: apps see no camera. Next after the clean-set test: libcamera (simple pipeline, soft ISP).

## 26. Clean modules from a fresh boot (boot 43, 2026-12-12 21:40-)
- Boot 42 ended without a clean shutdown (no mb-end line on the card; last card write 21:00), while idle about
  5 minutes after the last capture, before any clean-module test. Cause unknown. It had about 20 captures and
  several module swaps.
- Boot 43: launch 21:40:47 (radio OFF, battery 28 C), hand-off 21:41:27, adb 21:42:21, cool (54 C) 21:44.
- The 17 clean modules (kernel/build.sh, no debug options) loaded by passport-camera.sh's own steps (test copy
  with L=/data/local/tmp/cam/clean): rc 0, IMX135 found on the first try, /dev/media0 and /dev/video0-5.
  Only noise: "Error -2 creating of_node link" for the run-time camdt nodes (seen on every camera load).
- Captures: test pattern 2096x1560, 4 frames, straight bars; real frame 4 frames at exposure 7990 / gain 224 /
  vblank 6440: median 184, p99 868. No error or timeout lines. The driver set the CSI clock-gating
  overrides itself (0 before, 0xf / 0x3f after). No extra clocks needed. Rough white balance (R x1.9,
  B x1.6) gives natural colours: the Bayer order RGGB is right.
- Idle watch after the captures, 21:44-21:54 (adb every 30 s): 20 of 20 answers, uptime 210 -> 785 s with no
  restart, hottest zone 42-53 C with no upward trend. This passes the point where boot 42 died (~5 min after
  its last capture). Two captures and no module swaps here, so boot 42's end may come from the many swaps or
  captures (not proven).
- Next: the camera HAL. libcamera "simple" pipeline + soft ISP on Android, with an IMX135 helper (black level
  64, gain 256/(256-code), code 0-224).
