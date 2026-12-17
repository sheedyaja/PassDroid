# Venus hardware video decode on MSM8974: feasibility (Command Code study, 2026-12-17)

Not verified on the phone. Estimates are guesses from source reading.


**Verdict:** No mainline or community-fork Venus support for msm8974 exists, and the HFI/firmware generation gap is a large, unverified port — but I found **no proven hard stop**: the legacy IOMMU driver, Venus clocks/GDSC, OCMEM and interconnect drivers are already in this tree and enabled, and mainline carries a non-PAS firmware-boot path matching how downstream 3.4 loads Venus. Realistic **~10–20 person-weeks (guess)** with device + firmware, high uncertainty.

## 1. Mainline status (local root `upstream/passport-kernel/`, Linux 7.3.8, `Makefile:2-4`)

- Match table has **no msm8974**: `drivers/media/platform/qcom/venus/core.c:1233-1248` lists qcom,msm8916/8939/8996/8998/qcm2290/sc7180/sdm660/sdm845/sc7280/sm8250-venus only.
- HFI generations: enum 1XX/3XX/4XX/6XX, oldest = 1XX (`hfi_helper.h:559-564`). 1XX resources are msm8916/msm8939 with Venus 1.8 fw `qcom/venus-1.8/venus.mbn` (`core.c:736-754`, fwname :749; msm8939 :771-793). No older "OX"/0XX generation for 8974's block.
- Two boot paths (`firmware.c`): TrustZone PAS id 9 (`VENUS_PAS_ID` :24; `qcom_mdt_load`+`qcom_pas_auth_and_reset` :127-129,:239-240) and a **non-TZ** path — a `video-firmware` child sets `use_tz=false` (`firmware.c:305-317`), then `qcom_mdt_load_no_init` + `iommu_map(...IOVA 0...)` + direct ARM9 reset (`venus_boot_no_tz` :140-164; reset :28-55). In-tree users: sc7180 trogdor/idp, x1-el2 (`arch/arm64/boot/dts/qcom/sc7180-trogdor.dtsi:1005-1009`). Upstream torvalds/master `firmware.c` is identical [S7] — mainline, not a fork hack.
- Build: venus `depends on (ARCH_QCOM && ARM64 && IOMMU_API) || COMPILE_TEST` (`drivers/media/platform/qcom/venus/Kconfig:5`); Passport is 32-bit ARCH=arm (`README.passport.md:30`), and `CONFIG_VIDEO_QCOM_VENUS` is absent from `arch/arm/configs/passport_defconfig`.
- **Was 8974 ever proposed?** Not merged. The msm8974-mainline community fork's `qcom-msm8974-6.16.y` venus table also lacks 8974 [S1][S2]. Qualcomm's 2023 "iris" video PIL/HFI series targets newer IRIS/VPU hardware, not 8974 [S5]. No merged lore series found via web search (lore not exhaustively searched; postmarketOS wiki was behind an anti-bot page — no claim from it).

## 2. What 8974 Venus needs vs what the tree already has

Already present (local):
- **IOMMU — not a blocker.** Upstream legacy Qualcomm IOMMU driver `drivers/iommu/arm/arm-smmu/qcom_iommu.c`, compat `qcom,msm-iommu-v1`/`-v2` (main match :1139; ctx banks :918-919; binding `Documentation/devicetree/bindings/iommu/qcom,iommu.yaml:19-32`) [S7]; `CONFIG_QCOM_IOMMU=y` (passport_defconfig:218). Passport fork adds no-secure-id direct programming (`qcom_iommu.c:54-57`, :999-1006) and v7s short-descriptor quirks (:59-60, :411); DTS already runs GPU (`upstream/Blackberry-10-Linux-Passport/launcher/dts/passport-gpu.dtsi:17-46`, no secure-id) and MDP (`passport-display.dtsi:63-92`, secure-id) SMMUs this way. The separate old `drivers/iommu/msm_iommu.c:811-814` is apq8064-only (`CONFIG_MSM_IOMMU=y`, defconfig:216).
- **Clocks/GDSC:** venus0 ahb/axi/ocmemnoc/vcodec0 + `venus0_gdsc` + reset, `drivers/clk/qcom/mmcc-msm8974.c:2262,2278,2294,2311,2357,2499-2512`.
- **OCMEM:** `drivers/soc/qcom/ocmem.c:443` (`qcom,msm8974-ocmem`), `CONFIG_QCOM_OCMEM=y` (defconfig:227); nodes `qcom-msm8974.dtsi:1171,2208`.
- **Interconnect:** `drivers/interconnect/qcom/msm8974.c`, `CONFIG_INTERCONNECT_QCOM_MSM8974=y` (defconfig:261).
- **Reserved memory:** `venus_region` `qcom-msm8974.dtsi:214` (0x0f500000, 5 MB; `qcom-msm8974pro-blackberry-passport.dts:128-130`). Reference DT shape (msm8916): `msm8916.dtsi:1827-1839`.

Missing / risky:
- **No venus platform/DT node for 8974** — `qcom-msm8974.dtsi` has only the reserved-memory region; no `video-codec`, no venus SMMU context-bank/stream mapping (downstream 3.4 `qcom,vidc` + iommu-domains/msm-iommu-v1 dtsi is the reference [S6]). Venus uses several context banks vs GPU/MDP's one (firmware/non-secure/pixel/bitstream — exact set from downstream; guess).
- **HFI/firmware generation gap (biggest unknown).** Downstream 3.4 speaks "OX" HFI 1.x (`HFI_VIDEO_ARCH_OX=1`, `HFI_CMD_SYS_INIT=0x10001`, VDEC/VENC domain bases; `vidc_hfi_helper.h` [S6]); mainline 1XX was validated against newer Venus 1.8/msm8916. Command/property/buffer-requirement differences vs the older 8974 fw are likely (guess; no line-by-line diff).
- **Firmware image/format.** No 8974 image is referenced by mainline (oldest is venus-1.8; guess: none in linux-firmware). Downstream request_firmware loads a relocatable image into a large (~29 MB) region [S4]; mainline non-TZ expects MDT/ELF via `qcom_mdt_load_no_init` and caps image at 6 MB / uses the 5 MB region (`firmware.c:25,115`). Raw-vs-MDT and region sizing likely need adaptation (guess). 8974 PAS id 9 / secure context-bank availability is unverified; downstream 3.4 did not use PAS for Venus (request_firmware + direct reset [S4][S6]), so non-TZ is the plausible model (guess).
- OCMEM perf path optional; mainline 1xx uses `VIDC_RESOURCE_NONE` (`core.c:745`); DDR-only bring-up likely works but slower (guess).

## 3. Downstream reference

- LineageOS `android_kernel_oneplus_msm8974`, branch `cm-14.1` (msm-3.4): `drivers/media/platform/msm/vidc/` — **30 files, ~0.7 MB** (13 .c; largest `venus_hfi.c` 107 KB, `msm_vidc_common.c` 103 KB, `msm_venc.c` 87 KB, `msm_vdec.c` 55 KB) [S6]. CAF original: CodeAurora `kernel/msm` msm-3.4 `LA.BF.*` tags; LineageOS is the accessible mirror (also `android_kernel_samsung_msm8974`, `android_kernel_lge_hammerhead`). Public 8974 vendor trees are 3.4; an msm-3.10 8974 vidc tree was not found (guess: 3.10 came with 8994/8992).
- Old userspace was OpenMAX IL (`hardware/qcom/media`, `omx_vdec_msm8974.cpp`) [S8], not Codec2; not reusable with a mainline V4L2 driver.

## 4. Android 12 / Codec2 userspace

- AOSP `external/v4l2_codec2` is a Codec2 HAL over the kernel **stateful** V4L2 decoder/encoder API: service `android.hardware.media.c2@1.0-service-v4l2` + `libc2plugin_store`, components `c2.v4l2.avc/vp8/vp9.decoder` (+`.secure`) and encoders; needs kernel ≥5.3, gralloc/ION linear buffers, `/dev/video*` 0600 `media`, `media_codecs_c2.xml`, VINTF/sepolicy/ueventd entries [S3]. Its example seccomp lists arm32 syscalls (`_llseek`, `mmap2`, `getuid32`), so 32-bit builds are anticipated [S3].
- Mainline venus vdec is a stateful M2M decoder: vb2/m2m ioctls + `vidioc_decoder_cmd` + subscribe (`vdec.c:613-627`, m2m ops :1640, init :1723), dynamic-resolution formats (`vdec.c:56-110`), `event_seq_changed` (`hfi_msgs.c:22,243-244`), src-change check (`vdec.c:249,296`). The HAL should bind as on other mainline Qualcomm boards (db845c-class AOSP/ARC usage — guess, not re-verified).
- Integration: arm32 Kconfig, DT/firmware, `/dev/video*` + HAL + VINTF + media_codecs_c2.xml, gralloc/NV12/stride. A gralloc stride videofix already exists (`HANDOFF.md:307,311`); current SW decode is `c2.android.avc.decoder` (`parts/13-heat/README.md:367`). Medium effort, not a hard stop (guess).

## 5. Effort and blockers (ranges are guesses)

| Step | Work | Est. |
|---|---|---|
| A | venus DT node, SMMU context banks/stream map, reserved-mem/fw packaging, clocks/gdsc/icc; boot fw to HFI init (non-TZ or PAS) | 3–6 wk |
| B | match/resources/freq/reg tables, HFI 1xx↔8974-OX/buffer skew, first AVC decode session | 3–6 wk |
| C | arm32 Kconfig/build, v4l2_codec2 HAL + VINTF/sepolicy/ueventd, media_codecs_c2.xml, gralloc/NV12/stride | 2–4 wk |
| D | seek/flush/res-change, suspend/resume, OCMEM/icc bw, thermals, YouTube/CTS-ish validation | 2–4 wk |

Total **~10–20 person-weeks**, one experienced dev with device + firmware; high uncertainty (guess).

Blockers ranked:
1. **HFI/firmware generation + loading** — no match/fw image; raw-vs-MDT, region-size, and 8974 PAS/secure-CB unknowns. High risk; hard stop only if 8974 TZ requires Venus PAS auth `qcom_pas`/SCM cannot do — but downstream loads without PAS and mainline has the matching non-TZ path, so **no hard stop is proven**.
2. **Venus SMMU multi-CB/stream mapping** under msm-iommu-v1 (secure vs ns). Medium-high; driver works for GPU/MDP — not a hard stop.
3. **arm32 venus build dependency** (`Kconfig:5`). Low.
4. **Codec2/gralloc integration**. Medium; generic HAL + existing videofix — not a hard stop.
5. **Firmware redistribution/legal** and repo no-firmware rule (AGENTS.md rule 5): personal extraction only; never commit venus.mbn.

## 6. Cheaper alternatives (measured + guesses)

- Measured: SW AVC (`c2.android.avc.decoder`), **480p smooth; 720p60 lags**, CPUs 77–80 C, ~1 A, thermal caps 600–1267 MHz; Data-saver 480p is the applied fix (`parts/13-heat/README.md:366-370`). Thermal trip tuning targets throttle lag, not decode load/heat (`parts/13-heat/README.md:372-378`).
- Prefer **AVC/H.264 over VP9/AV1**: the NEON AVC SW path is lightest on Krait 400 (guess: libavc/Ittiam-style `c2.android.avc.decoder`; not verified in-tree). VP9 SW is heavier at equal resolution (guess ~1.3–2x CPU; no local benchmark); AV1/dav1d much heavier, not 720p+ viable on an 801 (guess). The YouTube Android app doesn't expose codec choice (guess); a browser + h264ify-class extension or AVC-preferring client is the usual lever. Gain: one quality step up and/or less heat, no new capability.
- Cap to 30 fps / avoid 60 fps (720p30 borderline, guess); 480p is the proven smooth point.
- Custom `-mcpu`/`-O3`/NEON media builds: speculative single-digit % (guess), not worth LineageOS divergence; dav1d does not help.
- Only Venus HW offload removes the CPU/heat wall; downstream Venus targets 1080p-class H.264 (guess; confirm caps in [S6]/[S8]).

## Sources
- [S1] msm8974-mainline/linux fork — https://github.com/msm8974-mainline/linux
- [S2] fork venus core.c (qcom-msm8974-6.16.y, no 8974 match) — https://github.com/msm8974-mainline/linux/blob/qcom-msm8974-6.16.y/drivers/media/platform/qcom/venus/core.c
- [S3] AOSP external/v4l2_codec2 — https://android.googlesource.com/platform/external/v4l2_codec2/
- [S4] Qualcomm Multimedia Video Debug Guide (relocatable Venus fw, ~29 MB, KitKat request_firmware) — https://archive.org/download/qualcomm_202304/80-NU339-1_B.pdf
- [S5] lkml iris video PIL/HFI series (2023, newer hardware) — https://lkml.iu.edu/hypermail/linux/kernel/2307.3/07687.html
- [S6] LineageOS android_kernel_oneplus_msm8974 cm-14.1 vidc driver + HFI header — https://github.com/LineageOS/android_kernel_oneplus_msm8974/tree/cm-14.1/drivers/media/platform/msm/vidc ; https://raw.githubusercontent.com/LineageOS/android_kernel_oneplus_msm8974/cm-14.1/drivers/media/platform/msm/vidc/vidc_hfi_helper.h
- [S7] upstream qcom_iommu.c / venus firmware.c (torvalds/master) — https://raw.githubusercontent.com/torvalds/linux/master/drivers/iommu/arm/arm-smmu/qcom_iommu.c ; https://raw.githubusercontent.com/torvalds/linux/master/drivers/media/platform/qcom/venus/firmware.c
- [S8] downstream OMX userspace omx_vdec_msm8974.cpp — https://android.googlesource.com/platform/hardware/qcom/media/+/61f5b8c8352611acbe13c449687cf1c40c0d76a3/mm-video-v4l2/vidc/vdec/src/omx_vdec_msm8974.cpp
