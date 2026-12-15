# MSM8974 CAMSS support: notes

Target: BlackBerry Passport (MSM8974AA/AB, Snapdragon 800/801). Mac-side work only: this patch builds, but none of it
has run on hardware.

## Files

| File | What |
|---|---|
| `camss-msm8974.patch` | Patch against the Passport kernel tree (Linux 7.3.8 + Passport edits). Driver, Kconfig, dt-binding, `camss` node in `qcom-msm8974.dtsi` (status disabled). |
| `camss-passport.dtsi` | Fragment for the Passport dts: MCLK pinctrl, `&camss` ports/endpoints, `&cci` with placeholder sensor nodes. Everything is disabled. |
| `NOTES.md` | This file. |

The patch touches only `drivers/media/platform/qcom/camss/`, `Documentation/devicetree/bindings/media/qcom,msm8974-camss.yaml`
and `arch/arm/boot/dts/qcom/qcom-msm8974.dtsi`. Apply it with `git apply` (or `patch -p1`) on top of the Passport tree, including
its uncommitted edits. None of those edits touch these paths.

## What the patch does

* `compatible = "qcom,msm8974-camss"`, new `CAMSS_8x74` version.
* **3 CSIPHYs** with the 8916 `csiphy_ops_2ph_1_0` code (downstream "CSIPHY v2.0"). Each has its own clock-mux register.
* **4 CSIDs** with a new `csid_ops_4_0`, which is the 8916 CSID 4.1 code except for the CORE_CTRL programming (see below).
* **ISPIF** with 4 lines, the 8x16 formats and the 8x16 (single-VFE) ISR.
* **VFE0 only**, using `vfe_ops_4_1` (3 RDI + PIX). Changes:
  * 8974 bus QoS values.
  * An optional VBIF region (`vfe0_vbif`) programmed with the downstream 8974 VBIF table. If you leave the region out of
    the DT, the VBIF is left as the bootloader configured it.
  * Clock list: `top_ahb`, `vfe0`, `csi_vfe0`, `vfe_ahb`, `vfe_axi`, `vfe_ocmemnoc`. The VFE0 rate list stops at
    400 MHz, because 465 MHz needs MMPLL3, which is not in `vfe0_clk_src`'s parent map in `mmcc-msm8974.c`.
* An optional interconnect path `vfe0_mem` (MNOC_MAS_VFE -> BIMC_SLV_EBI_CH0), 500/800 MB/s avg/peak. It is used only
  if the DT has `interconnects`.
* **No-IOMMU buffers.** `camss-video.c` uses `vb2_dma_contig` when the device is not behind an IOMMU, and `vb2_dma_sg`
  otherwise, as before. The VFE takes one address per plane. Without an IOMMU, an SG buffer would be scattered, so
  buffers must be physically contiguous (from CMA). Other SoCs are unaffected because they are always IOMMU-mapped.
* Kconfig: `depends on (ARCH_QCOM && (IOMMU_DMA || ARM)) || COMPILE_TEST`, because ARM32 has no IOMMU_DMA. It also
  selects `VIDEOBUF2_DMA_CONTIG`.

## VFE 4.0 (8974) vs VFE 4.1 (8916): known differences and how they're handled

Downstream msm-3.10 drove both chips from the same `msm_vfe40.c`, with per-version branches. Mainline `camss-vfe-4-1.c`
comes from that file, so the register map is shared. The differences below are the per-version branches I remember
from that file, plus SoC-level differences.

| # | Difference | Handling |
|---|---|---|
| 1 | HW_VERSION (0x000): 8974 v1/v2/v3 = 0x10000018 / 0x1001001A / 0x1001001B; 8916 = 0x10030000 (from memory) | The driver only prints it. Use it as a sanity check at bring-up. |
| 2 | Bus QoS `VFE_0_BUS_BDG_QOS_CFG_0..7`: 8974 v2/v3 0xAAA9AAA9 / 0x0001AAA9; 8916 0xAAA5AAA5 / 0x0001AAA5 | `vfe_set_qos()` picks the 8974 values for CAMSS_8x74. **UNVERIFIED values.** |
| 3 | VBIF: 8974 programs the camera VBIF (RD/WR limits, burst, arbitration, AOOO); 8916 does nothing; 8939 sets fixed-sort | Optional `vfe0_vbif` region plus the 8974 table in `camss-vfe-vbif.c`. Offsets cross-checked against the A3xx VBIF in-tree (same IP generation); **values UNVERIFIED**. |
| 4 | VFE write path also goes through OCMEM NoC (`camss_vfe_vfe_ocmemnoc_clk`) | Added as clock `vfe_ocmemnoc`. **UNVERIFIED whether it is required.** |
| 5 | No GCC `camss_ahb` clock (8916 "ahb"); CAMSS AHB is MMCC `camss_top_ahb` | "ahb" dropped from all 8974 clock lists. `camss_micro_ahb` (CPP micro-controller) not used. |
| 6 | Max VFE clock: 465 MHz on both, but this tree's 8974 RCG can't reach it | Rate list capped at 400 MHz. |
| 7 | Two VFEs on 8974 (VFE1 at 0xfda14000, IRQ 58); one on 8916 | Only VFE0 exposed. The ISPIF uses the single-VFE ISR. That is enough for one sensor over RDI/PIX. |
| 8 | Unified-buffer size: downstream 8974 total WM UB believed to be 1144 words; mainline uses 1023 for 8916 | Unchanged (1023, split by 3 for RDI). Smaller than 8974's UB, so safe but not optimal. **UNVERIFIED.** |
| 9 | 8916/8939 downstream "read CI" / danger settings | Not in mainline 4.1 either; nothing to do. |
| 10 | Bus bandwidth voting: 8974 via icc-rpm (`mmssnoc`); 8916 none | Optional `interconnects` / `vfe0_mem`. |
| 11 | IOMMU: 8916 camss sits behind `apps_iommu`; the 8974 camera SMMU ("vfe_iommu", ~0xfda44000 downstream) is not described in mainline or Passport DT | dma-contig fallback; no `iommus` in the node. |

CSID / CSIPHY / ISPIF differences:

* **CSID HW v2.0 (8974) vs v3.0 (8916; mainline calls it "4.1").** In downstream `msm_csid_config()`, for
  `hw_version < 0x30000000`:
  * `CORE_CTRL_0` gets `(0xF << 10)` (error-check enables).
  * `CORE_CTRL_1` (PHY select at bit 17, plus 0xF) is not written.

  The CSIPHY-to-CSID routing is done only by the CSIPHY clock mux (`csiphyN_clk_mux`), which mainline already programs.
  Implemented as `csid_ops_4_0`. Everything else (RST_CMD 0x00c / 0x7FFF, CID LUT 0x010, CID_n_CFG 0x020, IRQ
  0x060-0x068, reset-done bit 11) is assumed identical. **UNVERIFIED (from memory).**
* CSID test generator (TG_CTRL 0x0a0, TG_VC_CFG 0x0a4, TG_DT_n 0x0ac): assumed identical to 8916. **UNVERIFIED.** If
  the TG produces no frames, suspect this first.
* CSIPHY: mainline 2ph-1-0 register offsets (LNn_CFG2/3, GLBL_RESET 0x140, PWR_CFG 0x144, HW_VERSION 0x188, IRQ
  0x18c/0x1ac/0x1cc, T_INIT 0x1ec, T_WAKEUP 0x1f4) match what I remember of downstream CSIPHY v2.0. 8974 has 3 PHYs
  (8916 has 2). Downstream 8974pro "CSIPHY v2.2" may want extra lane-config writes. **UNVERIFIED.**
* ISPIF: 4 CSIDs, so 4 lines. Same register layout as 8916/8x96.

## Verified vs assumed

Verified from sources in this tree or the Passport DT:

* CCI: `cci@fda0c000`, GIC SPI 50 edge, clocks `CAMSS_TOP_AHB_CLK` / `CAMSS_CCI_CCI_AHB_CLK` / `CAMSS_CCI_CCI_CLK`, two buses
  (gpio19/20, gpio21/22). It is already in mainline `qcom-msm8974.dtsi` and in the Passport `v03.dts` (disabled).
* All MMCC clock IDs used (`include/dt-bindings/clock/qcom,mmcc-msm8974.h`), `CAMSS_VFE_GDSC`, and the frequency tables:
  * CSI 100/200 MHz
  * PHY timer 100/200 MHz
  * VFE up to 400 MHz (465 needs MMPLL3)
  * MCLK table including 24 MHz
  * CCI 19.2 MHz
* Interconnect IDs `MNOC_MAS_VFE` and `BIMC_SLV_EBI_CH0` (`drivers/interconnect/qcom/msm8974.c`).
* MCLK pin functions `cam_mclk0..3` = gpio15..18 (`pinctrl-msm8x74.c`).
* PM8941 L2 = 1.2 V and L12 = 1.8 V, both always-on in the Passport DT.
* VBIF register offsets: consistent with the A3xx GPU VBIF (`registers/adreno/a3xx.xml`) and camss's 8939
  `VBIF_FIXED_SORT_EN` = 0x30.
* Supporting (but not proof): MSM8916 CAMSS uses the same offsets inside its camera block (0x1b0ac00 PHY0, 0x1b00030
  mux, 0x1b08000 CSID0, 0x1b0a000 ISPIF, 0x1b00020 csi_clk_mux, 0x1b10000 VFE0, 0x1b0c000 CCI). It also uses the
  **same GIC SPI numbers** (CSIPHY 78/79, CSID 51/52, ISPIF 55, VFE0 57). CCI 0xfda0c000 / SPI 50 on 8974 follows the
  same pattern.

**UNVERIFIED, from memory of the downstream msm8974 camera dtsi or extrapolated:**

| Item | Value used |
|---|---|
| CSIPHY0/1/2 base | 0xfda0ac00 / 0xfda0b000 / 0xfda0b400 (0x200 each) |
| CSIPHY0/1/2 clock-mux | 0xfda00030 / 0xfda00038 / **0xfda00040 (extrapolated)** |
| CSID0..3 | 0xfda08000 + 0x400*n (0x100 each) |
| ISPIF / csi_clk_mux | 0xfda0a000 (0x500) / 0xfda00020 (0x10) |
| VFE0 | 0xfda10000 (0x1000) |
| VBIF | 0xfda40000 (0x200), shared with VFE1 |
| IRQs (GIC SPI, edge rising) | CSIPHY 78/79/80, CSID 51/52/53/54, ISPIF 55, VFE0 57 |
| vdda supply | pm8941_l2 (1.2 V); downstream may have used L12 |
| VFE QoS, VBIF values, CSID v2.0 CORE_CTRL, CSID TG offsets, UB size | see the tables above |
| Interconnect bandwidth | 500/800 MB/s, a guess. 13 MP RAW10 at 30 fps is ~490 MB/s. |
| Sensor wiring (DT fragment) | IMX135 on CSIPHY0 4-lane / MCLK0 / CCI0 at 0x10; A2030 on CSIPHY1 1-lane / MCLK1 / CCI1 at 0x36: **all guesses** |

## Riskiest assumptions

1. **CSID v2.0 programming** (CORE_CTRL_0 bits [13:10], no CORE_CTRL_1, TG offsets). If it's wrong, the CSID decodes
   nothing or the TG is silent. The bring-up order below isolates it.
2. **Buffers without IOMMU.** These need physically contiguous CMA. The Passport config has `CONFIG_CMA_SIZE_MBYTES=64`.
   One 4208x3120 RAW10 frame is ~16.4 MB, so 3 buffers (~49 MB) at full resolution won't fit next to display/GPU
   allocations. Start at small sizes; use `cma=160M` or a reserved CMA pool before full-res capture. Describing the
   camera SMMU via the Passport `qcom_iommu` changes is the alternative, but its address, SIDs, IRQs and secure-ID are
   unknown.
3. **Register bases and IRQs** (table above). They are probably right given the 8916 parity, but a wrong base means an
   AHB hang on first access. CSIPHY2's mux at 0xfda00040 is the weakest.
4. **VBIF table, QoS, `vfe_ocmemnoc` clock.** Wrong VBIF values can stall AXI writes. To test without them, drop
   `vfe0_vbif` from `reg`/`reg-names`; the driver then skips the VBIF.
5. **Sensor side.** There is no mainline IMX135 or A2030 driver. Rails, reset GPIOs, MCLK, CSIPHY and lane mapping are
   unknown. The Passport's SPMI write gate (`spmi-pmic-arb.c`) will block any camera LDO writes it doesn't allow.
   The BB10 libs in `~/passport-root/cam` (`libCameraPlatform_asic_BF.so`, `cfg-windermere.so`, the sensor `.so`s) hold
   the platform tables (`CameraPlatform_GetMIPIPortID`, `CameraSensorGetI2cMaster`, MCLK config) and the sensor init
   sequences, as data. They are the best source for wiring and register tables (not yet extracted).

## Build

Exact commands (in the `passport-kbuild:trixie` container; `/work/linux` and `/work/build-m3` untouched):

```
git -C /work/linux worktree add /work/linux-camss HEAD
git -C /work/linux diff | git -C /work/linux-camss apply
mkdir -p /work/build-camss && cp /work/build-m3/.config /work/build-camss/
cd /work/linux-camss
scripts/config --file /work/build-camss/.config -m MEDIA_SUPPORT -e MEDIA_SUPPORT_FILTER \
  -e MEDIA_CAMERA_SUPPORT -e MEDIA_PLATFORM_SUPPORT -d MEDIA_ANALOG_TV_SUPPORT -d MEDIA_DIGITAL_TV_SUPPORT \
  -d MEDIA_RADIO_SUPPORT -d MEDIA_SDR_SUPPORT -d MEDIA_TEST_SUPPORT -d MEDIA_USB_SUPPORT -d MEDIA_PCI_SUPPORT \
  -m VIDEO_DEV -e V4L_PLATFORM_DRIVERS -m VIDEO_QCOM_CAMSS -m I2C_QCOM_CCI
make O=/work/build-camss ARCH=arm LLVM=1 olddefconfig
make O=/work/build-camss ARCH=arm LLVM=1 -j8 W=1 zImage modules
make O=/work/build-camss ARCH=arm LLVM=1 W=1 drivers/media/platform/qcom/camss/ C=0   # camss-only W=1 rebuild
make O=/work/build-camss ARCH=arm LLVM=1 qcom/qcom-msm8974-lge-nexus5-hammerhead.dtb   # dtsi node check
```

The config change against `build-m3` adds only media/V4L2/vb2 options (all `=m`, or bools inside the media core) and
`I2C_QCOM_CCI=m`. Nothing built into vmlinux changes.

Result (2026-12-12):

* Full `zImage modules` build at W=1: exit 0.
* Clean W=1 rebuild of `drivers/media/platform/qcom/camss/`: **0 warnings, 0 errors**. modpost is clean.
* `qcom-camss.ko` (4.9 MB, unstripped) has `alias of:N*T*Cqcom,msm8974-camss`, and `i2c-qcom-cci.ko` is built. vermagic is
  `7.3.8-passport-ge82b94abbad0-dirty SMP preempt mod_unload modversions ARMv7 p2v8`.
* `qcom-msm8974-lge-nexus5-hammerhead.dtb` (dtsi with the new camss node) and a throwaway
  msm8974pro + `camss-passport.dtsi` test dtb both compile at W=1. The only warnings are pre-existing efuse, DSI and
  PWM ones; none come from camss or cci.
* `dt_binding_check` was not run because dtschema is not installed in the container. The YAML parses, and its counts
  match the node: 30 clocks, 14 regs, 9 IRQs.
* `git apply --check` of the patch against `/work/linux` (with its uncommitted edits) passes. It was only checked, not
  applied.

## Bring-up order on hardware

Keep everything disabled in the first boot with the new DT, and check that nothing regresses. Then go step by step.
Load modules by hand (`modprobe`), never at boot, so a hang is easy to attribute. Don't poke CAMSS registers with
`devmem` unless the camss clocks and `camss_vfe` GDSC are on; an unclocked AHB access hangs the SoC.

1. **CCI alone.** Set `&cci { status = "okay"; }`, then `modprobe i2c-qcom-cci`.
   * Expect two adapters (`i2cdetect -l`: "Qualcomm-CCI").
   * With no sensor powered, a read such as `i2ctransfer -y N w2@0x10 0x00 0x16 r2` should fail quickly with a NACK
     (-ENXIO / -EIO), not time out. A quick NACK proves the clocks, pins and IRQ 50 work.
   * Then power one sensor for a test: temporary DT with `regulator-always-on` rails, a gpio-hog on reset, and MCLK
     enabled by a consumer. Read the chip ID: IMX135 reg 0x0016/0x0017 = 0x0135. This confirms the CCI bus number,
     I2C address and rails.
2. **CAMSS probe, no sensor.** Enable `&camss` with an empty `ports` node, then `modprobe qcom-camss`.
   * Expect `/dev/media0` and v4l-subdevs for msm_csiphy0-2, msm_csid0-3, msm_ispif0-3 and msm_vfe0_*.
   * Turn on dynamic debug (`echo 'module qcom_camss +p' > /sys/kernel/debug/dynamic_debug/control`) before the
     first stream, to see the HW versions:
     * CSID should read 0x2000xxxx (v2.0). 0x3000xxxx would mean the CSID 4.1 path is right after all.
     * VFE should read 0x1001001A/B.
     * The CSIPHY version should be readable.
   * Any hang here means a bad base address or a missing clock or GDSC.
3. **CSID test pattern generator → ISPIF → VFE RDI0.** This needs no sensor or CSIPHY. The 2-phase CSIPHY has no
   pattern generator; the CSID TG is the only one.
   ```
   media-ctl -d /dev/media0 -p        # confirm entity names
   v4l2-ctl -d /dev/v4l-subdev<msm_csid0> -c test_pattern=9   # "Color bars"
   media-ctl -d /dev/media0 -l '"msm_csid0":1->"msm_ispif0":0[1],"msm_ispif0":1->"msm_vfe0_rdi0":0[1]'
   media-ctl -d /dev/media0 -V '"msm_csid0":1[fmt:SRGGB10_1X10/640x480],"msm_ispif0":1[fmt:SRGGB10_1X10/640x480],"msm_vfe0_rdi0":0[fmt:SRGGB10_1X10/640x480]'
   yavta -B capture-mplane -c10 -n3 -f SRGGB10P -s 640x480 /dev/video0 -F
   ```
   * Start at 640x480 (CMA). Frames with color bars prove CSID, ISPIF, VFE, VBIF, IRQs, buffers and bandwidth.
   * If nothing arrives:
     * Check the CSID TG offsets / CORE_CTRL (risk 1).
     * Check the ISPIF/VFE IRQs (`/proc/interrupts`).
     * Try without `vfe0_vbif`.
4. **Real sensor.** Needs a sensor driver: IMX135 (a new driver; init tables from the BB10 sensor lib or other
   downstream trees) and A2030.
   * Wire the endpoints (`camss-passport.dtsi`) and start with the rear sensor: RAW10, all 4 lanes, low resolution.
   * Link `msm_csiphy0 -> msm_csid0 -> msm_ispif0 -> msm_vfe0_rdi0`.
   * CSIPHY problems show up as CSID IRQ / CRC / ECC errors, or no SOF. Check the lane order (`data-lanes`), the
     settle count (`link-frequencies` must match the sensor mode) and `vdda`.
   * PIX path (VFE scaling/YUV) last.
