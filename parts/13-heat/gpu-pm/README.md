# Adreno 330 GPU Runtime PM & Interconnect Scaling (`gpu-pm`)

Follow-up for item #4 in `passport-android/parts/13-heat/IDLE-POWER-CANDIDATES.md`.
These three patches address the ~60–110 mA GPU/bus power leak on the BlackBerry Passport (`MSM8974PRO-AC`, Adreno 330) by scaling BIMC/OCMEM interconnect bandwidth with the GPU OPP, dropping those interconnect votes to `0` on suspend, adding Adreno 330 runtime-suspend stability fixes from postmarketOS-aligned MSM8974 mainline trees, and switching `init.passport.rc` from `power/control = on` to `auto` (`autosuspend_delay_ms = 250`).

## Kernel Base & Apply Order

- **Kernel baseline:** `upstream/passport-kernel` (`e82b94abb`, Linux 7.3.8) **plus** the 7 v0.3 commits in `passport-android/parts/09-v03/` (`01-dc0c41dc.patch` through `07-ca72f28d.patch`, i.e., the `zImage-5` source).
  - Specifically, `01-drm-msm-a3xx-scale-and-drop-icc-bw.patch` expects `03-3a70e146.patch` (which patched `a3xx_gpu.c` with `a3xx_gpu_clock_show`, `a3xx_debugfs_init`, and `RBBM_PERFCTR_PWR_1_LO`), and `02-a330-runtime-suspend-stability.patch` applies cleanly on top of `01` and `parts/09-v03/01-dc0c41dc.patch` (`mmcc-msm8974.c`).
- **Apply order:**
  1. `01-drm-msm-a3xx-scale-and-drop-icc-bw.patch` (to the kernel tree, `-p1`)
  2. `02-a330-runtime-suspend-stability.patch` (to the kernel tree, `-p1`)
  3. `03-init-passport-gpu-runtime-pm.patch` (to `passport-android`, `-p1`, **after** validating runtime suspend via sysfs in Stage B below)

Verified on this Mac with `patch --dry-run -p1 --fuzz=0` against the `e82b94abb` + `parts/09-v03` baseline and `init.passport.rc`: all three patches apply with zero fuzz and zero offset.

---

## What Each Patch Does

### 1. [`01-drm-msm-a3xx-scale-and-drop-icc-bw.patch`](01-drm-msm-a3xx-scale-and-drop-icc-bw.patch)
- **`drivers/gpu/drm/msm/adreno/a3xx_gpu.h`**: Adds `struct icc_path *icc_path`, `struct icc_path *ocmem_icc_path`, and `unsigned long cur_rate` to `struct a3xx_gpu`.
- **`drivers/gpu/drm/msm/adreno/a3xx_gpu.c`**:
  - Saves `icc_path` (`gfx-mem` -> BIMC) and `ocmem_icc_path` (`ocmem` -> OCMEMNOC) on `a3xx_gpu` instead of discarding them in `a3xx_gpu_init()`.
  - Adds `a3xx_set_icc_bw(a3xx_gpu, rate)` (`peak_bw = rate ? Bps_to_icc(rate) * 8 : 0`).
  - Implements `.gpu_set_freq = a3xx_gpu_set_freq`: called by `msm_devfreq_target()`, stores `cur_rate`, and when `!suspended` sets both the OPP rate and proportional `gfx-mem`/`ocmem` interconnect bandwidth:
    - `27 MHz` -> `216 MB/s` (`peak_bw = 216000` kBps) instead of pinning `4.62 GB/s`
    - `200 MHz` -> `1.60 GB/s` (`1600000` kBps)
    - `578 MHz` (via `parts/02-boot-glue/dts-patches/03-gpu-578mhz.patch`) -> `4.62 GB/s` (`4624000` kBps) when busy
  - Updates `a3xx_pm_suspend()` to zero both `icc_path` and `ocmem_icc_path` after `msm_gpu_pm_suspend()` succeeds, and adds `a3xx_pm_resume()` (`.pm_resume = a3xx_pm_resume`) to restore `cur_rate` before `msm_gpu_pm_resume()` (rolling back to `0` on failure).
- **Result:** Keeps 578 MHz peak bandwidth under 3D load while eliminating the ~4.62 GB/s BIMC/OCMEMNOC pin at idle and during runtime suspend.

### 2. [`02-a330-runtime-suspend-stability.patch`](02-a330-runtime-suspend-stability.patch)
Combines the Adreno 330 runtime-suspend stability fixes from the MSM8974 mainline ports cloned in `~/passport-root/harvest/src/` (see `passport-android/docs/harvest/msm8974-ports.md`):

| Change | Kernel Files | Source & Attribution | Why It Helps Runtime Suspend |
|---|---|---|---|
| Keep GPU internal memories powered across `oxili_gdsc` collapse (`RETAIN_MEM_OFF`, `BIT(10)`) | `drivers/clk/qcom/{gdsc.h,gdsc.c,mmcc-msm8974.c}` | `MahanHD/postmarketos-amami` (commit `8251987`), `patches/0109-clk-qcom-mmcc-msm8974-keep-the-gpu-memories-on-while-collapsed.patch` (MahanHD) | Mirrors downstream Sony `qcom,retain-mem` + `qcom,retain-periph` on `oxili_gdsc` (`0x4024`); prevents `gdsc_disable()` from clearing `FORCE_MEM_CORE_ON`/`FORCE_MEM_PERIPH_ON` on `oxili_gfx3d_clk` across every collapse. |
| Safe `a3xx_soft_reset()` in `a3xx_hw_init()` with devfreq busy-counter re-baseline | `drivers/gpu/drm/msm/adreno/a3xx_gpu.c` | `MahanHD/postmarketos-amami` (commit `8251987`), `patches/0111-drm-msm-a3xx-soft-reset-the-gpu-in-hw-init.patch` (MahanHD; mirrors downstream kgsl `_adreno_start()`) | Soft-resets stale state whenever the GPU resumes after `gdsc` stayed up (e.g. while `gpu_iommu` was still active). Re-baselines `devfreq.busy_cycles` under `df->lock` because `03-3a70e146.patch` reads `RBBM_PERFCTR_PWR_1_LO`, which `RBBM_SW_RESET` zeroes (avoiding unsigned underflow + `WARN_ON(busy_time > ~0LU)`). Preserves Passport's `a3xx_recover()` + `a3xx_power_cycle()`. |
| kgsl submission framing (UCHE invalidate on ctx switch + HLSQ context rollover) & clear `cur_ctx_seqno` on `hw_init()` | `drivers/gpu/drm/msm/adreno/a3xx_gpu.c` | `MahanHD/postmarketos-amami` (`8251987`), `patches/0108-drm-msm-a3xx-frame-submissions-the-way-kgsl-does.patch` (MahanHD) & `RobLymm/xperia-sirius-linux` (`2e57ac2`), `drivers/gpu/0037-drm-msm-a3xx-forget-the-loaded-context-when-the-gpu-i.patch` (Rob Watson) | Invalidates UCHE (`0x00000000` / `0x90000000`) on context change/first submit after resume, emits the dummy `CP_SET_CONSTANT` (`HLSQ_CL_KERNEL_GROUP_RATIO(0)`) rollover packet after `CACHE_FLUSH_TS`, and zeroes `rb[i]->cur_ctx_seqno` in `a3xx_hw_init()` so multi-client restores (`surfaceflinger` + app) are never skipped after a power cycle/reset. |
| Report A3XX RBBM/CP/UCHE error IRQs in `a3xx_irq()` | `drivers/gpu/drm/msm/adreno/a3xx_gpu.c` | `MahanHD/postmarketos-amami` (`8251987`), `patches/0107-drm-msm-a3xx-report-the-gpu-s-error-interrupts.patch` (MahanHD; mirrors downstream kgsl `a3xx_err_callback()`) | Decodes AHB bus errors (clearing `RBBM_AHB_CMD BIT(3)`), ATB overflows, CP opcode/T0/reserved-bit/protect/HW faults, and UCHE OOB errors instead of silently ignoring them until hangcheck fires. |

**Why `postmarketos-amami` `0110` (`arm-smmu-qcom.c` BFB reset) is not included:** Passport uses `drivers/iommu/arm/arm-smmu/qcom_iommu.c`, whose `qcom_iommu_resume()` (`qcom_iommu.c:1102-1121`) already runs `qcom_iommu_glb_program()` (which writes `blackberry,bfb-regs`) and `qcom_iommu_cb_restore()` on every runtime resume.

### 3. [`03-init-passport-gpu-runtime-pm.patch`](03-init-passport-gpu-runtime-pm.patch)
- **`parts/04-android-tree/device/blackberry/passport/rootdir/etc/init.passport.rc`**:
  - Changes `/sys/devices/platform/soc/fdb00000.gpu/power/autosuspend_delay_ms` from `3000` to `250`.
  - Changes `/sys/devices/platform/soc/fdb00000.gpu/power/control` from `on` to `auto`.

---

## How to Test on the Phone (Staged, Reversible)

Keep `zImage-5` as the immediate rollback kernel on BB10 before booting a kernel built with Patches `01` and `02`.

### Stage A — Boot new kernel with existing `init.passport.rc` (`control = on`)
1. Build a new kernel (`zImage-6`) from `upstream/passport-kernel` (`e82b94abb`) + `parts/09-v03/01..07.patch` + `01-drm-msm-a3xx-scale-and-drop-icc-bw.patch` + `02-a330-runtime-suspend-stability.patch`.
2. Boot Android **before** applying Patch `03` (`fdb00000.gpu/power/control` still `on`).
3. Verify OPP-based interconnect scaling is working even while `control = on`:
   - Read `/sys/devices/platform/soc/fdb00000.gpu/devfreq/fdb00000.gpu/cur_freq`
   - Read `/sys/kernel/debug/interconnect/interconnect_summary` (`fdb00000.gpu` entries under `bimc` / `ocmemnoc`): at idle (`27000000` Hz if `gpu_clamp_to_idle` is active, or `200000000` Hz), `peak_bw` should no longer be pinned at `4624000` (`4.62 GB/s`).
   - Check `dmesg` for any `WARN` in `msm_devfreq_get_dev_status`, IOMMU fault, or GPU hang.

### Stage B — Enable runtime suspend live via sysfs (no `vendor.img` edit yet)
1. On the running phone as root:
   ```sh
   echo 250 > /sys/devices/platform/soc/fdb00000.gpu/power/autosuspend_delay_ms
   echo auto > /sys/devices/platform/soc/fdb00000.gpu/power/control
   ```
   (Revert immediately with `echo on > /sys/devices/platform/soc/fdb00000.gpu/power/control` if needed.)
2. **Verify suspension & zeroed bus votes with screen off (Wait > 1 s):**
   - `/sys/devices/platform/soc/fdb00000.gpu/power/runtime_status` -> `suspended`
   - `/sys/devices/platform/soc/fdb00000.gpu/power/runtime_suspended_time` -> monotonically increasing
   - `/sys/kernel/debug/interconnect/interconnect_summary` -> `fdb00000.gpu` votes `0` on `bimc` and `ocmemnoc`
   - `/sys/kernel/debug/pm_genpd/pm_genpd_summary` -> `oxili` and `oxilicx` show `off` when GPU + `fdb18000.iommu` are both suspended
   - `/sys/kernel/debug/clk/clk_summary` -> `oxili_gfx3d_clk` enable count = `0` when suspended
   - `/sys/class/power_supply/max170xx_battery/current_now` -> compare screen-off mA draw before vs after (`control=on` -> `control=auto`)
3. **Stress-test runtime suspend/resume transitions:**
   - Alternate between two GL clients (e.g., Android launcher / SurfaceFlinger + Chrome / YouTube / `glmark2`), pausing 1–3 s between draws (> 250 ms `autosuspend_delay_ms`) and cycling screen off/on.
   - Check `dmesg` after soak testing for zero occurrences of: `RBBM |`, `CP |`, `UCHE:`, `gpu hw init failed`, `hangcheck`, PMIC IRQ trap, or RPM ack timeouts.

### Stage C — Persist in `init.passport.rc`
Once Stage B survives screen-off idle and interactive graphics stress without lockups or RPM wedges, apply `03-init-passport-gpu-runtime-pm.patch` to `init.passport.rc` and rebuild/update `/vendor`.

---

## Risks & What Is Not Verified

### Risks
1. **Historical Passport SoC/RPM wedge under GPU runtime suspend:** Upstream `passport-gpu-on.conf` noted that running with GPU runtime PM enabled previously wedged the phone around ~3 minutes (PMIC IRQ trap, then RPM ack timeouts). While Patch `02` closes the known Adreno 330 GDSC/soft-reset/context-restore gaps, Stage B live sysfs testing is mandatory before making `control=auto` permanent in `init.passport.rc`.
2. **`qcom_iommu` vs `oxilicx_gdsc` interaction:** `gpu_iommu` shares `OXILICX_GDSC` and replays `cb_save` / `glb` in `qcom_iommu_resume()`. If an IOMMU runtime suspend/resume race drops bank state before `a3xx_hw_init()`, page faults would appear immediately in `dmesg`.
3. **Devfreq idle clamp vs `enable_clk()`:** `msm_gpu.c:enable_clk()` briefly asks for `gpu->fast_rate` on `pm_resume` before `devfreq` scales down, and `a3xx_pm_resume()` votes `cur_rate ? : gpu->fast_rate`. That is safe for both clocks and interconnect, though `cur_rate` assumes `opp` changes pass through `msm_devfreq_target()`.
4. **Retention leakage tradeoff (`RETAIN_MEM_OFF`):** Keeping GPU memory arrays retained across `oxili_gdsc` collapse costs a small static retention leakage (typically ~1–2 mA) compared to unretained collapse, in exchange for preventing corruption on resume.
5. **OCMEM clocks still held separately:** Patch `01` drops the GPU's `ocmem` interconnect bandwidth vote to `0` on suspend, but `drivers/soc/qcom/ocmem.c` still holds `ocmemgx_clk` and `ocmemcx_ocmemnoc_clk` enabled from probe (item #9 in `IDLE-POWER-CANDIDATES.md`).

### Not Verified Yet
- Neither kernel compilation nor execution on the phone was run (work was restricted strictly to this Mac).
- Only clean zero-fuzz application of all three patches against the `e82b94abb` + `parts/09-v03` files and `init.passport.rc`, plus XML register definitions in `a3xx.xml` and `msm_gpu` API signatures, were verified locally.
