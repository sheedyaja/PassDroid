# What other MSM8974 ports can give the Passport Android port (2026-12-12)

Research on the Mac only: web pages, `gh api`, GitLab APIs, and shallow source-only clones in
`~/passport-root/harvest/src/` (no binaries downloaded, nothing run on the phone). "Read" means I read the
source; "claimed" means a project's README says so and it was not checked here.

Clones (all `--depth 1`; the `vlw/*` ones are the `telephony` branch):

| Folder in `~/passport-root/harvest/src/` | Origin | Commit |
|---|---|---|
| `xperia-sirius-linux` | github.com/RobLymm/xperia-sirius-linux (Xperia Z2, msm8974pro, mainline 6.16) | 2e57ac2 2026-09-21 |
| `postmarketos-amami` | github.com/MahanHD/postmarketos-amami (Xperia Z1 Compact, msm8974, mainline 6.16.12) | 8251987 2026-10-25 |
| `android_hardware_mainline_mm-radio` | github.com/vlw/android_hardware_mainline_mm-radio (fork of GloDroid/mm-radio) | 2ad32ef 2026-11-30 |
| `android_device_mainline_qcom-common` | github.com/vlw/android_device_mainline_qcom-common (telephony) | 257a67e 2026-11-30 |
| `android_device_mainline_common` | github.com/vlw/android_device_mainline_common (telephony) | f341113 2026-11-30 |
| `android_hardware_mainline_common` | github.com/vlw/android_hardware_mainline_common (telephony) | 8dfe664 2026-12-01 |
| `android_device_samsung_ss8916` | github.com/vlw/android_device_samsung_ss8916 (telephony) | 03d13a1 2026-11-30 |
| `android_hardware_mainline_qcom` | github.com/me-cafebabe-aosp-mainline/android_hardware_mainline_qcom | f209c1a 2026-10-02 |
| `android_kernel_mainline_configs` | github.com/me-cafebabe-aosp-mainline/android_kernel_mainline_configs | 1702a17 2026-11-29 |

Notes on sources: the postmarketOS wiki and Replicant redmine now sit behind Anubis bot protection and
could not be read. pmaports moved to `gitlab.nura.eco` (project 226, "Nura / pmaports"; gitlab.postmarketos.org
redirects there); its API worked.

## Ranked top 12

| # | What | Helps | Effort | Risk | BB10 files from the phone? |
|---|---|---|---|---|---|
| 1 | **BB10 keeps the modem EFS as files on a QNX6 partition**: `calwork_b` holds `modem_fs1`, `modem_fs2`, `modem_fsg`, `modem_fsc` (BBAndroids `init.wseries.efs.sh`). Feed RAM copies to `rmtfs -r`, which keeps writes in a RAM shadow buffer | Modem restart (3.1) | S | Low (read-only mount; rmtfs -r never writes back) | Yes: the four files (read-only copy) |
| 2 | **Modem restart recipe from working msm8974 mainline phones**: q6v5_mss MBN loading for 8974 is already in our 7.3.8; FP2/hammerhead stack (rmtfs, qrtr, msm-modem, bam-dmux, rpmsg-wwan-ctrl); Z2's lessons (QMUX over SMD = `/dev/wwan0qmi0`, OEM QMI services the modem waits for, `qmi-honeypot.c`) | Calls, SMS, data | M-L | Medium-high (modem restart; PMIC gate must allow the MSS rail) | Yes: BB10's `mba` + `modem` images |
| 3 | **LineageOS-on-mainline telephony stack** (me-cafebabe-aosp-mainline, vlw `telephony` branches): mm-radio HAL + ModemManager + libqmi + D-Bus for Android, rmtfs/tqftpserv/pd-mapper init, remoteproc start script. LTE data, SIM/PIN, voice calls and SMS claimed working on a Galaxy A3 (msm8916, 32-bit) | RIL (3.3-3.5) | L | Medium: **AIDL radio, Android 13+ only**. LOS 19.1 needs an upgrade or a HIDL shim | No |
| 4 | **q6voice for call audio**: msm8916-mainline `wip/msm8916/7.3` (same kernel version as ours) plus the Z2's msm8974 adaptation (session 0, CVP create V2, topologies, no own stream); the mainline audio HAL `telephony` branch routes voice | Call audio (3.5, then VoLTE) | M | Medium (uplink unsolved on Z2) | ADSP firmware (already copied) |
| 5 | **WCD9320 ASoC driver** (z3ntu's, forward-ported to 6.16 in sirius; 20-patch series in amami) + msm8974 sound card | Earpiece, microphone, headset (2.6) | M | Low-medium | No |
| 6 | **Adreno 330 / drm-msm stability fixes** from amami and sirius (kgsl-style submission framing, soft reset in hw_init, error IRQ reporting, carveout shrinker fixes) | The silent freezes (1.3), speed | S-M | Low | No |
| 7 | **Sensor wiring from BBAndroids `msm8974-oslo.dtsi`**: LSM303D 0x1e, L3GD20 0x6a, VL6180 0x29 on i2c@f9968000; vcc = **PM8941 L17**, vcc_i2c = **PM8941 LVS1**; IRQs GPIO 74 (VL6180) and 66 (gyro); VL6180 reset GPIO 25 | Sensors (2.5) | S | Low (read rail state first) | Optional: factory calibration NV items |
| 8 | **Passport camera wiring from BBAndroids dts** (IMX135: CCI1 0x10, 4 lanes, GPIO 15/23/27, L3 1.05 V + LVS3; A2030: CCI0 0x36, 2 lanes, GPIO 17/14/27), plus **camera on mainline msm8974 is proven**: amami rear IMX200 works in libcamera (preview, AE, AWB, AF); sirius front IMX132 works. CAMSS-8974 patches, CSIPHY settle override, contiguous buffers without IOMMU, libcamera soft-ISP patches. IMX135 template: mainline `imx214.c` + Tegra/antmicro `imx135` register tables | Camera (4.2-4.4) | L | Medium (MCLK rate trap, below) | No (OTP is on the sensor) |
| 9 | **Thermal/perf from sirius/amami**: Krait L2 cache scaling, 80 C trip, GPU cooling map, tsens via MPM, per-core cpufreq policy, idle power collapse (we boot with `cpuidle.off=1`). No msm8974 bwmon in mainline: tie DDR bandwidth to the CPU OPP table instead | Heat, battery | M | Medium (power collapse with the spin-table hand-off) | No |
| 10 | **Android memory settings for mainline 32-bit phones**: ss8916 zram 150 %, swappiness 100, Go-style lmkd props; LOS msm8974 dalvik heap and interactive-governor values | Speed with 3 GB | S | Low | No |
| 11 | **81voltd** (Debian): an IMS Data service (QMI service 770) that lets a modem-side IMS stack bring up its IMS PDN through ModemManager | VoLTE without proprietary IMS | M | Medium (only works if this modem asks for service 770) | No |
| 12 | **Ready Android.bp builds** of rmtfs, tqftpserv, pd-mapper, qrtr, pil-squasher, hexagonrpc (`android_hardware_mainline_qcom`) | Saves porting time for 3.1 | S | Low | No |

Upstream Passport Linux: nothing after v0.3. Details in (f).

---

## (a) Modem: restart it ourselves, then QMI and RIL

### a1. Where BB10 keeps the modem EFS (new, rank 1)
- Source: `~/passport-root/ref-wseries/dev/rootdir/bin/init.wseries.efs.sh` (BBAndroids wseries tree, already on the Mac). On
  first boot their ROM runs `mount -t qnx6 -o ro /dev/block/bootdevice/by-name/calwork_b efs` and copies
  `efs/modem_fs1|modem_fs2|modem_fsg|modem_fsc` into Android's `modemst1/modemst2/fsg/fsc`.
- So BB10's EFS is ordinary rmtfs-format images, stored as files in a QNX6 filesystem on `calwork_b`.
  Linux has a read-only QNX6 driver (`CONFIG_QNX6FS_FS`), or copy the files from BB10 as root.
- rmtfs (github.com/linux-msm/rmtfs, read `rmtfs.c`/`storage.c`): `-r` = read-only. It loads each file into a
  shadow buffer and modem writes go to RAM only. With `-o <dir>` and no `-P` it looks for `modem_fs1`, `modem_fs2`
  (and fsg) by those names. The LOS-mainline service line is `rmtfs -o /dev/block/by-name -P -r -s`
  (`android_device_mainline_qcom-common/init/rmtfs.rc`); for us: `-o <ram dir with the copies> -r -s`.
- Same init file: BB10 NV in `vtnvfsd`/`nvramd` partitions holds IMEI, BT/Wi-Fi MACs and **sensor factory calibration**
  (`NV_OSSTORE_AccelTransformInfo_NUM`, `..._Gyroscope_Factory_Cal_NUM`, `..._Light_Sensor_...`, `..._ToF_Sensor_...`).
- **NV item 6853 (NV_OEM_ITEM_1_I).** `ref-wseries/dev/nvdata/efs_convert.c`: the BBAndroids ROM writes a fixed
  128-byte value (starting 0x65) to this item on first boot, forces an EFS sync and restarts. The most likely
  reading is an OEM switch from "BB10 host" to "Android host" mode. With `rmtfs -r` this write could be tried in RAM
  only, through QMI/DIAG NV write, never reaching eMMC. **Ask the user first anyway: it is a modem NV write.**
- Benefit: removes the "rmtfs with nothing to serve" dead end (the Z2 hit it, see a3). Effort S. Risk low.
  Needs BB10 files: yes.

### a2. The kernel side is mostly there
- Our 7.3.8 already has `qcom,msm8974-mss-pil` with MBN loading (`drivers/remoteproc/qcom_q6v5_mss.c:510-535`,
  `MSM8974_B00_OFFSET`). That support arrived upstream as "remoteproc: qcom_q6v5_mss: support loading MBN file on
  msm8974" (FROMGIT in msm8974-mainline `qcom-msm8974-6.16.y`).
- pmOS msm8974 kernel config (`linux-postmarketos-qcom-msm8974`, 6.16.12, source github.com/msm8974-mainline/linux tag
  `v6.16.12-msm8974`) builds: `QCOM_Q6V5_MSS=m`, `QCOM_RMTFS_MEM=y`, `QRTR=m`, `QRTR_SMD=m`, **`QCOM_BAM_DMUX=m`**
  (mobile data), **`RPMSG_WWAN_CTRL=m`** (QMI/AT over the SMD `DATA*_CNTL` channels), `WWAN=y`. Ours has
  `QRTR=y` and `RMTFS_MEM=y` and lacks the others (MSS was off on purpose).
- Firmware layout FP2 uses (pmaports `device/testing/firmware-fairphone-fp2/APKBUILD`): `mba.*`, `modem.*` in
  `/lib/firmware/postmarketos/`; device depends on `msm-modem` and `msm-modem-uim-selection`. Hammerhead and lt03lte
  also depend on `msm-modem` (hammerhead adds `firmware-lg-hammerhead-modem`).
- `pil-squasher` (in `android_hardware_mainline_qcom/pil-squasher`) turns `.mdt + .bNN` into one `.mbn`.
- BB10's modem image is Q6ZIP-compressed (our FINDINGS). That compression is inside segments the modem unpacks itself,
  so q6v5_mss should still load it, if BB10 ships it as a standard mdt/mbn with an `mba` next to it. Not checked:
  find the files in BB10's `/radio` (the ADSP came from `/radio/lib/firmware/dsp2.mbn`).
- Supporting evidence the restart can work: the nghoang and BBAndroids ROMs run a downstream kernel that loads
  this phone's modem with Qualcomm PIL. Their fstab mounts an Android `modem` vfat partition at `/firmware`.
  They converted the eMMC, so their images are not ours.
- Passport-specific risks to plan for:
  - The Passport kernel's SPMI write gate (`drivers/spmi/spmi-pmic-arb.c`, `CONFIG_SPMI_PASSPORT_GATE`) allows only listed writes.
    q6v5_mss votes the MSS supply (pm8841 s3 on the 8974 reference) and CX/MX through RPM. A blocked write is an error
    in the middle of the reset sequence. Add a rule or make the supply a fixed dummy, since BB10 left the rail on.
  - Stopping BB10's modem: q6v5 `start` asserts the MSS reset and halts the AXI ports. Nobody has tested a clean
    restart from a modem that another OS left running in `handover` (smp2p 0x6).
  - The reserved mpss/mba regions must match the program headers in BB10's own `modem.mdt`. The Z2 needed its own sizes
    (Z2 0x08000000-0x0d102000 versus Z3 0x08000000-0x0cf02000).
- Effort M-L, risk medium-high, needs BB10 `mba` + `modem`.

### a3. Lessons from the Xperia Z2 (msm8974pro): `xperia-sirius-linux/modem/README.md` and `docs/modem.md`
- Read. Their first dead ends were the wrong device's firmware (rejected) and rmtfs with no backing files. Once those
  were fixed, the modem still died about 40 s after start with `dog.c:1495:Watchdog detects stalled initialization`, because
  it waits for **OEM QMI services from the AP**. On Sony these are TA (trim area) services 227/228/229 from
  `ta-service` (github.com/andersson/ta-service) plus their patches `modem/ta-service/0001,0002`. Message 4 on service 228
  at the end of every call needs a reply, or the `nve` task starves.
- **BB10 very likely has an equivalent** (BB10's own NV daemons). `modem/qmi-honeypot.c` publishes a range of QMI
  service IDs on the AP and logs which one a passive modem contacts. Run it right after the restart. Effort S, high value.
- On msm8974 the telephony QMI services (DMS/NAS/UIM/WDS/VOICE/WMS) are on the SMD QMUX channel →
  `/dev/wwan0qmi0` (+ `/dev/wwan0at0`), **not** on QRTR. `qrtr-lookup` not listing them is normal. ModemManager's
  `qcom-soc` plugin claims the ports. This matches our FINDINGS (`DATA5..9,12..16,23..26,40_CNTL`).
- GNSS works through QMI LOC on the same port. Do not use `--set-power-state-low` (it crashed their modem); use `--reset`.
- State claimed 2026-09-20: calls (except microphone), SMS and data work.

### a4. Android RIL on a mainline modem (rank 3)
- **me-cafebabe-aosp-mainline** (github.com/me-cafebabe-aosp-mainline): LineageOS 22.2-24.0 on mainline Qualcomm
  (msm8916/8937/8953/...) with lk2nd. Telephony is on vlw's forks, `telephony` branches, cloned above:
  - `android_hardware_mainline_mm-radio`: Rust AIDL radio HAL that wraps ModemManager's D-Bus API (from
    GloDroid/mm-radio). README: "designed to work on Android 13 and later versions. Older versions do not have
    AIDL Radio HAL support."
  - ModemManager, libqmi, D-Bus, libqrtr-glib ported to Android: `vlw/android_external_ModemManager`, `.../android_external_libqmi`,
    `.../android_external_dbus`, `me-cafebabe-aosp-mainline/android_external_libqrtr-glib`.
  - `android_device_mainline_qcom-common/optional/radio-hal_mm-radio/product.mk` adds `mm_udev_rules_qcom_soc`,
    `qmi-proxy.vendor`, `qrtr-lookup`. `init/{rmtfs,tqftpserv,pd-mapper}.rc` and
    `init/scripts/init.mainline.qcom.start_remoteproc.sh` handle per-remoteproc firmware, recovery and ignore props.
  - `android_device_samsung_ss8916` commit 03d13a1 (2026-11-30): "full cellular functionality (LTE data, SIM/PIN,
    voice calls, SMS) on Samsung Galaxy A3 (2015)", `ro.telephony.default_network=9`. 32-bit armv7 is supported
    (`soc/msm8916/board.mk` without `TARGET_SUPPORTS_64_BIT_APPS`).
  - No msm8974 SoC directory yet; adding `soc/msm8974` follows the msm8916 one.
- **The blocker for us is the Android version.** LOS 19.1 (Android 12L) has only HIDL radio 1.6. The options:
  (i) move to LOS 20+ (Android 13; still has armv7 builds) or straight onto the LOS 22.2+ mainline common trees, which
  carry most of what we hand-built (gbm gralloc, drm_hwcomposer, Mesa, IIO sensors HAL, thermal HAL, libcamera provider, UCM audio HAL);
  (ii) write a HIDL 1.x front end for ModemManager (several weeks);
  (iii) a legacy libril vendor RIL on libqmi, like Replicant's old QMI-RIL (git.replicant.us/contrib/wiewo/qmi-ril; it was not
  reachable today and looked unfinished years ago).
  Recommendation: decide (i) versus (ii) before 3.3. VoLTE needs the newest IMS framework anyway.
- oFono: pmaports still ships `ofonoctl`, but msm8974 devices use ModemManager. No Android oFono RIL found.
- Effort L, risk medium, no BB10 files.

### a5. VoLTE on the open stack (rank 11)
- 81voltd: salsa.debian.org/DebianOnMobile-team/81voltd (mirror github.com/samcday/81voltd), Debian sid 1.2.0.
  It implements the IMS Data service (QMI svc 770 v1) that the modem's IMS stack calls to get an IMS PDN; ModemManager
  makes the connection. It only helps if this modem's IMS engine exists and asks for 770. The QRTR lookup after a
  restart answers that, and so does `qmi-honeypot`.
- On Qualcomm the VoLTE voice path is still the DSP's MVM/CVS. Downstream msm-3.4 has separate passive session
  names for CS ("default modem voice") and VoLTE ("default volte voice"). This is from memory of downstream
  `q6voice.h`: check it in the hammerhead tree before relying on it. The Z2's `q6voice-dai` `voice_path` parameter
  is where the VoLTE session would go.
- qcom32-volte (our `parts/12-volte`) remains the reference for the proprietary route. Its EFS writes stay forbidden.
  With `rmtfs -r` they would only reach RAM, but they still need the user's yes.

## (b) Camera (rank 8)

- **Status in mainline: not merged.** Luca Weiss's RFC "CAMSS support for MSM8974" (2022,
  patchwork.kernel.org/project/linux-arm-msm/cover/20220522162802.208275-1-luca@z3ntu.xyz/) was never merged. Its last
  branch is github.com/z3ntu/linux `qcom-msm8974-6.1.y-camera3` (FP2 OV8865/OV5670/OV2685; `[DNM] media: camss:
  hacks for MSM8974` = dma-contig instead of dma-sg, no IOMMU_DMA dependency).
- Our 7.3.8 already has: `qcom,msm8974-cci` (cci_v1_5_data) in `i2c-qcom-cci.c`, the `cci@fda0c000` node, the `ccs` driver,
  `imx214.c`, `imx208.c`, `imx258.c`, `imx111.c`.
- **postmarketos-amami** (read): rear Sony IMX200 works in GNOME Snapshot through libcamera, with preview, AE, AWB and contrast AF.
  Patches worth taking:
  - `0085` camss msm8974 support, `0086/0087` dts, `0097` `qcom,hs-settle-ns` override for CSIPHY,
    `0099` CSID/VFE clock sizing for 16-bit paths, `0115` contiguous capture buffers without IOMMU, allocated without a
    kernel mapping because of the 240 MB vmalloc limit on 32-bit, `0116` VFE 4.1 RDI end-of-buffer stop.
  - `0101` BU64296 VCM driver, `0103` IMX200 driver (a closer Sony template than imx214 for this generation).
  - `recipe/libcamera/0004-0009`: soft-ISP black level, AWB saturation fix, contrast autofocus, sensor-control check,
    size list. Known problems (`docs/next-steps.md` section 4): a failed stream start wedges camss until reboot; full-size frames do not fit CMA
    next to the carveout.
- **MCLK trap, conflicting sources:** z3ntu adds `.mnd_width = 8` to mclk0-3 in `mmcc-msm8974.c`. amami `0090` says the
  msm8974 MCLK RCGs have **no** M/N counter (writes to M do not latch; asking for 24 MHz gave 120 MHz) and keeps
  only 4.8/9.6/19.2 MHz. Our 7.3.8 has neither change. Our `parts/13-camera/camss/camss-msm8974.patch` does not touch
  it. Measure the MCLK pin before powering the IMX135, or use 19.2 MHz (XO) as INCK.
- **xperia-sirius-linux** (read): CAMSS 8974 for 6.16 (`drivers/camera/0001-0002`: 3 CSIPHY, 4 CSID, 4 ISPIF, 2 VFE), IMX132 front
  sensor driver, a pipewire drop-in that keeps libcamera on the CPU debayer (GPU debayer fails on Adreno 330).
  Cross-check against our own port.
- **IMX135 driver:** nothing in mainline. Best bases: mainline `drivers/media/i2c/imx214.c` (IMX135's successor, similar
  register map) or amami's IMX200 driver for structure. For register tables: NVIDIA Tegra `imx135.c` (flounder kernel,
  e.g. github.com/CyanogenMod/android_kernel_htc_flounder `drivers/media/platform/tegra/cam_dev/imx135.c`) and antmicro
  `drivers/media/i2c/soc_camera/imx135_v4l2.c` (github.com/antmicro/linux-tk1). Both are GPL kernel code with full tables.
  Qualcomm camera_v2 `imx135.c` files (LG G2 msm8974 also has IMX135 + OIS) only have power sequences; their tables
  are in userspace blobs.
- **Passport camera wiring, already decoded by BBAndroids** (`arch/arm/boot/dts/msm8974-camera-sensor-oslo.dtsi`,
  github.com/BBAndroids/android_kernel_blackberry_msm8974 branch lineage-18.1; copy in `~/passport-root/harvest/ref/`,
  with `msm8974-oslo.dtsi` and `msm8974-common.dtsi`):
  - **Rear IMX135**:
    - Bus: CCI master 1, 7-bit address 0x10 (slave-id 0x20, ID reg 0x0016 = 0x0135), CSIPHY0/CSID0, 4 lanes
      (lane-mask 0x1F, lane-assign 0x4320).
    - Pins and supplies: MCLK GPIO 15, reset GPIO 23, "CAM_LDO_EN" GPIO 27; vdig = PM8941 L3 at 1.05 V, vio = PM8941 LVS3.
    - Power-up: reset low, 1 ms, LDO_EN high, 30 ms.
    - Attached parts: EEPROM "bbryimx135" and actuator, both at 0x48 (8-bit address, so 7-bit 0x24) on CCI master 1;
      PM8941 flash0/flash1 LEDs.
  - **Front A2030**:
    - Bus: CCI master 0, 7-bit address 0x36 (slave-id 0x6c, reg 0x3000 = 0x1501), CSIPHY1, 2 lanes (mask 0x3).
    - Pins and supplies: MCLK GPIO 17, reset GPIO 14, the same LDO_EN GPIO 27; vio = LVS3. EEPROM "bbrya2030" at 0x6c.
  - GPIO 27 matches our BB10 decode. GPIO 26, which BB10 raises first, is not in this dts: it may be the IMX135's
    analog or AF LDO, or something BB10-only. Check before driving it. Use it for `camss-passport.dtsi` instead of placeholders.
    BB10's OIS controller ("peacock") is not in this dts.
- Android HAL: libcamera's Android HAL3 adaptation works with camera provider 2.4 (Android 12 is fine). LOS-mainline
  packages it as `optional/camera-provider-hal_libcamera` in `android_device_mainline_common`.
- Effort L. Risk medium (wrong MCLK into INCK, wedged camss). No BB10 files needed (OTP is on the module).

## (c) Audio and call audio (ranks 4, 5)

- **q6voice**, msm8916-mainline (github.com/msm8916-mainline/linux, branch `wip/msm8916/7.3`, the same 7.3 base as ours):
  `sound/soc/qcom/qdsp6/q6voice.c, q6voice-dai.c, q6mvm.c, q6cvp.c, q6cvs.c, q6voice-common.c` (Stephan Gerhold, with
  rx/tx port controls by Vincent Knecht). `alexander-pav/q6voiced` is the userspace helper.
- **msm8974 adaptation** (read `xperia-sirius-linux/drivers/audio/q6voice/README.md`):
  - Use session 0 ("default modem voice"), not VoiceMMode2.
  - The CVP create command must be V2 `0x000112BF`; the DSP rejects V3.
  - Topologies `TX_SM_ECNS` / `RX_DEFAULT`, `EC_INT_MIXING`.
  - Do not create or attach your own stream for a modem call.
  - No calibration data was needed.
  - Downlink and in-call playback work; the microphone uplink does not, and the README lists what has been ruled out.
- **WCD9320**: `xperia-sirius-linux/drivers/audio/wcd9320/` (z3ntu `flto-msm8974-5.11` forward-ported to 6.16). Headphones and
  handset microphone work there. Fixes: the AMIC→ADC→decimator pairing, a per-port SLIM TX mixer bug, SLIMbus params
  moved to hw_params. `drivers/audio/msm8974-sndcard.c`, `drivers/clk/pmic-clkdiv` (9.6 MHz MCLK from PM8941 div,
  same as ours). amami has the same driver as a patch series, `patches/0049-0068`, plus `0042` ngd msm8974, `0043/0044`
  slimbus dts, `0123` ngd laddr fix. It still moves no data. Its `docs/golden-reference/` has stock codec register dumps.
- Android side: `android_hardware_mainline_common` (telephony) `interfaces/audio/mainline` is an AIDL audio HAL on ALSA
  UCM. TODO.md line 34: cellular voice routing (ITelephony, hostless voice PCM, earpiece/speaker switching, mic mute)
  is verified on a Galaxy A3 with QDSP6 CS-Voice. Android 13+ again. For 12L, keep our tinyalsa HAL and copy the
  routing logic.
- Passport specifics already known: the earpiece is the WCD9320 EAR PA (no TFA9890 like the Z2); speaker = LINEOUT +
  GPIO 96/103 amplifier.
- Effort M each. Risk medium (uplink). Needs only the ADSP firmware, which we have.

## (d) Sensors (rank 7)

- BBAndroids `arch/arm/boot/dts/msm8974-oslo.dtsi` (lineage-18.1, read):
  `lsm303d@1e` (vcc `pm8941_l17`, vcc_i2c `pm8941_lvs1`, orientation x=y, y=-x, z=z),
  `stmvl6180@29` (IRQ GPIO 74, `reset = <&msmgpio 25 0>`, same rails),
  `l3gd20_gyr@6a` (IRQ GPIO 66 flags 0x2001, same rails).
  Bus `sensors_i2c: i2c@f9968000` (BLSP2 QUP6, IRQ 106, 400 kHz, SCL GPIO 88, SDA GPIO 87).
  `msm8974-common.dtsi` lines 1066-1095: L17 and LVS1 are `regulator-boot-on; regulator-always-on`.
- Our boot 27 scan found nothing at 0x1e/0x6a/0x29. **Next check (read-only):** PM8941 LDO17 and LVS1 enable/status
  registers over SPMI (both in the PM8941 regulator SID). If they are off, add `vcc/vio` supplies in the dts and a PMIC
  gate rule for just those two enables. VL6180 also needs GPIO 25 high (XSHUT) before it answers.
- The "only 0x03 answers" result looks like a bus fault (SDA held, or a mux problem), not just missing sensors.
  amami `0132` describes a similar case: the bootloader left the sensor pins driven low. Check the GPIO 87/88 function and pull.
- Mainline drivers: `st_lsm9ds0` / `st_accel`+`st_magn` (`st,lsm303d`), `st_gyro` (`l3gd20`), `vl6180`.
  Android: an IIO sensors HAL. LOS-mainline has `optional/sensors-hal_iio` (AIDL); for 12L a HIDL 2.x IIO HAL is needed.
  The BBAndroids `dev/sensors/sensors.cpp` is for its downstream drivers.
- Not applicable: the msm8974-mainline `qcom_smgr` / `QCOM_SNS_REG` sensor-manager series (also in pmOS config). It is for
  phones whose sensors hang off the ADSP (Z1C, FP2). Passport's sensors are on an apps-side bus.
- Factory calibration: BB10 NV `NV_OSSTORE_*` items (see a1). Optional.
- Effort S. Risk low. BB10 files optional.

## (e) Performance, heat, battery (ranks 6, 9, 10)

- **GPU stability.** These are the most direct leads for the silent freezes, because our GPU has hung before.
  - amami: `0107` report a3xx error IRQs, `0108` frame submissions as kgsl does (UCHE invalidate on context switch,
    rollover CP_SET_CONSTANT), `0111` soft reset the GPU in every hw_init (stale state after a GDSC that never collapsed:
    "the first job after it can hang"), `0110` write the 8974 SMMU BFB settings on every reset (we set BFB in dts only),
    `0114` retire-submit divisor, `0089/0113/0117/0106` carveout handling.
  - sirius: `drivers/gpu/0018-0025, 0037`, including "tell hangcheck when the CP is moving" and "forget the loaded context".
  - Our v0.3 kernel already has a3xx power-cycle recovery. Diff these against `upstream/passport-kernel`.
  - Our GPU is behind `qcom_iommu` (`launcher/dts/passport-gpu.dtsi`), so the carveout-shrinker oops (sirius `0022`)
    matters only for any display-side carveout objects.
- **pmOS GPU quirk:** `soc-qcom-msm8974/adreno-a330-quirks.sh` sets `GSK_RENDERER=cairo`. It is GTK-only and does not apply
  to Android, but it confirms Mesa a330 instability under GL renderers. amami `recipe/mesa` carries "Adreno 330 fix for GTK4's GL renderer". Read it.
- **CPU/L2:**
  - sirius `drivers/cpufreq/0015` + `krait-l2-cache.c`: L2 rate scaling with Sony's corners (576 MHz SVS,
    1036.8 MHz NORMAL, 1728 MHz TURBO). Check whether our `krait-8974.dtsi` scales `hfpll_l2` at all.
  - `0014`: 80 C CPU trip. Sony throttles cores 0/3 to 422.4 MHz and offlines 1/2 at 85 C.
  - amami `0022`: one cpufreq policy per core. A shared policy "dragged power-collapsed cores into every frequency change and wedged them".
- **Idle:** our bootargs carry `cpuidle.off=1` (`launcher/dts/qcom-msm8974pro-blackberry-passport.dts:62`), so cores only
  WFI; HANDOFF already noted cpu0/1 never reach deep idle. amami `0072` (L2 SAW and power-collapse sequences),
  `0079-0081` (hotplug and power collapse) and `0073-0076` (MPM wakeup) are the path to standalone power collapse and s2idle.
  amami measured that deep suspend saves no more than s2idle. Risk: our cores start through BB10's spin table.
- **tsens:** amami `0074` routes the tsens IRQ through the MPM (needed when the APSS collapses). Our 318k-IRQ storm
  near the trip is a separate, unsolved problem; neither port fixes it.
- **DDR bandwidth:** mainline `icc-bwmon.c` has no msm8974 entry (8974 used `cpubw_hwmon` downstream). Without it,
  add `interconnects` + `opp-peak-kBps` to the CPU OPP table so the cpufreq level votes DDR. msm8974-mainline
  (`qcom-msm8974-6.16.y`) carries "interconnect: qcom: msm8974: switch to the main icc-rpm driver" (FROMLIST v2) plus
  OCMEM fixes. Check what 7.3.8 already has.
- **LineageOS msm8974 values** (LineageOS/android_device_oppo_msm8974-common, lineage-18.1, read): dalvik heapstart 16m,
  growthlimit 192m, heapsize 512m, target 0.75, minfree 2m, maxfree 8m (OnePlus One, 3 GB). Interactive governor
  hispeed 1190400, go_hispeed_load 99, target_loads "85 1500000:90 1800000:70". With schedutil the matching knobs are
  `rate_limit_us` and uclamp for the top-app group. `debug.hwui.use_buffer_age=false`.
- **zram/lmkd** (ss8916, read): `zramsize=150%` in fstab, `swappiness 100`, zram enabled by property on low-RAM variants.
  `android_device_mainline_common/properties/vendor_go.prop`: `ro.config.per_app_memcg=false`. For 3 GB, about 50-75 %
  zram with lz4 is a reasonable start. Our lmkd 100 % spin (epoll errno 22) after a surfaceflinger restart is a separate bug.
- Effort S-M. Risk low, except power collapse (medium). No BB10 files.

## (f) Upstream Passport project and the nghoang ROM

- GitLab `blackberry-10-linux/Blackberry-10-Linux-Passport`: newest commit 090767d8 (2026-12-11 15:22, release-notes
  wording). Releases v0.1 (12-09), v0.2 (12-10), v0.3 (12-11). **No open or closed issues.** Nothing after v0.3.
- `.../Blackberry-10-Linux-Passport-Kernel` (only branch `main`): the v0.3 commits are dated 2026-12-11 08:53: sdhci 1.8 V power-irq
  wait, SPMI gate (charger regs + RTC alarm), cpuidle RCU-stall suppression during sleep, panel re-init after sleep,
  a3xx power-cycle/stats/busy counter, icc-rpm stop resending -ENXIO ids, rcg2 restore-on-failure, mmcc GFX3D
  200/320/450 MHz, MMPLL2 kept on. **Our read-only clone `upstream/passport-kernel` is at e82b94ab (2026-12-07), before
  these.** Pull it if you diff against upstream.
- Group `blackberry-10-linux` has only those two projects.
- nghoang290390-dotcom `LineageOS-19.1-for-BlackberryPassport` (repo holds only README + oslo.json; read release notes only):
  - v88-r1 (2026-12-08): face unlock, faster camera start, square-screen launcher, "Press U" to wake, AudioFX bass boost.
  - v86-rc1 (11-29): incoming VoLTE call fix, IMS binding after reboot, SMS fixes, touchpad not scrolling while typing,
    launcher rotation, wallpaper fixes.
  - v85 (11-26): MindTheGapps and recovery sync.
  - VoLTE credit: qcom32-volte (PolyForm NC).
  - Nothing source-level for us. It confirms the phone does VoLTE with Qualcomm's stack on a downstream kernel. The
    "Press U to wake" and touchpad-while-typing ideas match our parts 06/10. The same author also runs a BlackBerry
    KEY2 LOS 24 tree (sdm660, not relevant).

## Also looked at, lower value

- msm8974-mainline/linux `qcom-msm8974-6.16.y` (last push 2026-08-14): panels, HTC M8 / Note 10.1 dts, OnePlus bacon
  "broken mss node" (WIP), rpmpd and interconnect series, `HACK: delay rpmcc init`, `Revert "drm/msm: Limit command
  submission when no IOMMU"`.
- z3ntu/linux `qcom-msm8974-6.1.y-bms` (PM8941 BMS fuel gauge driver, WIP), `qcom-msm8974-6.13.y-iommu-somewhat-broken`,
  `qcom-msm8974-6.7-wip-cpufreq-clean`, `qcom-msm8974-6.2.y-wip-sensors` (SMGR).
- KorelisLabs/lumia-1520-mainline (msm8974, display/touch/USB; ADSP/q6core earlier), MahanHD amami `docs/golden-reference`.
- pmaports msm8974 devices still listed (all in `device/testing`): fairphone-fp2, lg-hammerhead, oneplus-bacon,
  samsung-lt03lte. FP2 kernel cmdline sets `msm.vram=192m msm.allow_vram_carveout=1`.
- pmOS msm8974 config has `SND_SOC_QCOM` **off** and no CAMSS: pmOS itself ships no audio or camera for 8974. The
  audio and camera work lives in the sirius and amami repos.

## Suggested order (fits ROADMAP phases 3 and 4)

1. On BB10, read-only: list `/radio` for `mba*`/`modem*`. Check whether `calwork_b` mounts (QNX6) and holds `modem_fs1/2/g/c`.
   Copy them to the Mac (private, never commit).
2. On the Mac: kernel with `QCOM_Q6V5_MSS`, `QCOM_BAM_DMUX`, `RPMSG_WWAN_CTRL`; dts mss node with mpss/mba regions sized from
   BB10's `modem.mdt` headers; SPMI gate rule for the MSS rail. Build rmtfs (`-r`), qrtr, tqftpserv, pd-mapper
   from `android_hardware_mainline_qcom`, plus `qmi-honeypot`.
3. With the user's yes: restart the modem and watch for `dog.c` stalls. Answer the OEM services the honeypot reveals. Then use
   `qmicli -d /dev/wwan0qmi0`.
4. Decide on the RIL route (LOS 20+/mainline trees versus a HIDL shim), then port q6voice + WCD9320 EAR/mic for calls.
5. In parallel: sensor rails (L17/LVS1, GPIO 25), GPU stability patches, L2 scaling and DDR votes for heat, then camera
   (MCLK check, IMX135 from imx214 + Tegra tables, amami's CAMSS and libcamera patches).
