# MSM8974 Idle Power Candidates (BlackBerry Passport, ~480 mA Screen-Off -> <100 mA)

Analysis done on the Mac only (read-only audit of `c51.dts`, `merged-base.config`, mainline Linux
7.3.8 Passport kernel sources, `init.passport.rc`, `parts/13-heat/`, `parts/16-heat/`, downstream
MSM8974 `ref-wseries` 3.4/3.10 references, and mainline MSM8974 `postmarketos-amami` /
`xperia-sirius-linux` power measurements). Nothing was run on the phone or network; nothing below
is verified on this phone unless explicitly noted as already logged.

## Power Budget Anchor (Why Screen-Off Is ~480 mA)

Measured MSM8974 mainline reference (`postmarketos-amami`, unplugged PM8941 IADC, Linux 6.16):
- Screen-off **awake idle** (all 4 cores `cpu-spc`, GPU runtime-suspended, unused GDSCs off): **~246–252 mA** (~214 mA un-collapsed SoC + ~31 mA Wi-Fi without power save + ~0.7 mA ADSP).
- **`s2idle` suspended** (userspace frozen, peripherals suspended, all 4 cores `cpu-spc`, L2 still ON): **~156 mA** (**−92 mA** vs awake screen-off).
- **`deep` (`CPU PC` + `L2_ON`)**: **~156 mA** (**0 mA** saved over `s2idle` because RPM never switches to the sleep set while L2 stays on).
- Downstream 3.4/3.10 **full SoC collapse** (`L2_OFF` + MPM + RPM sleep sets + XO shutdown + `VDD_MIN`): **<10 mA**.

Passport's ~480 mA screen-off idle splits into two halves:
1. **~220–240 mA of Passport-specific awake-idle waste** above a clean mainline MSM8974 baseline
   (GPU pinned `power/control=on` + 578 MHz BIMC vote, `pd_ignore_unused` + unmodeled BB10 RPM
   regulators/modem/display, `passport-no-suspend`, Core 0 WFI-only + `schedutil` 2.19 GHz spikes
   lifting the shared `pm8841_s5` rail + 800 mV gate floor, `qthermal` shell polling, OCMEM clk).
2. **~240 mA of MSM8974 mainline suspend / deep-sleep gap** (`s2idle` saves ~90–140 mA; full
   `L2_OFF` + MPM + RPM sleep set + XO shutdown + `VDD_MIN` saves the remaining ~140–150 mA).

*Note on overlapping estimates:* Individual candidate ranges below reflect the draw controlled by
each mechanism; fixing upstream gates (e.g. `s2idle` + `L2_OFF` + RPM sleep sets) subsumes parts
of lower-level awake-idle items, so the sum of ranges exceeds 480 mA.

---

## Ranked Candidates (by Likely mA Saved)

### 1. RPM Sleep Sets & Votes (`VDD_DIG`/`CX`, `VDD_MEM`/`MX`, XO Shutdown, `VDD_MIN`) — **~140–180 mA** *(requires #4 L2 PC + #9 MPM)*

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream drops RPM active votes to separate **RPM sleep-set votes** when the last core + L2
    enter RPM-assisted power collapse: `VDD_CX` and `VDD_MX` drop to retention/min corners,
    19.2 MHz XO shuts down, and SoC enters `VDD_MIN` (<10 mA total).
  - On our Passport kernel 7.3.8: `CONFIG_QCOM_SMD_RPM=y`, `CONFIG_QCOM_RPMPD=y`,
    `CONFIG_QCOM_CLK_SMD_RPM=y`, and `CONFIG_QCOM_RPM_MASTER_STATS=y` are built in, **but**:
    1. `qcom_smd-regulator.c` **never sends `QCOM_SMD_RPM_SLEEP_STATE` votes** — every PM8941/PM8841
       RPM regulator stays at its active-set enable/voltage in the sleep set.
    2. `drivers/pmdomain/qcom/rpmpd.c` (`msm8974_rpmpds`) models `VDDCX`/`VDDCX_AO`/`VDDGFX` but
       **omits `VDDMX`**, and **zero enabled devices** in `c51.dts` attach to `rpmpd` (only disabled
       remoteprocs do).
    3. Mainline ARM32 Qualcomm registers **no `platform_suspend_ops`** (`suspend_set_ops()` absent)
       and never executes the L2/APCS SAW RPM-handshake sequence, so APSS never signals sleep entry
       to the RPM (`apss_master_stats` stays at 0 shutdowns; XO and `VDD_MIN` never trigger).
- **How to check on the running phone**:
  - `/sys/kernel/debug/qcom_stats/rpm_master_stats` (or `/sys/kernel/debug/rpm_master_stats` — check `APSS`/`MPSS` `Shutdown count` and `Accumulated duration`; expect `APSS` = 0).
  - `/sys/kernel/debug/qcom_stats/rpm_stats` (check `vmin` and `xo` sleep counts/durations; expect 0).
  - `/sys/kernel/debug/pm_genpd/pm_genpd_summary` (check `cx`/`cx_ao`/`gfx` corner levels and attached devices).
- **What a fix looks like**:
  - **Driver**: (a) Add `QCOM_SMD_RPM_SLEEP_STATE` support (sleep-set disable/LPM/voltage) to
    `drivers/regulator/qcom_smd-regulator.c`; (b) add `MSM8974_VDDMX` / `MSM8974_VDDMX_AO` to
    `drivers/pmdomain/qcom/rpmpd.c`; (c) wire APSS consumers (`gpu`, `mdss`, `mmcc`, `sdhc`, `krait`)
    to active-only (`*_AO` / `*_A_CLK`) RPM domains/clocks where appropriate so sleep sets drop to 0;
    (d) implement `platform_suspend_ops` + L2/APCS SAW RPM-assisted collapse (see #4 & #9; high
    complexity — `postmarketos-amami` `0082`/`0084` still hung on TZ `L2_OFF` handshake).

---

### 2. Android System Suspend (`SystemSuspend`, Wakelocks, `s2idle`) — **~90–140 mA** *(reachable on mainline 7.3 without `L2_OFF`)*

- **Downstream 3.4/3.10 vs mainline 7.3 / LineageOS 19.1 here**:
  - Android 12L does **not** use legacy kernel `/sys/power/autosleep` (`CONFIG_PM_AUTOSLEEP`);
    `PowerManagerService` drives userspace `SystemSuspend`, which waits for userspace wakelocks = 0,
    reads `/sys/power/wakeup_count` (blocking on kernel wakeup sources), and writes `mem` to
    `/sys/power/state` (entering `s2idle` on mainline MSM8974 — freezing userspace, suspending
    peripherals, and parking idle CPUs). On `postmarketos-amami`, `s2idle` alone cut idle from
    248 mA to 156 mA (−92 mA); on Android with background timers/`system_server`/GMS, savings are
    larger (~90–140 mA).
  - Blocked on Passport at **four** points:
    1. `init.passport.rc:38` writes `passport-no-suspend` to `/sys/power/wake_lock` permanently.
    2. `CONFIG_PM_USERSPACE_AUTOSLEEP` is not set (and `CONFIG_PM_WAKELOCKS_LIMIT=100`, `_GC=y` vs GKI `0`/`n`).
    3. `passport-handoff.c` arms a **180 s userspace deadman** (`passport-alive` pings every 15 s) —
       freezing userspace in `s2idle` triggers a forced reset to BB10 after ~180–280 s!
    4. Display DPMS off breaks panel wake (`def_screen_off_timeout=2147483647`), and the dead power
       key means another verified wake IRQ (keypad/touch/GPIO) is mandatory before removing the lock.
- **How to check on the running phone**:
  - `/sys/power/state` and `/sys/power/mem_sleep` (expect `freeze mem` and `[s2idle]`).
  - `/sys/power/wake_lock` (shows `passport-no-suspend`) and `/sys/power/wakeup_count`.
  - `/sys/power/suspend_stats/{success,fail,failed_freeze,failed_suspend,last_failed_dev,last_failed_errno}`.
  - `/sys/kernel/debug/wakeup_sources` (or `/sys/class/wakeup/wakeup*/{name,active_count,total_time_ms}`).
  - Android: `dumpsys power` (`mWakefulness`, `mAutoSuspend`, active Wake Locks), `dumpsys deviceidle`, `dumpsys suspend_control_internal`.
- **What a fix looks like**:
  - **Kconfig (`android.config`)**: `CONFIG_PM_USERSPACE_AUTOSLEEP=y`, `CONFIG_PM_WAKELOCKS=y`,
    `CONFIG_PM_WAKELOCKS_LIMIT=0`, `# CONFIG_PM_WAKELOCKS_GC is not set`.
  - **Driver (`passport-handoff.c`)**: Add a `PM_SUSPEND_PREPARE` / `PM_POST_SUSPEND` notifier that
    pauses the `ph_alive` userspace deadman while suspended (keeping the kernel PMIC/TZ watchdog
    pet timers running on CPU0).
  - **DT / Wakeup**: Verify a working GIC/SPMI wake source (e.g. `pm8941-keypad` or touch/lid GPIO
    with `wakeup-source`), fix panel DPMS wake (or use `/sys/bus/mipi-dsi/devices/*.0/doze`), and
    ensure GPU runtime suspend no longer wedges.
  - **Android (`init.passport.rc` + overlay)**: Remove `write /sys/power/wake_lock passport-no-suspend`,
    restore `def_screen_off_timeout` (e.g. `60000`), add `<bool name="config_enableAutoPowerModes">true</bool>`
    (Doze) and `power_profile.xml`.

---

### 3. Regulators Left On (Unmodeled BB10 RPM Rails, `pd_ignore_unused`, Camera/Sensors/Audio/Modem/Display Rails) — **~50–120 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream declares all PM8941/PM8841 SMPS and LDO rails so `regulator_late_cleanup` and driver
    runtime PM power down camera, sensor, audio, touchpad, USB, and unused display rails when idle,
    and gates unused GDSCs (`VENUS_GDSC`, `CAMSS_*`, `MDSS_GDSC`).
  - On Passport `c51.dts`:
    1. **`bootargs` sets `pd_ignore_unused`**: `genpd_power_off_unused()` never turns off GDSCs
       left powered by BB10 (Venus, CAMSS, etc.).
    2. **Unmodeled BB10-inherited RPM regulators**: `c51.dts` only declares **8** regulators total
       (6 marked `regulator-always-on`: `pm8941_s3` 1.8 V IO/Wi-Fi, `pm8941_l22` panel/touch,
       `pm8941_l2` DSI `vdda`, `pm8941_l12` DSI `vddio`, `pm8841_s5` Krait rail, dummy `vreg_wlan`;
       only `l13`/`l21` microSD are switchable). Dozens of PM8941/PM8841 RPM rails that BB10 voted
       ON (touchpad `l19`/`l23`, camera LDOs `l3`/`l17`/`l23`/`lvs2`, sensor `l17`/`lvs1`, audio
       WCD9320 `LDO_H`/codec supplies, eMMC, USB PHY, NFC/haptics) are **absent from DT**, so Linux
       never drops BB10's active RPM votes!
    3. **BB10's modem (MPSS) stays booted and powered** (`protected-clocks` keeps `GCC_MSS_CFG_AHB_CLK`
       and `GCC_MSS_Q6_BIMC_AXI_CLK` on; modem rails are never managed by Linux).
    4. **Display rails (`l2`, `l12`, `l22`)** are marked `regulator-always-on` because dropping them
       broke panel wake; with screen off, display/DSI/WLED rails still draw power unless DPMS/doze
       gates them.
- **How to check on the running phone**:
  - `/sys/kernel/debug/regulator/regulator_summary` (shows the few Linux-known regulators, their `use_cnt`, and voltages).
  - `/sys/kernel/debug/pm_genpd/pm_genpd_summary` (check which GDSCs show `on` with 0 active devices due to `pd_ignore_unused`).
  - `/proc/cmdline` (confirms `pd_ignore_unused`).
  - **To see BB10-inherited unmodeled PM8941/PM8841 rails** (read-only SPMI register check via `debugfs` `regmap` if enabled, e.g. `/sys/kernel/debug/regmap/spmi*/registers`, reading PMIC LDO/SMPS `EN_CTL` `0x46` bits): reveals rails ON in hardware that don't even appear in `regulator_summary`.
- **What a fix looks like**:
  - **DT (`bootargs`)**: Drop `pd_ignore_unused` once modem/display dependencies are explicitly claimed by drivers.
  - **DT (`rpm-requests` PM8941/PM8841 regulators)**: Declare the remaining PM8941/PM8841 RPM
    regulators (camera, sensors, audio, unused peripherals) **without** `regulator-always-on`, so
    `regulator_late_cleanup` sends RPM `enable=0` votes for unused rails while active drivers
    (`camss`, `wcd9320`, sensors, touchpad) claim their supplies cleanly via runtime PM. (Keep
    `regulator-always-on` ONLY on rails verified required for hand-off/modem/touchpad stability;
    never disable rails feeding the live BB10 modem or eMMC without testing.)
  - **Display**: Fix panel TE recovery across CRTC disable/enable (or wire panel `doze` mode) so
    `pm8941_l2`/`l12`/`l22` can be removed from `always-on` when blanked.

---

### 4. GPU Pinned `power/control=on` + Static High Bus/Interconnect Votes (`BIMC`/`SNOC`/`CNOC`/`MMSSNOC`/`OCMEMNOC`) — **~60–110 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream runtime-suspends Adreno 330 (`OXILICX_GDSC` off) within ~64 ms of idle and uses
    `msm_bus` + `cpubw_hwmon` + `msm-adreno-tz` to scale BIMC/SNOC/CNOC/MMSSNOC/OCMEMNOC bandwidth
    down to floor at idle.
  - On Passport right now, **three things compound**:
    1. `init.passport.rc:42-43` writes `autosuspend_delay_ms 3000` **and** `power/control on` to
       `/sys/devices/platform/soc/fdb00000.gpu/power/`, keeping `OXILICX_GDSC`, GPU SMMU clocks,
       and the GPU core clock (stuck at BB10's **450 MHz** because RPM ignores `gfx3d` rate changes)
       powered **100% of the time** even with screen off.
    2. `drivers/gpu/drm/msm/adreno/a3xx_gpu.c:696-697` votes `Bps_to_icc(gpu->fast_rate) * 8` onto
       `gfx-mem` (`bimc`) and `ocmem` (`ocmemnoc`) **once at init into local variables** and never
       scales or releases them. With `03-gpu-578mhz.patch`, this permanently pins **4.62 GB/s** on
       BIMC (~50 mA penalty documented in `passport-gpu.dtsi`).
    3. `mdp5_kms.c:808` holds a static `mdp0-mem` interconnect vote while display is up; `icc-smd-rpm`
       defaults to `QCOM_ICC_TAG_ALWAYS` (active + sleep buckets); `pnoc` has `keep_alive = true`;
       and any unprobed interconnect consumer leaves `state_synced = 0`, pinning boot floor rates.
- **How to check on the running phone**:
  - `/sys/devices/platform/soc/fdb00000.gpu/power/{control,runtime_status,runtime_active_time,autosuspend_delay_ms}` (expect `control=on`, `runtime_status=active`).
  - `/sys/kernel/debug/interconnect/interconnect_summary` (check `fdb00000.gpu` and `fd900000.mdp` `avg_bw`/`peak_bw` on `bimc`, `mmssnoc`, `ocmemnoc`).
  - `/sys/devices/platform/soc/*.interconnect/state_synced` (every NoC must report `1`).
  - `/sys/kernel/debug/clk/clk_summary` (check `bimc_clk`, `snoc_clk`, `cnoc_clk`, `pnoc_clk`, `mmss_mmssnoc_axi_clk`, `oxili_gfx3d_clk`, `oxili_gmem_clk`).
- **What a fix looks like**:
  - **Driver (`drivers/gpu/drm/msm/adreno/a3xx_gpu.c`)**: Store `icc_path` and `ocmem_icc_path` on
    `struct msm_gpu`, scale bandwidth with `devfreq` OPP (not static `fast_rate * 8`), and call
    `icc_set_bw(..., 0, 0)` in `a3xx_pm_suspend()` / restore in `a3xx_pm_resume()`.
  - **Driver / DT (GPU runtime suspend stability)**: Port `postmarketos-amami`'s Adreno 330
    stability fixes (`RETAIN_MEM_OFF` / `qcom,retain-mem` + `qcom,retain-periph` on `oxili_gdsc`,
    soft-reset/hw_init fixes) so `init.passport.rc` can drop `power/control on` back to `auto`
    (with e.g. 200–500 ms `autosuspend_delay_ms`) without lockups. Also drop `03-gpu-578mhz.patch`
    if dynamic BW scaling isn't in place yet (or cap idle vote to 27 MHz OPP).
  - **Interconnect**: Ensure all NoCs reach `state_synced=1` and drop MDP5 BW on blank/doze.

---

### 5. CPU0 WFI-Only + `schedutil` 2.19 GHz Spikes + Shared `pm8841_s5` 800 mV Floor + `qthermal` Polling — **~40–90 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream enables standalone PC (`cpu-spc`) on **all 4 cores including CPU0**, uses `interactive`
    (`hispeed_freq=1190 MHz`, `go_hispeed_load=99`, `target_loads="85 1500M:90 1800M:70"`), `mpdecision`
    core hotplugging, `msm_thermal` in-kernel polling, and CPR closed-loop voltage scaling down to
    ~725–750 mV at 300 MHz.
  - On Passport right now:
    1. **Core 0 stays in WFI only**: `cpuidle-qcom-spm.c` forces `cpu0_spc=0` on `"blackberry,passport"`
       (because CPU0 SPC was seen to wedge RPM SMD, and `passport-handoff` pins its 1 s PMIC pet
       timer on CPU0). Core 0 burns active leakage + clock-tree power continuously.
    2. **Shared rail amplification (`pm8841_s5`)**: All 4 Krait cores share one rail (800–985 mV).
       Untuned `schedutil` jumps any waking core straight to **2.19 GHz** on tiny Android ticks/wakups,
       yanking the **entire 4-core rail** to **985 mV** (increasing static leakage on CPU0 + L2 + all
       awake cores by >50% during every micro-burst).
    3. **800 mV SPMI write-gate floor**: `drivers/spmi/spmi-pmic-arb.c` clamps `pm8841_s5` writes to
       `800–985 mV` (`sel 0xa0..0xc5`), +50 mV above PVS14's factory 300 MHz OPP (**750 mV**), and
       `CONFIG_QCOM_CPR` is off.
    4. **Userspace `qthermal` shell loop** (`parts/13-heat/README.md`): On boot 67 burned **30–90%
       of one CPU core** at 960 MHz (`dt-trip70.py` kernel `step_wise` throttling not yet staged).
- **How to check on the running phone**:
  - `/sys/devices/system/cpu/cpu{0..3}/cpuidle/state{0,1}/{name,disable,usage,time}` (confirms `cpu0` `state1` `usage=0`).
  - `/sys/module/cpuidle_qcom_spm/parameters/cpu0_spc` (expect `0`).
  - `/sys/devices/system/cpu/cpu{0..3}/cpufreq/{scaling_governor,scaling_cur_freq,related_cpus,stats/time_in_state}` (verify `related_cpus` is 1 CPU per policy — never `0 1 2 3` — and check % time spent at 2188.8 MHz while screen off!).
  - `/sys/devices/system/cpu/cpufreq/policy*/schedutil/rate_limit_us` (check current `rate_limit_us`).
  - `/sys/kernel/debug/regulator/regulator_summary` (check `s5` live microvolts at idle: 800 mV vs 985 mV).
  - `top -n 1 -b | head -n 20` and `/proc/interrupts` (spot `qthermal`, `kx.klog`, or IRQ storms keeping CPU0 awake).
- **What a fix looks like**:
  - **Immediate zero-risk wins**:
    - Stage `parts/13-heat/dt-trip70.py` (`kx.qthermal=0`) to kill the userspace `qthermal` shell loop.
    - Drop `kx.klog=1` from non-debug bootargs (eliminates continuous `-o sync,dirsync` microSD writes).
    - Tune `schedutil` (`rate_limit_us` e.g. `10000`–`20000` us) or add a LineageOS Power HAL
      (`android.hardware.power-service.lineage-libperfmgr`) that caps `scaling_max_freq` (e.g.
      600–960 MHz) when screen is off (`DISPLAY_OFF` / `LOW_POWER` hint) so tiny loads never yank
      `pm8841_s5` to 985 mV!
    - Enable `CONFIG_CPU_IDLE_GOV_TEO=y` (better mobile idle residency prediction than `menu`).
  - **CPU0 SPC**: Investigate the RPM SMD wedge under `cpuidle_qcom_spm.cpu0_spc=1` (test after
    verifying `opp-shared` is NOT set on `cpu_opp_table`, per `amami/patches/0022`: shared cpufreq
    policy + `cpu-spc` was a major cause of core wedges on MSM8974!).
  - **Voltage floor**: Once stable, carefully test lowering `spmi-pmic-arb.c`'s `pm8841_s5` floor
    from 800 mV toward PVS14's factory 750 mV (`sel 0x96`) for 300 MHz (guarding against instability).

---

### 6. L2 Retention / GDHS / Power Collapse (and `saw_l2` Binding) — **~20–40 mA direct + mandatory enabler for #1 (~140+ mA)**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - While scaling the **L2 clock** alone has little effect on idle power (as already observed on the
    phone, since L2 static leakage at 800+ mV dominates dynamic clock power), downstream `lpm_levels`
    sets `enable_low_power/l2 = 4`, allowing the L2 SAW (`f9012000`, `qcom,msm8974-saw2-v2.1-l2`) to
    enter **L2 Retention (`cmd-ret`)**, **L2 GDHS (`cmd-gdhs`, globally distributed head switch)**,
    and **full L2 Power Collapse (`cmd-pc`)**.
  - In mainline 7.3.8: `c51.dts` has `power-manager@f9012000` (`qcom,msm8974-saw2-v2.1-l2`), **but
    `drivers/soc/qcom/spm.c` `spm_match_table[]` has NO entry for `qcom,msm8974-saw2-v2.1-l2`!**
    Thus `saw_l2` never binds, L2 stays powered 100% of the time, `qcom_pm_collapse()` always passes
    `QCOM_SCM_CPU_PWR_DOWN_L2_ON`, and APSS never notifies RPM to enter sleep sets.
  - Also note: mainline `krait-cc` leaves L2 pinned at boot's 1.73 GHz; once `rpmpd` is wired to
    `VDDCX_AO`, a 1.73 GHz L2 clock would require `SUPER_TURBO` CX corner unless L2 scales down to
    300–576 MHz (`SVS_SOC`) at idle (per `sirius/drivers/cpufreq/0015-0016`).
- **How to check on the running phone**:
  - `ls -l /sys/bus/platform/drivers/qcom_spm/` (expect only `f9089000`..`f90b9000` CPU SAWs bound; `f9012000` L2 SAW missing!).
  - `/sys/kernel/debug/clk/clk_summary` -> `kraitcc` / `hfpll_l2` (confirms L2 pinned at 1.728 GHz).
  - `/sys/kernel/debug/qcom_stats/rpm_master_stats` (`APSS` shutdown count = 0).
- **What a fix looks like**:
  - **Driver (`drivers/soc/qcom/spm.c`)**: Add `qcom,msm8974-saw2-v2.1-l2` to `spm_match_table[]`
    with downstream L2 SAW register config (`spm_cfg=0x14`, `spm_dly=0x3c102800`, `pmic_data[0]=0x02030080`,
    `pmic_data[1]=0x00030000`) and `RET`/`GDHS`/`PC` sequences (reference: `amami/patches/0072`).
  - **Caution**: Full `L2_OFF` requires GIC context save/restore, MPM (#9), CPU1–3 hotplug fix
    (`amami/patches/0079-0081`), and solving the TZ `QCOM_SCM_CPU_PWR_DOWN_L2_OFF` resume hang seen
    on `amami` (`0082`/`0084`). **L2 Retention / GDHS** (preserving L2 contents while cutting L2
    logic/clock) is a lower-risk intermediate target.

---

### 7. Clocks & Subsystems Left On (Modem, CE1, Wi-Fi NVRAM/PS, BT UART, SDHCI Polling) — **~20–60 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - `clk_ignore_unused` is **not** set on Passport (good: unused registered CCF clocks are gated).
  - **Clocks & subsystems explicitly kept on in Passport's DT/drivers**:
    1. **Modem (MPSS)**: `protected-clocks = <GCC_MSS_CFG_AHB_CLK GCC_MSS_Q6_BIMC_AXI_CLK>` keeps
       BB10's running modem alive; depending on whether the modem is in LTE/GSM idle DRX vs searching
       or stuck awake, MPSS can draw 15–50+ mA (note: disabling it breaks telephony; goal is ensuring
       MPSS enters its own RPM sleep).
    2. **Crypto Engine (`GCC_CE1_{AHB,AXI,CLK}`)**: Held permanently on by `passport-handoff` for TZ
       watchdog kicks every 240 s instead of only enabling around each kick.
    3. **Wi-Fi (`brcmfmac` BCM4339)**: `powersave` is on, but wrong NVRAM (`windermere3row_11`) gives
       weak RSSI (−77 to −86 dBm) causing higher TX retry/beacon-wake cost; also check whether
       `wlan0` stays associated/chatty during screen-off.
    4. **Bluetooth (`hci_bcm` on `blsp2_uart1`)**: Missing `device-wakeup-gpios` and `host-wakeup-gpios`
       in DT, preventing BCM4339 UART low-power sleep.
    5. **SDHCI (`sdhc_2` microSD)**: Uses `broken-cd` (1 Hz kernel polling timer waking a CPU every
       second); `passport-usbin` also polls SPMI every 1 s.
    6. **Display (`mdp5` / `dsi0`)**: Panel clock stays continuous unless `MIPI_DSI_CLOCK_NON_CONTINUOUS`
       and panel doze/blanking are active.
- **How to check on the running phone**:
  - `/sys/kernel/debug/clk/clk_summary` (filter for `enable_cnt > 0`: check `ce1`, `mss`, `oxili`, `ocmem`, `camss`, `mdss`, `blsp`, `sdcc`, `venus`, `bimc`/`snoc`/`cnoc`).
  - `/sys/kernel/debug/qcom_stats/rpm_master_stats` (check `MPSS` and `LPSS` shutdown counts — tells you if BB10's modem & ADSP are actually sleeping!).
  - `iw dev wlan0 get power_save` and `iw dev wlan0 link` (check RSSI & power_save).
  - `/proc/interrupts` (two snapshots 10 s apart with screen off: find every IRQ firing >1/s).
- **What a fix looks like**:
  - **Driver (`passport-handoff.c`)**: Gate `GCC_CE1_*` clocks on only around the 240 s TZ watchdog kick.
  - **DT (`c51.dts`)**: Add `device-wakeup-gpios` / `host-wakeup-gpios` to `blsp2_uart1` Bluetooth node;
    replace `broken-cd` on `sdhc_2` with card-detect GPIO if wired; add `MIPI_DSI_CLOCK_NON_CONTINUOUS`
    to panel driver; fix BCM4339 NVRAM/CLM for Passport retail variant (`parts/07-connectivity-power`).

---

### 8. Krait Retention Idle State (`PM_SLEEP_MODE_RET`) — **~10–30 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream `lpm_levels` defines a **Krait Retention** state (`cmd-ret`, 13-byte SAW2 sequence)
    between WFI (~0 us latency) and `cpu-spc` (2000 us `min-residency-us`). Retention clock-gates the
    core and drops core voltage while preserving CPU registers (no TZ warm-boot path needed, ~10–50 us
    exit latency).
  - Mainline `spm.c` (`spm_reg_8974_8084_cpu`) only implements `WFI` and `SPC`, and `c51.dts` only
    defines `cpu-spc`.
  - **Especially relevant on Passport**: Core 0 is currently banned from `cpu-spc` (WFI-only), and
    Android generates frequent <2 ms timer wakeups on Cores 1–3 that miss `cpu-spc`'s 2 ms residency.
    Krait retention gives Core 0 a real low-power idle state without invoking TZ/RPM SMD!
- **How to check on the running phone**:
  - `/sys/devices/system/cpu/cpu{0..3}/cpuidle/state*/{name,usage,time,residency}` (confirm only `WFI` and `cpu-spc` exist; inspect `WFI` time share on `cpu0` and `cpu1..3`).
- **What a fix looks like**:
  - **Driver (`drivers/soc/qcom/spm.c` + `drivers/cpuidle/cpuidle-qcom-spm.c`)**: Add `PM_SLEEP_MODE_RET`
    sequence (`cmd-ret` from downstream `msm8974.dtsi` `qcom,saw2-spm-cmd-ret`) to `spm_reg_8974_8084_cpu`
    and add a `qcom,idle-state-ret` handler in `cpuidle-qcom-spm.c`.
  - **DT (`c51.dts`)**: Add `cpu_ret` idle state (e.g. entry ~10 us, exit ~20 us, min-residency ~100 us)
    ahead of `cpu_spc` in `cpu-idle-states` on `cpu0..3`.

---

### 9. OCMEM Always-On Clocks & Macros — **~10–25 mA**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream `ocmem_sched` powers OCMEM macros into `OFF` or `RETENTION` and gates OCMEM clocks
    whenever Adreno 330 / Venus / ADSP are idle.
  - Mainline `drivers/soc/qcom/ocmem.c` enables `RPM_SMD_OCMEMGX_CLK` and `OCMEMCX_OCMEMNOC_CLK`
    permanently from `probe()` until `remove()`, `adreno_gpu.c:1170` allocates the 1 MiB GMEM region
    once at init (`CORE_ON`) and never releases/gates it, and mainline `ocmem.c` has a bitmask bug
    passing `BIT(client)` instead of `client` to `test_and_set_bit_lock()` (`amami/patches/0029`).
- **How to check on the running phone**:
  - `/sys/kernel/debug/clk/clk_summary` (check `rpm_smd_ocmemgx_clk` / `ocmemgx_clk` and `ocmemcx_ocmemnoc_clk` — expect `enable_cnt >= 1` even when GPU is idle).
  - `/sys/kernel/debug/interconnect/interconnect_summary` (check `ocmemnoc` active BW from `fdb00000.gpu`).
- **What a fix looks like**:
  - **Driver (`drivers/soc/qcom/ocmem.c` + `drivers/gpu/drm/msm/adreno/a3xx_gpu.c`)**: Port the
    `amami/patches/0029` bitmask fix, add runtime PM (or explicit `ocmem_suspend()`/`ocmem_resume()`
    hooks called from `a3xx_pm_suspend`/`resume`) to gate `core_clk`/`iface_clk` and transition OCMEM
    macros to `CLK_OFF` / `RETENTION` while GPU is suspended.

---

### 10. MPM Wakeup Controller (`qcom,mpm`) — **0 mA directly; mandatory enabler for #1 (~140–180 mA) and reliable #2 wakeups**

- **Downstream 3.4/3.10 vs mainline 7.3 here**:
  - Downstream `mpm-of` mirrors enabled wakeup interrupts (PMIC/SPMI, RTC, tsens, modem, 39 TLMM GPIOs)
    into `rpm_msg_ram` vMPM so the always-on MPM hardware can wake APSS when GIC powers down in deep
    sleep (`L2_OFF` / XO shutdown / `VDD_MIN`).
  - On Passport: **`CONFIG_QCOM_MPM` is not set**, `c51.dts` has no `apss_mpm` SRAM slice or `qcom,mpm`
    node, `irq-qcom-mpm.c` only flushes vMPM in a PSCI/genpd callback (never called on ARM32 MSM8974),
    and `pinctrl-msm8974.c` has no `wakeirq_map`.
- **How to check on the running phone**:
  - `ls /sys/bus/platform/drivers/qcom_mpm/` (absent today).
  - `grep -H . /sys/kernel/irq/*/{chip_name,hwirq,wakeup,actions} 2>/dev/null | grep -E 'spmi|tsens|mpm'` (currently parented directly to `GICv2`, not `mpm`).
- **What a fix looks like**:
  - **Kconfig**: `CONFIG_QCOM_MPM=y` (with `CONFIG_QCOM_APCS_IPC=y`).
  - **DT (`c51.dts` / `qcom-msm8974.dtsi`, verified on `postmarketos-amami` `patches/0073–0075`)**:
    - Under `rpm_msg_ram`: add `apss_mpm: sram@1d0 { reg = <0x1d0 0x30>; };` (**must be `0x30`**, not downstream's `0x1000`, to avoid overlapping `mpss_master_stats` at `0xb50`).
    - Add `mpm` node (`compatible = "qcom,mpm"`, `qcom,rpm-msg-ram = <&apss_mpm>`, `interrupts = <GIC_SPI 171 IRQ_TYPE_EDGE_RISING>`, `mboxes = <&apcs 1>`, `qcom,mpm-pin-count = <64>`, `qcom,mpm-pin-map = <2 184>, <47 133>, <50 140>, <53 72>, <62 190>;` — note SPI numbers, not downstream GIC hwirq = SPI+32).
    - Re-parent `spmi_bus` (`<&mpm 62 IRQ_TYPE_LEVEL_HIGH>`) and `tsens` (`<&mpm 2 IRQ_TYPE_LEVEL_HIGH>`).
  - **Driver (`drivers/irqchip/irq-qcom-mpm.c` & `pinctrl-msm8974.c`)**: Port `amami/patches/0076`
    (`syscore_ops.suspend` vMPM flush for non-PSCI ARM32); add TLMM `wakeup-parent = <&mpm>` +
    `wakeirq_map` if GPIO wakeups are needed across `L2_OFF`.

---

## Practical Order of Attack on This Phone (Best mA Saved per Effort/Risk)

1. **Quick awake-idle wins (~100–180 mA, low risk, no suspend needed)**:
   - Stage `dt-trip70.py` (`kx.qthermal=0`) and drop `kx.klog=1` from non-debug builds.
   - Fix `a3xx_gpu.c` static `578 MHz * 8` BIMC/OCMEM interconnect vote + enable GPU runtime suspend (`power/control=auto` after porting Adreno 330 stability patches) + gate OCMEM clocks on GPU suspend.
   - Drop `pd_ignore_unused` and audit/model BB10-inherited PM8941/PM8841 RPM regulators + `clk_summary` / `rpm_master_stats`.
   - Cap `schedutil` `scaling_max_freq` (or raise `rate_limit_us`) while screen is off so tiny loads don't lift the shared `pm8841_s5` rail to 985 mV; test `cpuidle_qcom_spm.cpu0_spc=1` (after confirming no `opp-shared`).
2. **Android `s2idle` suspend (~90–140 mA additional -> likely reaches <120–160 mA)**:
   - Pause `passport-handoff` userspace deadman during suspend; enable `CONFIG_PM_USERSPACE_AUTOSLEEP=y`; verify keypad/touch wake source + panel doze/DPMS wake; remove `passport-no-suspend` wakelock.
3. **True MSM8974 deep sleep (~140+ mA additional -> target <20–50 mA, high kernel effort)**:
   - Port MPM (`amami/0073–0076`), CPU1–3 hotplug (`0079–0081`), `qcom_smd-regulator.c` sleep-set votes, `VDDMX` in `rpmpd.c`, and L2 SAW `RET`/`GDHS`/`PC` + `platform_suspend_ops` (solving the TZ `L2_OFF` resume handshake).
