# Lune Pass, detailed study (2026-12-22)

Second, complete pass over the Lune clone (all 19 kernel patches). It replaces nothing: the short first study is `lune-pass.md`.

## Checked again after the study

Checked in source: patches 0004, 0005 (wiring note), 0007, 0012, 0021, 0025, the dead-man and early-reset launcher code,
and the reset notes. 0007 and 0012 have the same changed lines as our copies. Not checked again: the other rows.

**Correction to Part C, items 1 and 2 (GPU bus vote): expect a small saving, not a medium one.**
- The interconnect takes the highest peak vote. The display votes 1.6 GB/s, so the bus vote cannot go below that with the
  screen on. During video the GPU runs at 200 MHz (boot 93). So item 1 lowers the vote from 4.6 to 3.6 GB/s, and item 2
  lowers it from 4.6 to 1.6 GB/s.
- We measured the 4.6 to 1.6 GB/s step on boot 88, screen off: 364 to 337 mA, that is 27 mA or about 0.1 W (gauge noise
  +-20 mA). The 51 mA figure also includes the display vote going to 0.
- Video uses 3.4 to 3.9 W. If the step saves the same during video, it gives about 3 %. It does not solve the heat. The
  saving under video load was not measured and can be larger.
- Item 2 also brings back bus requests per clock step. That method hung our phone (boot 91). Lune's hold-off is a fix for
  the same fault, but it is not tested on our phone.


Lune Pass clone: commit aa9851a. Source reading only. Nothing was run on a phone. No network.
Marks: **[C]** = confirmed in source or in a project document. **[G]** = guess or inference.

Path prefixes:
- `L:` = the Lune clone. `LP:` = `L:build/kernel/patches/`.
- `A:` = `passport-android/`. `K:` = `passport-android/upstream/passport-kernel/` (our base tree).

"Our tree" means `K:` + `A:parts/09-v03` + `A:parts/13-heat/gpu-pm` (busvote) + `A:parts/13-heat/bv4`. The daily setting is bv4 with
`passport_l2.enable=0` (`A:parts/13-heat/bv4/README.md`). The phone was not checked. **[G]** that this is what runs now.

---

# Part A. Inventory

## A.1 Kernel patches (19)

Totals: 2 SAME, 3 DIFFERENT, 14 MISSING.

| Patch | What it changes (file, mechanism, values) | Problem, as Lune states it | Ours |
|---|---|---|---|
| 0001 slimbus: bring up on QMI service | `LP:0001` (`qcom-ngd-ctrl.c`): schedules `ngd_up_work` from the QMI new-server callback; adds an `enabled` flag. **[C]** | SLIMbus does not come up when the ADSP service appears late (audio). | **MISSING** in `K:drivers/slimbus/qcom-ngd-ctrl.c` (only schedule at :1483). We build the same driver out of tree (`A:parts/08-audio/slim/Makefile:3`). I did not see this change there. **[G]** not needed by our route. |
| 0002 apq8096: back-end format | `LP:0002:22-24,40`: `be_bits` (default 24) and `be_rate` (48/96/192 kHz) module parameters. **[C]** | Sample format of the codec link. | **MISSING** (`K:sound/soc/qcom/apq8096.c:23` fixed 48000). We use our own card driver `A:parts/08-audio/next/passport-snd.c`. |
| 0003 slimbus: remove channels on disable | `LP:0003:16,79`: adds `disable_stream`. **[C]** | A channel left defined blocks a later format change. | **MISSING**. Audio only. |
| 0004 a3xx: scale bandwidth with devfreq | `LP:0004:83-84,116`: bus vote = OPP rate x 8 for gfx and OCMEM; 0 on suspend; idle clamp to lowest OPP; monotonic busy counter. **[C]** | Vote fixed at top rate cost about 50 mA at idle; busy counter went backwards. | **DIFFERENT**. Ours: busvote3 keeps the vote fixed at the top rate while the GPU is powered and 0 when off (`A:parts/13-heat/README.md:362-365`, `gpu-pm/04-06`). The busy counter comes from `A:parts/09-v03/03-3a70e146.patch`. |
| 0005 max17042: presence, status, cycles | `LP:0005:27,63`: `blackberry,battery-always-present`; status from AvgCurrent; Cycles in 1 % steps. No temperature change. **[C]** | STATUS.Bst always says "absent"; status flaps under load. | **DIFFERENT**. `A:parts/01-kernel-config/patches/max17042-present.patch` forces present=1 only. Status and cycles are not patched (`K:drivers/power/supply/max17042_battery.c:449`). |
| 0006 interconnect: CPU to DDR links | `LP:0006:13-33`: gives `mas_ampss_m0/m1` a link to `slv_ebi_ch0`. **[C]** | Without it a CPU bandwidth path is not found and cpufreq defers. | **MISSING** (`K:drivers/interconnect/qcom/msm8974.c:184-190` has no links). Only needed with CPU bandwidth votes. |
| 0007 passport-l2 | `LP:0007:66-78,126-127,186`: L2 HFPLL follows the fastest CPU (300 MHz to 300, 600 to 499.2, 883.2 to 576, 1190.4 to 1036.8, max 1728); PRECHANGE when slower, POSTCHANGE when faster; `late_initcall_sync`; `passport_l2.enable=0`. **[C]** | L2 stayed at 1728 MHz while the shared rail went down with the CPU. | **SAME** (`A:parts/13-heat/bv4/01-*.patch`, identical hunks). But we turn it off: `passport_l2.enable=0`. |
| 0008 SPMI gate: keyboard backlight | `LP:0008:17`: opens 0xe2e5 and 0xe440-0xe747. **[C]** | The write gate blocks the backlight. | **MISSING** (`K:drivers/spmi/spmi-pmic-arb.c:634` allows only 0x4a46; `09-v03/06` adds charger and RTC only). |
| 0009 SPMI gate: RGB LED | `LP:0009:17-25`: 0xd045-0xd047, 0xb040-0xb0c8, LPG 5-7. **[C]** | Notification LED. | **MISSING**. |
| 0010 hci_bcm: DT address | `LP:0010:8-9`: uses `local-bd-address` from the DT. **[C]** | Keep the BB10 Bluetooth address. | **MISSING** (`K:drivers/bluetooth/hci_bcm.c:647` sets the quirk on one path only). Not heat or resets. |
| 0011 brcmfmac host-wake suspend | `LP:0011:17,104,219`: DT `brcm,wowl-host-wake`; PM_MAX; packet filters; keep-alive 30 s; delayed resume. **[C]** | Wi-Fi must stay joined in sleep and wake the phone. | **MISSING**. Note: `keep-power-in-suspend` is already in our dtb (`A:upstream/Blackberry-10-Linux-Passport/launcher/dts/mk-dtb.sh:55`). |
| 0012 icc-rpm: skip unchanged bandwidth | `LP:0012:20`: does not send a value that the RPM already holds. **[C]** | Resends flooded the RPM until it stopped reading; the phone reset. | **SAME** (`A:parts/13-heat/bv4/02-*.patch`, identical hunks). `09-v03/02` is a different, extra change. |
| 0013 slimbus probe race | `LP:0013:3-52`: `ready` flag against the QMI callback. **[C]** | Race at probe. | **MISSING**. Audio only. |
| 0020 camss for MSM8974 | `LP:0020`: camss 8974 resources, CSIPHY, CSID, ISPIF, VFE; CMA buffers without IOMMU. **[C]** | Rear camera. Lune: ISPIF still forwards nothing (`L:docs/hardware-notes.md:49-52`). | **DIFFERENT**. We have our own larger port (`A:parts/13-camera/camss/camss-msm8974.patch`, 977 lines against 623). I did not compare them line by line. |
| 0021 mmcc: MCLK M/N width | `LP:0021:11-35`: `.mnd_width = 8` on `mclk0..3_clk_src`; without it 24 MHz runs at 120 MHz. **[C]** | Camera sensor clock is 5 times too fast. | **MISSING** (`K:drivers/clk/qcom/mmcc-msm8974.c:679-729` has no `mnd_width`; not in our camss patch). Check for camera work. |
| 0022 sdhci-msm: no boot partitions | `LP:0022:10`: `blackberry,no-boot-partitions`. **[C]** | Do not expose eMMC boot areas. | **MISSING**. We do not use the eMMC. |
| 0023 apq8096: capture 16 bit / 48 kHz | `LP:0023:23-26`. **[C]** | 24-bit capture gives noise. | **MISSING** as a patch. Our capture link is already 48 kHz 16 bit mono (`A:parts/08-audio/STATUS-2026-12-12.md`, `passport-snd.c`). |
| 0024 SPMI gate: vibrator | `LP:0024:18-19`: 0xc041, 0xc046 (bit 7 only). **[C]** | Vibrator. | **MISSING**. |
| 0025 a3xx: no RPM flood | `LP:0025:41,64-99,156`: bus vote up at once, down after 500 ms; idle clamp after 300 ms, not 1 ms. **[C]** | Bursts of short GPU work froze the whole SoC. | **MISSING** (`K:drivers/gpu/drm/msm/msm_gpu_devfreq.c:373` still 1 ms). busvote3 avoids the per-step vote by a different method. |

## A.2 Device tree

`diff` of `L:build/dts` against `A:upstream/.../launcher/dts`: `passport-display.dtsi`, `passport-battery.dtsi` and the thermal
trips are the same files or values. So Lune has no other display, charger or thermal answer. **[C]**

| Item | Lune | Ours |
|---|---|---|
| CPU voltages | `speed1-pvs10` and `pvs12` rows (`L:build/dts/krait-8974.dtsi:24-40`). 960 MHz: 810 mV; 1728: 915; 2188.8: 985. **[C]** | `speed1-pvs14`, 40-50 mV higher (`A:parts/02-boot-glue/dts-patches/01-*`). Do not copy theirs. **[C]** |
| CPU to DDR vote per OPP | 1600000 kB/s (300-600 MHz), 2400000 (768-1574), up to 6400000 at 2188.8 (`krait-8974.dtsi:46-60,156-193`). **[C]** | None. |
| Trips | 108 C to state 10, 110 C to state 12, critical 115 C; 75 C trip has no map (`krait-8974.dtsi:293-330`). **[C]** | Stricter: 80 C to states 2..6, 90 C to 6..10, battery 45/48 C (`A:parts/13-heat/dt-trip-soft.py`, `dt-batt-warm.py`), ceiling 1728 MHz (`init.passport.rc`, `on boot`). **[C]** |
| Battery zone | 77 C to state 12, critical 80 C, polling 60 s / 15 s (`passport-battery.dtsi:17-57`). **[C]** | Same file, plus our 45/48 C caps. |
| GPU | OPPs 27/200/320/450 MHz; `#cooling-cells = <2>` (`passport-gpu.dtsi`). I saw no GPU cooling map. **[C]** / **[G]** | 27/200/578 MHz (`dts-patches/03-gpu-578mhz.patch`). |
| Display rails | L22, L2, L12 always on; removing this gave `pp done time out` (`passport-display.dtsi:30-43`). WLED `keep-boot-config`, current limit 25 (:144-146). **[C]** | Same file. |
| Camera, audio dtsi | `passport-camera.dtsi`, `passport-audio.dtsi` (only in Lune). **[C]** | Our own modules and camera DT in `A:parts/08-audio`, `parts/13-camera`. |
| Modem | Disabled, and no Linux claim on its clocks. **[C]** | Kept alive with `protected-clocks` (`dts-patches/02-*`). |
| CoreSight | All trace blocks disabled (`...passport.dts:446-460`). **[C]** | Same lines in the upstream board file (:384-394). |

## A.3 Kernel config

| Option | Lune | Ours (`A:parts/01-kernel-config/results/merged-base.config`) |
|---|---|---|
| Tick | HZ_250 (`L:build/kernel/passport-perf.config:14`) | HZ=100 (:490) |
| LRU_GEN | on (:10-11), `min_ttl_ms` 1000 | off (:911) |
| DEVFREQ_THERMAL | on (`passport-audio.config:25`) | off (:3418) |
| Debug info | none (`passport-perf.config:18`) | on (:6528) |
| zram | lz4 | zram on, 512 MB (`A:parts/03-card-layout/fstab.passport`) |
| L2 scale | on (`passport-audio.config:32`) | on in bv4, off by command line |
| Other | PCI, MTD, ATA, DPU, MDP4, DP, HDMI, other SoC clocks off | PCI, MTD, DPU on |

The check is against the base config file. **[G]** that the bv4 build config has the same values.

## A.4 Launcher, init, services

| Item | Lune | Ours |
|---|---|---|
| Settle time after BB10 boot | 60 s (`L:build/launcher/lunepass-helper.sh:18,105`) | 60 s (`A:parts/08-launcher/linux-helper.sh`) |
| Failed-start report | mark file; "did not get through" if BB10 is back within 210 s (`lunepass-helper.sh:80-99`) | not present in our helper |
| Go script | dry run only with `--dry`; `usbmgr` kill loop up to 4 tries; 1 s not 2 s before backlight (`L:build/launcher/build.py:107-121`) | upstream `linux-go.sh` behaviour, retries on content mismatch |
| Dead-man | off (`L:build/launcher/init:35-36`) | armed, 180 s (`A:parts/02-boot-glue/init-wrapper:53-98`) |
| Governor | `performance` in init, `schedutil` after the desktop (`init:21`, `rootfs/boot/root-fast.sh:37-39`) | `schedutil` default |
| Wi-Fi power save | off, for throughput (`rootfs/wifi/20-passport-wifi-powersave.conf:2-5`) | on by default (`A:parts/07-connectivity-power/WIFI-2026-12-12.md:23`) |
| Suspend hook | `rootfs/wifi/passport-wowlan.sleep` and `.service` | none; wake lock holds the phone awake (`init.passport.rc:38`) |
| Trim | masks update timers and unused GNOME daemons (`rootfs/perf/lunepass-trim.sh`) | not applicable to Android |
| Side keys | 30/50 ms poll on a freezable work queue (`L:build/sidekeys/passport-sidekeys.c:81-91`) | our own input modules |
| USB | device mode as modules, loaded only when a mode is chosen (`L:rootfs/usb/passport-usb`, `L:build/usb`) | no USB device mode |
| eMMC, sensors, audio, BT DAC, Chromium | own services | not relevant to heat or resets |

## A.5 Documents

Read: `README.md`, all `docs/*.md`, `build/inputs/README.md`, `apps/chromium/README.md`.
Main facts are in `docs/hardware-notes.md` and `docs/install.md`. See Part B.

Not read in full (not about power or resets): the WCD9320 codec source, the downstream reference sources, `imx135.c`,
parts of the USB, Bluetooth DAC and eMMC scripts, and the Chromium scripts.

---

# Part B. Focused questions

## B1. Heat under load

**Thermals and caps.** Lune is not stricter than us. It has trips at 108 C and 110 C, critical 115 C, and battery 77 C / 80 C
(`L:build/dts/krait-8974.dtsi:293-330`, `passport-battery.dtsi:17-57`). Our 80 C, 90 C and 45/48 C steps are far earlier. A
comment says Lune's normal throttling is a user-space controller. **[C]** No CPU frequency cap in the clone; top is 2188.8 MHz
(`L:docs/hardware-notes.md:30`). Governor: `performance` at boot, then `schedutil` (`L:build/launcher/init:21`,
`rootfs/boot/root-fast.sh:37-39`). **[C]**

**CPU voltages (PVS).** Lune uses pvs10 values (`krait-8974.dtsi:24-40`). Our phone is pvs14. Their comment records two hangs
with the pvs10 undervolt while L2 stayed at 1728 MHz; they say L2 is the likely cause, not proven. **[C]**

**L2.** Patch 0007 (row above). We have it but it is off. Our bv5 test with a fixed 499 MHz L2 saved no measurable power
(`A:parts/13-heat/bv5/README.md:33-36`). **[C]**

**DDR and bus votes.** This is the clearest difference.
- CPU: Lune raises the DDR vote with the CPU clock (0006 + OPP table). This raises power under load. It is for speed. **[C]**
- GPU: Lune votes OPP rate x 8: 27 MHz gives 216 MB/s, 450 MHz gives 3.6 GB/s; the vote falls 500 ms late (`LP:0004`,
  `LP:0025:41`). We vote the **top** rate x 8 all the time that the GPU is powered. Our top OPP is 578 MHz, so about 4.6 GB/s
  during video and UI (`A:parts/13-heat/README.md:362-365`). **[C]**
- Our 578 MHz point is not a real core clock. `mmss_gfx3d_clk_src` has 200, 320 and 450 MHz (`A:parts/09-v03/01-*.patch:113-116`).
  So 578 only raises the bus vote. **[C]** Lune's top point is 450 MHz (`L:build/dts/passport-gpu.dtsi`). **[C]**
- Lune measured about 50 mA at idle for the fixed 578 MHz vote (`LP:0004`). We measured about 51 mA (boot 88,
  `A:docs/research/whole-chip-sleep.md` item 3). The saving during video is not measured. **[G]**

**Awake-state power: clock gating, rails, idle.**

| Item | Lune | Ours | Result |
|---|---|---|---|
| Kernel command line | `maxcpus=4 rdinit=/init loglevel=7 pd_ignore_unused kx.*` + `kx.user=1 kx.vadc=1 ... hw_protection=reboot`; `cpuidle.off=1` removed by `mk-dtb.sh:61` | The same words. We add `androidboot.*` (hardware, selinux, init_fatal_panic, boot_budget), `firmware_class.path`, `printk.devkmsg=on`, `panic=0` (`A:parts/02-boot-glue/mk-dtb-android.sh:23`) | No power difference. Neither has `clk_ignore_unused`, although a DT comment names it. **[C]** |
| cpuidle | on | on (`mk-dtb.sh:57`) | same **[C]** |
| Unused regulators / clocks | no extra work; L22, L2, L12 always on | same | no difference **[C]** |
| GPU idle | driver clamps to 27 MHz; I saw no runtime-suspend setting | autosuspend 1 s, `auto` | we are not worse **[C]** |
| Display, backlight | same dtsi; keyboard light off when screen is blank | same dtsi | no difference for panel **[C]** |
| Wi-Fi power save | **off** | on | do not copy: off costs power **[C]** / **[G]** |
| Bluetooth | on | kernel hci0 | no saving found |
| USB | controller off until a mode is chosen | no device mode | no difference |
| Sensors | hub driver with a sensor reset sequence | own port | no power claim in Lune |
| Modem | disabled | alive, two clocks protected | Ours costs more. Lune gives no number. **[G]** |

**What Lune can give for video heat:** only the lower and later-scaled GPU bus vote. It has no other awake-state saving that
we lack. **[G]** It cannot close the gap from 3.4-3.9 W video to 2.2 W home screen.

## B2. Resets

What Lune records:
1. 3 of 8 early launches reset in the first second of the kernel. "Likely" the early launch, not proven. Fix: wait 60 s
   (`L:docs/hardware-notes.md:55-56`, `L:build/launcher/lunepass-helper.sh:18`). **[C]**
2. "The phone restarts into BB10: wait a minute and launch again. This happened to us now and then." (`L:docs/install.md:90`). **[C]**
3. RPM stopped answering after about 25 sleep cycles, then reset. Fix: 0012 (`hardware-notes.md:44-45`). **[C]**
4. GPU bursts flooded the RPM; cpufreq, devfreq and GPU worker blocked. Fix: 0025 (`hardware-notes.md:33-36`). **[C]**
5. Undervolt plus fixed L2: hang (`hardware-notes.md:31-32`, `krait-8974.dtsi` comment). **[C]**
6. Reloading `brcmfmac` on a running system rebooted the phone (`hardware-notes.md:42`). **[C]**
7. Early input-driver load once reset the phone; `root-fast.sh` waits and counts failures. **[C]**
8. CoreSight clock requests gave an RPM ack timeout; all trace blocks are off. We have the same lines. **[C]**

Watchdogs: the hand-off driver is the same upstream driver. TZ watchdog 240 s (`kx.tzwd=240`). Lune sets dead-man 0 and
maxrun 0 (`L:build/launcher/init:35-36`). We keep dead-man 180 s. A sleep longer than 180 s or a stalled `passport-alive`
returns our phone to BB10 and looks like a reset (`A:parts/13-heat/RESETS.md:11,64`). **[C]**

**Early resets with 0007.** Lune does not report them for 0007. No later Lune patch changes `passport-l2.c`. Their early
reset note does not name a kernel or a patch. **[C]**
- Order in 0007: lower L2 before the CPU and voltage go down; raise L2 after they go up; start at `late_initcall_sync`; each
  CPU counts as "maximum" until its first transition (`LP:0007:44-47,90,126-127,186`). **[C]**
- 0007 sets only the L2 clock. It votes no voltage of its own (`LP:0007:113`). **[C]** The vendor kernel also voted a digital
  rail level and bandwidth per L2 step. **[G]** (from memory of the downstream driver; not in this repo).
- Lune runs 0007 together with 0006 CPU bandwidth votes and pvs10 voltages. We ran it without 0006 and with pvs14. Whether
  this matters is unknown. **[G]**
- Our sample is small: 2 of 4 bad with 0007, 0 of 3 bad without (`A:parts/13-heat/bv4/README.md`). Lune's own 3 of 8 rate
  shows that early resets can occur for other reasons. **[G]**

## B3. Battery and charging

- Lune has **no** fix for gauge temperature. 0005 changes presence, status and cycle count only. **[C]**
- Lune confirms that the thermistor goes to the PM8941, not to the gauge (`L:docs/hardware-notes.md:25-26`, `...passport.dts:604-605`). So the gauge temperature is not the pack thermistor. **[C]** This explains
  our 34 C against 50 C. **[G]** (the 34 C source is not identified).
- Lune uses the `batt_therm` VADC channel as a thermal zone (`passport-battery.dtsi`, `kx.vadc=1`). We have the same. **[C]**
- Charger: `smbb` is disabled (`...passport.dts:643-645`). The clone has no charge current limit and no hot or cold charge
  stop of its own. **[C]** Our `passport-usbin` stops at 45 C or 0 C (`A:parts/09-v03/usbin/passport-usbin.c:132-139`). Ours is ahead.

## B4. Suspend and deep sleep

- Lune reaches suspend-to-idle only. **[G]** from: patch 0011, the `system-sleep` hook, and no patch for RPM sleep sets, MPM,
  L2 power collapse or `platform_suspend_ops`. **[C]** for the missing patches.
- No measured suspend current in the clone. No claim of XO shutdown or vdd-min. **[C]**
- Pieces: 0011 (Wi-Fi host wake, GPIO 77, active high), `keep-power-in-suspend` (we have it), `passport-wowlan.service/.sleep`,
  side keys on a freezable queue, dead-man off, and `systemd-inhibit` in the BT DAC daemon. **[C]**
- Still missing for vdd-min, in Lune and in our tree: see `A:parts/13-heat/IDLE-POWER-CANDIDATES.md:33-100`. Lune adds nothing. **[G]**

## B5. Video, GPU, display

- Venus hardware decode: **not in the repo**. Lune enables no Venus driver or node; a DT comment only names the reserved
  memory (`...passport.dts:129-131`). **[C]** Chromium uses software decode. **[G]** See `A:docs/research/venus-msm8974.md`.
- `pp done time out`: only one mention, the L22/L2 rail drop (`passport-display.dtsi:30-32`). We already keep those rails on.
  Our timeouts occur with the rails on, so this is not our cause. **[C]** / **[G]**
- GPU hangs: GPU-rendered Settings hung the Adreno several times; they use software rendering for it
  (`L:docs/bluetooth-dac.md`, `rootfs/btdac/org.gnome.Settings.service`). **[C]**

## B6. Launcher

- Wait 60 s after BB10 boot; report a failed start if BB10 is back within 210 s (`lunepass-helper.sh:18,80-105`). **[C]**
- `go` checks the loaded files before the hand-off; the extra dry run is removed (`L:build/launcher/build.py:107-109`). **[C]**
- `usbmgr` is stopped in a loop of up to 4 tries (`build.py:110-117`). **[C]** This can explain failed launches when a USB
  process restarts. **[G]**
- Our helper already waits 60 s. Our own note: a start 13 s after ssh failed to park CPUs 1-3; good starts came after 49 s or
  more (`A:parts/08-launcher/linux-helper.sh`). Our third bv4 start reset early more than 3 minutes after BB10 came up, so the
  wait does not explain all early resets. **[C]**

## B7. Other known issues, measurements, TODOs

- Camera: ISPIF does not forward data; reset does not complete (`hardware-notes.md:49-52`). **[C]**
- Modem/GPS: modem boots, then fails about 40 s later (`dog.c:1496`) (`L:docs/modem-gps.md`). **[C]** Ours works; not useful.
- Audio: the ADSP often needs a restart; do not reload `snd_soc_apq8096` (`hardware-notes.md:7,12`). The back end runs at
  16 bit only (`rootfs/audio/wireplumber`). **[C]**
- Wi-Fi: power save on gave RX 6.5 Mbit/s; off gave 56.7 Mbit/s (`rootfs/wifi/20-*.conf`). **[C]**
- DDR: at 2188.8 MHz, memcpy 1.2 to 1.9 GB/s with CPU votes (`krait-8974.dtsi:46-54`). **[C]**
- SD card: UHS at 100 MHz, reads 23 to 44 MB/s (`...passport.dts`, `sdhc_2` comment). Our v03 work has the same. **[C]**

---

# Part C. Things to try (ranked)

Items 1-5 were missed or not worked out by `A:docs/research/lune-pass.md` (`whole-chip-sleep.md` already covers the dead-man). Effects: (a) video heat, (b) silent resets,
(c) idle drain. All effect sizes are **[G]**.

**1. GPU top point 450 MHz in place of 578 MHz (device tree only).**
(a) small to medium: DDR vote drops from about 4.6 to 3.6 GB/s; same GPU core clock. (b) none expected. (c) small saving
when the GPU is powered. Copy: `L:build/dts/passport-gpu.dtsi` (the OPP table). Change `A:parts/02-boot-glue/dts-patches/03-gpu-578mhz.patch`.
Risk: the launcher was slow before the 578 vote (117 ms to 65 ms median frame). Test: two 80 s power averages on video and
home screen, cable out; `dumpsys gfxinfo`; 30 minutes of video.

**2. Per-OPP GPU bus vote with hold-off (0004 + 0025), in place of busvote3.**
(a) medium: at 200 MHz the vote is 1.6 GB/s. (b) risk up or down; see below. (c) saving at idle (216 MB/s).
Copy: `LP:0004`, `LP:0025`. Keep 0012 (we have it). Risk: our first per-step votes gave RPM timeouts and GPU lockups; 0025
is Lune's fix for that. The patches need a merge with `09-v03/03` and our busvote files. Test: the YouTube-after-30-minutes-idle
case that hung before, `kmscube`-type bursts, count RPM timeouts over 3 long boots.

**3. Read battery temperature from `batt_therm`, not from the gauge (our own idea, from the Lune wiring note).**
(a) Android can then throttle and warn on the real value; no direct saving. (b) none. (c) none.
Source: `L:docs/hardware-notes.md:25-26`, `L:build/dts/passport-battery.dtsi`. Change the Android health service. Risk: unit
conversion; a high value can make Android shut down. Test: compare `dumpsys battery` with the thermal zone.

**4. Report failed starts; keep the 60 s wait.**
(a) none. (b) no fix, but it counts resets correctly. (c) none. Copy: `L:build/launcher/lunepass-helper.sh:80-99`.
Risk: low. Test: host test of the helper, then one forced early return.

**5. A suspend policy for the dead-man (needed before any sleep test).**
(a) none. (b) removes one cause of false "resets" during suspend. (c) enables item 7.
Copy the behaviour of `L:build/launcher/init:35-36`, or add a suspend notifier that pauses the dead-man. Risk: without the
dead-man, a hang needs a 30 s power hold, and our power key is dead. So do not simply set it to 0. Test: `rtcwake` 5 minutes.

**6. Test 0007 again, one variable at a time.**
(a) none measured. (b) Lune uses it against hangs from a fixed L2; on our phone it gave early resets. (c) none measured.
Copy: `LP:0007`. Try: enable it from user space after boot (needs a writable `enable`, a small change), so that start-up
runs with a fixed L2. Risk: more resets. Test: at least 8 starts for each setting.

**7. Wi-Fi host-wake suspend (0011).**
(a) none. (b) none. (c) large only after system suspend works. Copy: `LP:0011`, `L:rootfs/wifi/passport-wowlan.*`, DT
`brcm,wowl-host-wake`. Risk: Wi-Fi does not come back; we had one rxctl stop. Test: 30 suspend cycles.

**8. CPU DDR bandwidth votes (0006 + OPP `opp-peak-kBps`).** Speed only.
(a) more heat at high CPU clocks. (b) adds RPM traffic; use only with 0012. (c) none. Copy: `LP:0006`,
`L:build/dts/krait-8974.dtsi:46-60`. Test: memcpy speed, RPM errors, video power.

**9. Kernel config: HZ_250, LRU_GEN, DEBUG_INFO_NONE; DEVFREQ_THERMAL plus a GPU cooling map.**
(a) only the GPU cooling map can help; Lune has the option but I saw no map. (b) none. (c) none; HZ_250 may cost a little.
Copy: `L:build/kernel/passport-perf.config`, `passport-audio.config:25`. Risk: module layout changes, so all modules must be
built again. Test: boot, then the same video hour.

**10. SPMI gate openings (0008, 0009, 0024) and the MCLK fix (0021).** Features only.
(a) none. (b) none. (c) none. Copy: `LP:0008`, `0009`, `0024`, `0021`. Risk: each gate opening lets Linux write to the PMIC.
Test: each function once.

**Not worth copying:** their voltage table (other silicon grade), Wi-Fi power save off, modem-off device tree, Debian
services, eMMC support.

---

## What the first study (`docs/research/lune-pass.md`) missed

1. The GPU bus vote: our 578 MHz point is only a bus vote (about 4.6 GB/s at all times when the GPU is on), and 0004 scales it.
2. Lune has no video decoder, no stricter thermals and no awake-state power work. The same display and battery device tree.
3. Lune's note on wiring: the battery thermistor does not go to the fuel gauge.
4. Lune reports failed starts. The dead-man also differs (`whole-chip-sleep.md` covers that one).
5. Smaller items: 0008, 0009, 0010, 0021, 0024, the kernel config, and Wi-Fi power save off.

## Not checked
- The phone and the running kernel. Whether the bv4 build config equals `merged-base.config`.
- A line-by-line compare of the two camera patches.
- The codec and downstream reference sources in the clone.
