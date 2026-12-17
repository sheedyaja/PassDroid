# Part 13: heat

## State found (2026-12-14, boot 58, Android up ~15 min, on cable power, battery full)

- CPU idle works: `qcom_spm` cpuidle, states WFI and `cpu-spc`; cores 1-3 use `cpu-spc`, core 0 only WFI
  (as usual on mainline msm8974). `cpuidle.off` is no longer on the command line.
- cpufreq `schedutil`, 300 MHz - 2.19 GHz; the Krait rail scales (800 mV at 300 MHz, 985 mV at 2.19 GHz).
- GPU devfreq scales (27 MHz at idle). Wi-Fi power save on.
- **The CPU limit acts too late.** The mainline msm8974 DT binds the cpufreq cooling devices only to the 108 C and
  110 C trips; the 75 C trip has none. `bb10_spf2` caps only on hot events (>= 96 C). Under load (YouTube, 2+ cores)
  the cores ran at 2.19 GHz and 86-88 C, and reached 100 C before the first cap.
- Near idle, all sensors read 60-68 C (charging, warm room); the thermal-sensor IRQ fired about 200/s only while the
  temperature crossed trips (0/s otherwise).

## Reference: BBAndroids Passport kernel (Qualcomm msm8974.dtsi `qcom,msm-thermal`)

limit-temp 60 C, hysteresis 10, poll 250 ms, freq-step 2; core-limit-temp 80 C (cores 1-3 off); hotplug 110 C.
Their kernel (3.4) has suspend and full power collapse, so their phone idles cooler. Code is 3.4 only; only the
numbers are taken.

## Test: `qthermal.sh` (userspace, sysfs only)

Same rule as msm_thermal (down 2 frequency steps every 250 ms at or above LIMIT, up one step below LIMIT-HYST),
written to `scaling_max_freq`; no core offline (hotplug under BB10's TZ is not tried).

- LIMIT 60 / HYST 10: CPU 87 C -> 66 C, but the clock stayed at 300 MHz (the phone does not get below 60 C while
  charging): too slow.
- LIMIT 70 / HYST 8: under load 64-68 C at 1.19-1.73 GHz; near idle the full 2.19 GHz stays available.

Next: run `qthermal.sh 70 8` from init in the image (needs an image change and a card write), then look at core 0
deep idle and suspend.

## In the image (2026-12-14): `kx.qthermal=` in init-wrapper

- `parts/02-boot-glue/qthermal` (busybox sh) is installed as `/sbin/qthermal`; init-wrapper starts it just before the
  hand-over in its own mount namespace from a tmpfs (as the live log copier), so it keeps the initrd's /sys and
  survives Android's first stage. `kx.qthermal=N` sets the limit (50-95 C, default 70); `kx.qthermal=0` turns it off.
  Poll 1 s (busybox `sleep` with a fraction is not proven), hysteresis 8 C.
- Staged on BB10 (/var/rootdata/linux/android): initrd.xz = the phone's own 1 MiB firmware archive + the new initrd
  (cksum 1194520839 3180592); android.dtb: only `linux,initrd-end` 0x124082f0 -> 0x12408830. Backups:
  `*.pre-qthermal` next to them; sums.txt rewritten.

### Fix (boots 59-60): the limiter had no /sys

Boots 59 and 60 started qthermal ("thermal: qthermal limit 70 C"), but it never limited: the CPU still reached 96 C.
Its namespace had no /sys at all: the initrd's mounts are shared, so init-wrapper's unmount of /sys before the
hand-over also reached the copied namespace. Now the child runs `mount --make-rprivate /` first and mounts its own
sysfs in its tmpfs (`qthermal <tmpfs>/sys`). Tested on the phone with the initrd's busybox: own sysfs readable,
no mount visible in Android's namespace, and with 4 busy cores the CPU held 67-68 C at 960 MHz.
Both boots 59 and 60 then reset at about 90 s with the known silent-reset code; boots 55-58 (no qthermal) did not.
Watch this: if the reset follows the new image, restore the `*.pre-qthermal` files on BB10.

### Graded control (boot 61 test)

Boot 61 ran past the reset window with the private-sysfs limiter, but at startup the CPU still reached 97-99 C:
Krait heats from 70 to 97 C within a second or two, so a 1 s poll is too slow. A 250 ms poll with 2 steps down at
LIMIT ran to the floor (300 MHz) before the sensors reacted. Now, every 250 ms: at LIMIT+8 or more, 2 steps down;
LIMIT..LIMIT+8, one step down a second; below LIMIT-HYST (HYST 4), one step up a second; in between, hold.
Phone test, 4 cores fully busy for 30 s: peak 71 C, then 67-69 C at 600-960 MHz; 25 s after the load: 62 C and
2.19 GHz again.

### The limiter heated the CPU itself (fixed)

Boot 63 ran over 57 minutes without a reset and with no bb10_spf2 event, but `top` showed qthermal at 29% CPU
(21 min of CPU time): every 250 ms it started 4 `cat` processes and a `sleep`. It now reads the sensors with the
shell's built-in `read` (no new process): 1.4% CPU on the phone.

### Next: the kernel does the limiting (dt-trip70.py)

On boot 67 (on battery) the boot copy of qthermal took 30-90% of one core again (own + child time, measured from
/proc/PID/stat over 10 s) while the CPU ran at 960 MHz; reading the sensors from a shell script is too expensive
on this phone. The staged dtb already has a passive trip0 (75 C) in each cpuN-thermal zone with no cooling map.
`dt-trip70.py` makes it 70 C (hysteresis 4 C), adds a map to the cpufreq cooling devices (states 0..10 of 12),
and sets kx.qthermal=0. The kernel's step_wise governor then polls every 250 ms with no user-space cost.
Not yet staged/tested.

### Boot 69 (2026-12-15): kernel trip live; GPU runtime PM saves ~80 mA

- dt-trip70 staged: cpu0-3 trip0 = 70 C passive with the cpufreq cooling map; qthermal off. Boot 68 (first with
  it) reset at ~50 s (PMIC 0x88010200, log ends at hwcomposer start, nothing thermal before); boot 69 with the
  same image ran normally, so not counted against the dtb yet.
- GPU `power/control` on -> auto (phone, screen on, idle, 20 s averages): 552 / 537 mA on vs 466 / 469 mA auto
  (GPU runtime-suspended). Upstream needed `on` (lockups with 66 ms autosuspend), so it is tried live with a
  3000 ms delay before init.passport.rc changes.
- Ruled out by measurement: L2 clock (1728 vs 384 MHz: no change), CPU clock cap (2.19 GHz / 960 / 300 MHz: no
  change at idle), screen (on 521 / off 482 mA), radio (airplane mode: -50 mA), keypad backlight block KPDBL
  (0xe200 on PMIC slave 1) is not what lights the keyboard.

## GPU runtime suspend, measured again (boot 73, 2026-12-15)

Battery current, 12 samples over 60 s each, GPU power/control `on` vs `auto` (autosuspend 3000 ms), data driver
loaded, Wi-Fi on:
- screen on, idle: 470 vs 461 mA (the GPU stays active while the screen is on);
- screen off: 444 vs 425 mA (screen-off key had no effect) and 406 vs 390 mA (power key; GPU suspended).
The saving is about 16-19 mA, not the 80 mA of the first test (that one was not a like-for-like pair). It is
small; the upstream lockup risk of `auto` stays, so init.passport.rc keeps `on` until a long run on `auto` is clean.

## Android suspend (s2idle), first tests (boots 73-74, 2026-12-15)

- Blockers: `passport-no-suspend` (init.passport.rc); during s2idle the hand-off driver's timers stop, so the
  PMIC pets stop (BB10 reset ~100 s later) and the 240 s TZ kick falls behind (jiffies do not count sleep).
- Boot 73: release the lock, 40 s s2idle with an RTC wake alarm: never returned (card log ends at
  "PM: suspend entry", "Filesystems sync"); PMIC reset to BB10 (0x88100400).
- Boot 74, `pm_test`: freezer, devices and platform levels all suspend and resume cleanly (processors and core are
  not supported for s2idle).
- Boot 74, CPU idle state cpu-spc disabled on all cores (WFI only): 10 s s2idle, woken by the RTC alarm (IRQ 34,
  pm8xxx_rtc_alarm), clean resume. Three more sleeps of 40 s returned too; other interrupts ended them after
  16-19 s. So the hang comes from cores 1-3 power-collapsing (SPC) during s2idle, not from drivers or the wake.
- Saving in WFI-only s2idle: battery counter 225 mA awake (120 s) vs 217 mA asleep (58 s): within the gauge's
  500 uAh step, so no clear gain. The real gain needs the deep path (SPC, RPM sleep set, XO shutdown), which
  hangs today. Not enabled; init.passport.rc keeps the lock.

### Deep idle during s2idle (boot 74, later the same day)

- With cpu-spc allowed on cores 1-3 (the kernel keeps CPU0 in WFI with a live tick during a system sleep, so the
  hand-off pets continue), s2idle works: 5 + 3 + 8 RTC-woken sleeps, up to 28 s each, all resumed cleanly, with
  timer_migration 0 and 1 alike. So the boot 73 hang is not deep idle itself. Boot 73 differed: GPU power/control
  was `auto` (runtime suspended) and the screen had been turned off with the power key before the sleep.
- Wake sources seen: IRQ 34 (pm8xxx RTC alarm) and IRQ 43 (tsens, fc4a9000.thermal-sensor), which ends many
  sleeps after 2-4 s. The screen goes off and on with each sleep (display suspended).
- Saving, battery counter (USB cable in, so net battery drain): 170 mA awake (180 s) vs 155 mA in a 185 s loop of
  23 sleeps. About 15 mA: the CPUs are not the drain. The rest needs the whole-SoC sleep (L2 off, RPM sleep set,
  XO shutdown), which mainline MSM8974 does not do here.

## Awake drain survey (boot 74, 2026-12-15)

Idle, screen on, debugfs summaries (kept local):
- GPU: `control=on` holds runtime PM forbidden, oxili_gfx3d_clk 450 MHz, mmpll1 1167 MHz, and a 4.6 GB/s
  interconnect vote (mas_graphics_3d -> EBI ch0 and OCMEM) while the GPU raises 0 interrupts/s.
- Display: MDSS interrupt 60/s (vblank always on); mdp_clk 320 MHz.
- mmc1 (Wi-Fi SDIO, f9864900) ~55 interrupts/s with power save on; pausing the card log writers did not change it.
- Krait L2 1728 MHz (ruled out before), CE1 clocks held for the TZ kick.
- Measurement error found: six stale Mac-side live-log loops (from earlier boots) polled the phone over Wi-Fi
  every few seconds, plus four `logcat -b all` streams. Stopped; earlier idle numbers included that load.
- With the USB cable in, net battery current is ~120-130 mA and drifts more than the effects (GPU auto -4 mA,
  log writers paused -3 mA). The next A/B runs need battery only.

### Battery-only A/B (boot 74, cable out, screen on, idle, 50 s per step, alternating)

| step | GPU on | GPU auto (3 s) |
|---|---|---|
| 1 | 528 mA | 516 mA |
| 2 | 531 mA | 499 mA |
| 3 | 521 mA | 495 mA |
| later | | 505, (581 outlier) |

- GPU auto saves about 23 mA (mean 527 vs 504). Under `auto` the GPU is still woken from time to time (status
  active in 2 of 4 steps), so the 4.6 GB/s bus vote returns now and then.
- Pausing the card log writers (C steps: 520, 511 mA) shows no saving beyond the noise.
- Idle with the screen on is ~520 mA on battery; GPU, CPU caps, L2 clock and card logging together explain only
  ~30 mA of it. The bulk is elsewhere (radio/LTE, Wi-Fi, rails and clocks left on by BB10, keyboard light).

### Big blocks on battery (boot 74, 50 s steps)

base 568 / data off 511 / base 519 / modem LPM not applied (passport-radio rc 1: the RIL holds /dev/smdcntl0) /
base 520 / Wi-Fi off 554 / base 690 (Wi-Fi reconnecting) / screen off 576 / base 644 mA.
- Step-to-step noise is +-50 mA (radio and Wi-Fi activity), larger than most effects; only screen off (~-70 mA
  against the next base) stands out. Mobile data off is within the noise.
- CPU at idle over 40 s (top): 1 % user, 2 % sys, 396 % idle. The CPUs are not the drain: ~500 mA flows with idle
  cores, so it is held hardware (rails at active corners, DDR bus votes, radio, Wi-Fi, panel, keyboard light).

### RPM state and bus votes (boot 74, read only)

- qcom_stats: vmin count 0, xosd (XO shutdown) count 0 for the whole boot: the SoC never reaches its sleep floor.
- RPM master stats: APSS (apps) shutdown count 0, active cores 0x1 (the apps side never hands off to the RPM sleep
  set; mainline has no L2 power collapse / MPM handshake here). MPSS (modem) 234 shutdowns, active now; LPSS (ADSP)
  67 shutdowns; PRONTO 0 (unused: Wi-Fi and BT are on the BCM4339).
- Rails as the kernel sees them: CX s1 1050 mV, MX s2 1020 mV (nominal corners), Krait s5-s8 800-985 mV.
- GPU bus vote: a3xx_gpu_init sets a static peak of fast_rate x 8 = 4.624 GB/s on the EBI and OCMEM paths
  (a3xx_gpu.c:772), held whenever the GPU is powered, while GPU devfreq idles at 27 MHz. That alone keeps BIMC near
  578 MHz; MDP needs 1.6 GB/s. Scaling the vote with the devfreq frequency would give the GPU-auto saving
  (~23 mA) also while the GPU is powered but idle.
- Conclusion: the ~500 mA awake floor is the SoC held in its active set (no XO shutdown, no Vmin) plus radio, Wi-Fi
  and panel. Large savings need the whole-SoC sleep path; the remaining awake fixes are worth ~20-30 mA each.

## Boot 75 (2026-12-15): GPU bus-vote kernel, and the throttling trap

- Kernel = zImage-5 + `gpu-pm/04-a3xx-gpu-bus-vote.patch` (staged as 2405524227 8057912; old one kept as
  zImage.pre-bw). After GPU work the clock falls to 27 MHz and the votes follow: mas_graphics_3d 216 MB/s,
  slv_ebi_ch0 peak 1.6 GB/s (MDP) instead of 4.6 GB/s. 451 GPU clock changes in a swipe test, no GPU errors.
- Found after boot: every CPU zone at 74-75 C, all four cores capped at 600 MHz by the 70 C trip, load average 24.8
  (Google Play services 94 %, YouTube background update 63 %, Play Store 37 %, system_server 34 %). The SoC sensors
  read 69-75 C while the battery reads 35 C: the heat leaves the die badly.
- Live test: trip0 80 C on cpu0-3 and scaling_max_freq 1728000 (940 mV instead of 985 mV on the shared Krait rail).
  In 3 min: load 13.5 -> 1.0, cpu0 66 -> 60 C, cores free between 300 and 1728 MHz. The 600 MHz cap made the
  post-boot work last longer and kept the die hot; a ceiling below the trip finishes the work and cools down.

## Boot 76 (2026-12-15): 80 C trip and 1728 MHz ceiling made permanent

- android.dtb from `dt-trip80.py` (old one kept as android.dtb.pre-trip80); vendor v50 = v49 + the ceiling in
  init.passport.rc `on boot`. Both active after boot: trip0 80000 on cpu0-3, scaling_max_freq 1728000.
- The post-boot burst (load 25) still reached 80 C and the step_wise governor went to state 10 (600 MHz) for about
  1 min. Then 71 C, the ceiling took over, and in 80 s the load fell from 19 to 5 and cpu0 to 62 C. At 70 C the
  same burst kept the cores at 600 MHz for many minutes (boot 75).
- Open: the cooling map jumps straight to its last state; a smaller upper limit (for example state 6) or a
  delay of Play services work after boot may avoid the 600 MHz minute.

## Stability after the GPU bus-vote kernel (2026-12-15, boots 77-81)

| Boot | Result |
|---|---|
| 75, 76 | OK (short runs) |
| 77 | reset to BB10 about 4 min after start (camera module reload test running) |
| 78 | launched after the boot 77 reset: no Android init on the card log, phone stuck |
| 79 | ran; with the camera open, GPU lockup ("hangcheck detected gpu lockup") then RPM interconnect votes time out (`qcom_icc_rpm_smd_send ... -110`); phone hung, watchdog to BB10 |
| 80 | launched after the boot 79 hang: init at 32 s, then black screen, no Wi-Fi |
| 81 | after a battery-out power cycle: booted, then reset at about 100 s, before any camera use |

Boots right after a watchdog reset (78, 80) do not reach the UI; a battery-out power cycle clears that. The RPM
timeouts and the GPU lockup make the bus-vote patch (gpu-pm/04, icc votes to the RPM on every GPU clock step) the
first suspect. Silent resets also happened before it (boots 48-54), so this is not proven. Next: zImage.pre-bw
(kept on BB10) for three boots with normal use and the camera preview.

### Boot 82: previous kernel (zImage.pre-bw) also resets

- BB10 kernel file swapped: zImage = pre-bw (cksum 425406693), bus-vote kernel kept as zImage.bw; same dtb and initrd.
- Boot 82 (launched after the boot 81 reset, no battery-out): the card log stops at 52 s (surfaceflinger start).
  Boot 81 (bus-vote kernel) stopped at 103 s. Both logs end with normal init lines: no oops, no GPU or RPM error,
  no thermal event; case estimate 41 C at 64 s in boot 81. BB10 came back by itself both times (watchdog reset).
- So the bus-vote patch is not the cause of the silent resets. Boot 79's GPU lockup + RPM timeouts are a
  separate event (camera use). Open suspects for the silent resets: a watchdog not kicked in time around the
  hand-off (handoff kicks the TZ watchdog every 240 s), and leftover hardware state after a reset (boots 78/80
  never reached the UI; boot 81 after a battery-out ran 103 s).

### Silent resets: watchdog feeds look healthy; the radio start is next to both resets

- Kernel files on BB10 back to the bus-vote kernel (zImage = zImage.bw, cksum 2405524227).
- passport-handoff (upstream driver): PMIC pets from 0.3 s once a second, TZ kick from 1 s every 240 s, no
  "TZ kick refused" line; init-wrapper deadman 180 s (+ about 100 s PMIC timeout). None of them fits a reset at
  52 s. The card kmsg copy is synchronous (init-wrapper, kx.klog=1), so its end is the reset time within ~1 s.
- Card boot 81 (my boot 82): passport-qmux + passport-bamdmux insmod at 50.1-50.2 s (passport-ril.rc, post-fs-data,
  which also starts passport-radio online), modem SMSM A2 power-control bit 0x1000 flips 13 times in 50-51 s with no
  apps ack, last line 52.2 s. Card boot 80 (my boot 81): radio start at ~49 s, 201 flips in 49-61 s, reset at 103 s.
- Boot 79 (stable 13 min) also had 57 flips, so the flips alone do not reset the phone. Suspect, not proven: the
  radio power-on from Android (BB10 left Mobile Network OFF) or the BAM-DMUX open during it.
- Next test: one boot with the radio start and passport-bamdmux skipped (vendor change, card write needs a yes).

### Boot 83: radio off, still resets; BB10 records a software reset

- Test vendor v51 (cksum 2166033058, local only): passport-ril.rc with passport-qmux, passport-bamdmux, passport-radio
  and rild off. Written to the card with update-vendor-v51.sh (only over v50), read back OK.
- Boot 83: boot_completed at 116 s, no SMSM/QMUX/BAM line at all, CPU 48-55 C, idle. Card kmsg ends at 337.7 s;
  BB10 time of reset 12:12:01 GMT. So the radio and the modem data link are not the cause.
- BB10 `slog2info` (reset_cause, read only): "reset cause is SW_INITIATED", "Reset Cause = 0x00000505 sw requested",
  "Reason = hard reset following soft reset", watchdog_bark 0, watchdog_flag 0, gcc_reset_status 0,
  PMIC reset reason 0x98110000 / 0x02000000, trustzone reset type 0. Not a PMIC or KPSS watchdog bite.
- Android init did not ask for it: a reboot from init leaves "mb-end: android reboot,..." on the card (boot 79 has
  it), and boot 83 has none. The cmdline has panic=0, so a kernel panic would hang, not reset.
- Left: a reset requested below Android: the kernel restart path (PS_HOLD / qcom SCM), or TrustZone itself.
  Next: log every restart path in the kernel (a restart-handler and reboot-notifier that writes to the card log
  first) and decode the PMIC reason bytes against PM8941 PON registers.
- Vendor v50 written back to the card after boot 83 (restore over v51 only, read back OK): radio, calls and data on again.

## Boot 84: CPU idle measured (2026-12-17)

- cpuidle driver `qcom_spm`, governor `menu`. States: WFI and `cpu-spc` (power collapse, latency 350 us,
  residency 2000 us), both enabled.
- At 324 s: cpu1-3 entered `cpu-spc` about 16,000 times each (rejected ~1,200, "above" ~9,000: often woke too
  early). **cpu0 entered it 0 times.** So the secure firmware accepts power collapse; only cpu0 never gets there.
- Interrupts per second (5 s sample, YouTube app in background, ~6 min after start):

  | Source | cpu0 | cpu1-3 each |
  |---|---|---|
  | IPI3 function call | 279 | ~500 |
  | mmc1 (SDIO, Wi-Fi brcmfmac) | 529 | 0 |
  | smd-edge (GIC 200, modem/RPM shared memory) | 320 | 0 |
  | mmc0 (microSD, Android storage) | 259 | 0 |
  | arch_timer | 112 | ~95 |
  | IRQ work | 118 | ~65 |
  | display (mdss, dsi), gpu-irq, brcmf_oob | ~180 | 0 |

  cpu0 takes about 1,900 interrupts/s, so its idle gaps stay under the 2 ms residency and `menu` never picks
  power collapse. All device interrupts sit on cpu0 (default affinity).
- Load 8.5 at 324 s, 5.1 at 382 s (post-boot work; io pressure avg300 14%).
- Next, smallest first: (1) spread device IRQs over cpu1-3 (init rc, /proc/irq/N/smp_affinity); (2) find the
  smd-edge 320/s source; (3) Wi-Fi SDIO 529/s at idle; (4) IPI3 ~500/s per core, cause unknown.

### Boot 84: full idle recheck (screen on, idle, charging)

- Chip 60-65 C at idle with system CPU use under 6 %: idle heat is static power, not CPU work.
- CPU idle: cpu0 0 s in `cpu-spc` (cpuidle-qcom-spm `cpu0_spc=0` on purpose, IDLE-POWER-CANDIDATES.md #5);
  moving IRQs off cpu0 does not change it. cpu1-3 about 220 s of 540 s in `cpu-spc`.
- Whole-chip sleep: vmin +0 and xosd +0 in 20 s (never, as before).
- Real-time boost: `sched_util_clamp_min_rt_default` = 1024 (kernel default). Set live to 0: no change at idle
  (full speed 2.7 % -> 3.9 % of time, 61 C both). Kept as a candidate for load (video), not for idle.
- GPU: `power/control=on` from init.passport.rc:43, runtime active 592 s of 628 s, oxili_gfx3d_clk on at 450 MHz.
  Live test `control=auto`, `autosuspend_delay_ms=1000`: GPU suspended at once, no hangcheck in 3 min idle,
  temperatures -1 to -2 C in 3 min. User test under real use pending.
- Voltage: speed1-pvs14-v1 ladder already in place (parts/02-boot-glue/dts-patches/01-cpu-opp-pvs14.patch).
- Wi-Fi power save on, signal -81 dBm. Screen brightness 1124/4095.
- User test with GPU runtime suspend on (5 min normal use + YouTube): no freeze, still hot. Then: battery
  thermistor (battery-thermal) 49 C, fuel gauge 66 %, on battery after the user pulled the cable: -705 mA at
  3.98 V (about 2.8 W, screen on). Before that the phone charged at 66 % while in use. Sent to BB10 to cool.
- Open safety question: does the Linux charger path stop charging above 45 C (JEITA)? Not checked yet.

## Hot-battery charge stop in passport-usbin (2026-12-17)

- Finding (Command Code source study): nothing in Linux/Android stops charging on a hot battery; passport-usbin never
  read a temperature; the only software reaction was the 77 C CPU trip. The PM8941 battery comparator (BTC) may act
  in hardware as BB10 left it, not verified.
- parts/09-v03/usbin/passport-usbin.c: `jeita` (default Y). Every poll (1 s) it reads thermal zone battery-thermal and
  BAT_TEMP_STATUS 0x1209 bit 6 (read only). >= 45 C (jeita_hot_mc, 40-50 C) or PMIC hot, or <= 0 C: CHG_CTRL 0x1049 = 0
  if charging was on. Resume (CTRL_EN) only if this stop turned it off, USB present, and 3 C inside the window.
  Plug-in charge_on() cannot enable charging during a stop. Read-only state: jeita_state, jeita_temp.
- Built W=1 clean against 7.3.8-passport-m3 (sha256 caf003cd...). Not loaded on the phone yet.
- Boot 87 (after a battery-out restart): loaded live from /data/local/tmp at 309 s. Battery 44.8 C, 100 % Full,
  +172 mA. Limit set to 40 C: "battery hot (44777 mC, pmic hot 0): charging stop, was on, rc 0", current 0 within
  3 s. Limit back to 45 C: stays stopped (45.1 C > 42 C resume point). 39000 refused (range 40000..50000).
  PMIC hot comparator read 0 at 44.8 C. The tested binary goes into vendor v53 as built.
- Vendor v53 = v52 + this passport-usbin.ko in /lib/modules (mode 0644, 0:0, vendor_file; e2fsck clean; cksum
  2574379554). Written to the card over v52 on 2026-12-17, read back OK. The charge stop now loads at every boot.

## Boot 88 (2026-12-17): screen-off idle survey, bus votes

Screen off, off the cable, 120 s battery average (gauge noise about +-20 mA):
| State | mA | CPU zones |
|---|---|---|
| A stale Mac live-log stream (logcat -b all + dmesg -w over Wi-Fi) still running | 447 | 55-57 C |
| Stream stopped | 371 | 50-52 C |
| + cpu0_spc=Y (CPU0 power collapse; no reset in 15 min) | 365 | 50 C |
| + scaling_max_freq 960 MHz | 364 | 49-51 C |
| + GPU devfreq max 27 MHz, so the GPU vote fell from 4.6 to 1.6 GB/s | 337 | 47-48 C |
| + mdp5_bw_mbps 0 (display controller runtime suspended) | 313 | 46-49 C |
| + card loggers paused (card irq ~1/s) | 352 | 46-49 C (no gain: noise) |

- Cause: the GPU often powers off right after a 578 MHz devfreq step, so its 4.6 GB/s EBI/OCMEM vote stays while it is off;
  the display keeps its 1.6 GB/s vote with the screen off. Both hold the DDR bus at speed.
- Fix (gpu-pm/05-busvote-drop-when-off.py, applied on the bus-vote tree): a3xx_pm_suspend sets both GPU votes to 0 and
  a3xx_pm_resume restores them; set_freq while suspended only records the rate; mdp5 votes 0 when its enable count
  falls to 0 and votes again before the clocks on enable. Built: zImage-bv2 (cksum 1046908389 8057920), same release
  string, no warnings. Not staged yet.
- The suspend blocker passport-no-suspend is still held (the PMIC pets need the awake system); see the s2idle notes.

## Boot 90 (2026-12-17): kernel bv2 on the phone

- Staged on BB10 as zImage (1046908389 8057920; bus-vote kernel kept as zImage.bw, sums.txt updated, old list kept
  as sums.txt.bw). Boot 89 never started: the launcher's known "verify kernel content mismatch" (copy readback)
  failed three times; boot 90 (manual launch) came up.
- Screen off: GPU and MDP runtime suspended, slv_ebi_ch0 peak 0 (both votes 0). The votes return on wake.
- Draw on this boot: 390-410 mA (cable out, Wi-Fi -81 to -89 dBm). Not lower than boot 88's best (313 mA) because other
  per-boot factors differ: Wi-Fi signal (-89 dBm, 6.5 Mbit/s at first), and CPU2 never enters cpu-spc in this boot
  (state1 usage 0, rejected 77970 and rising; the hardware broadcast timer is present). Open: why CPU2 rejects.
- Found: the charge stop read battery-thermal every poll (1 s). Each read is a VADC conversion that also raises
  interrupts on two PMIC peripherals Linux does not own ("spmi-pmic-arb: masked unowned apid 40/43", 1-2 lines/s).
  Fix: jeita_ms (default 10 s). Checked live: one read per 10 s. Vendor v54 = v53 + this module (cksum 3454879112).
- Vendor v54 written to the card over v53 on 2026-12-17, read back OK. Card now: kernel bv2 (BB10 side) + vendor v54.

## Boot 91 (2026-12-17): all fixes together (kernel bv2, vendor v54)

- After a battery-out restart. Charge stop on (10 s reads), GPU auto, rt clamp 0, CPU1-3 cpu-spc working (CPU2 fine
  this boot). Screen off, cable out, Wi-Fi -72 to -75 dBm, load 0.3: GPU and MDP suspended, slv_ebi_ch0 peak 0.
- 120 s: 367 mA at 4.19 V, CPU zones 45-48 C, battery 40.8 C. CPUs 88-90 % idle (boot 88: 96 %).
- Between boots the draw varies more than the single fixes (Wi-Fi, CPU2 state, background work), so the bus-vote
  gain is proven only by the same-boot test of boot 88 (-51 mA). A same-boot switch for the vote fix would measure it.
- Wi-Fi drops for some seconds each time the USB cable is pulled (seen in boots 88, 90, 91). Open.

## Boot 91 YouTube hang and kernel bv3 (2026-12-17)

- Boot 91 (bv2), YouTube after 30 min idle: mdp5 "pp done time out" (2613 s), then GPU hangcheck lockups (2636 s, 29),
  then qcom_icc_rpm_smd_send -110 (slv 0 x5, mas 54 x2); GPU stuck in runtime "resuming" (its resume waits on an RPM
  request). Logs kept local. The user's earlier YouTube hang (bus-vote kernel bw) fits the same picture.
- Likely cause: too many RPM bus requests: bw sends one per GPU devfreq step (many per second during video), bv2 adds
  one per GPU and MDP power-down/up. bv3 (gpu-pm/06): the GPU vote is fixed at fast_rate while powered (no request per
  clock step) and 0 while off; MDP drops its vote only after 2 s off. Staged on BB10 as zImage (1385874692 8059240;
  bv2 and bw kept). Command Code review pending.
- Boot 92 (bv3), YouTube 10+ min: 0 RPM timeouts, 0 GPU lockups, 0 pp timeouts so far. But the video lagged:
  YouTube decodes with c2.android.avc.decoder (software, no hardware decoder on mainline MSM8974); CPUs 77-80 C,
  ~1 A, thermal caps at 600-1267 MHz. 480p plays smoothly; 720p60 lags.
- A vendor media_codecs.xml "update" of the AVC/HEVC software limits does not apply (the swcodec APEX limits win:
  dumpsys media.player still shows 2x2-2048x2048). Removed. User-side fix: YouTube "Data saver" quality (480p).

## Two-step CPU throttling (2026-12-17)

- Boot 92 video: the 80 C trip mapped states 0..10, so long video sat at 600 MHz and lagged (states 0-1 are above
  the 1728 MHz ceiling and did nothing at first).
- dt-trip-soft.py: per cpu0..3-thermal, 80 C -> states 2..6 (1728 -> 1190 MHz), new 90 C passive trip (hyst 3 C) ->
  states 6..10 (1190 -> 600 MHz); 108/110 C and 115 C critical unchanged. android.dtb 4143291936 57999, staged on BB10
  (old one kept as android.dtb.pre-soft, sums.txt updated, old list sums.txt.pre-soft). Not yet booted.
- Boot 93 (bv3 + two-step trips), YouTube 480p 10 min, cable out: no lag (user). CPU zones 76-81 C, held at the 80 C
  trip; cores mostly 1190-1728 MHz (boot 92: 600-1267 MHz and lag). GPU 200 MHz. ~0.9-1.6 A, battery 46-48 C.
  The 90 C step never fired; cooling states back to 0 after. 0 RPM timeouts, 0 GPU lockups; one mdp "pp done time
  out" at 97 s (start-up, before YouTube).

## Battery-temperature CPU caps (2026-12-17)

- battery-thermal had only 77 C (CPUs 300 MHz) and 80 C critical; in YouTube the battery reached 49 C with no reaction.
- dt-batt-warm.py (on top of dt-trip-soft.py): 45 C (hyst 2 C) -> states 2..6 (1728 -> 1190 MHz), 48 C -> states
  6..8 (1190 -> 960 MHz). Zone polling stays 60 s, 15 s while passive. android.dtb 3923349126 58375. Not staged yet.
- Boot 94 (bv3 + two-step + battery caps), YouTube 480p 14 min, cable out: battery 45-47 C (boot 93: 46-49 C), chip
  71-77 C (boot 93: 76-81 C). The 45 C battery step held the CPU ceiling at 960-1497 MHz; the 48 C step never fired.
  Draw about the same (0.9-1.4 A): the software decoder needs the same work at a lower clock. 0 RPM timeouts, 0 GPU
  lockups; one mdp "pp done time out" in the first minute of video.
  The user confirms the 480p video stayed smooth with the battery caps.
- Boot 96, YouTube 480p for 45+ min: the CPU ceiling moved between 960 and 384 MHz while the thermal trips asked
  only for about 1574 MHz. The cause is bb10_spf2 (BB10's own case-temperature policy): with the case estimate at
  about 50 C (glass) / 46 C (metal) it lowers msmSetPoint to 70 C, and its CPU controller holds the chip at 69-71 C
  with steps of 960 and 576 MHz (576 rounds down to 384 in the frequency table). The video stayed smooth (user).
  This is the intended safety path for the case temperature, so it stays. Find it with
  `echo 1 > /sys/module/bb10_spf2/parameters/verbose` (one dmesg line per step).
