# Passport Reset Analysis: Boot Reason 5 (`0x88110200` vs `0x88110400`)

## Executive Summary

Both `0x88110200` and `0x88110400` are PM8941 Power-On (`PON`) hard-reset status words reported by BB10 (`Boot Reason = 5 system reset`), and **they distinguish two different reset triggers**:

- **`0x88110400`** (`PON_POFF_REASON1 = 0x04 = BIT(2) = PMIC_WD`): **PMIC hardware watchdog timeout** (~100 s after our driver stops petting `0x1644` and `0x0858`). Any clean `mb-end-android` shutdown (`adb reboot`, `reboot,SIM is added.`), `deadman` / `maxrun` / `boot_budget` expiry, kernel panic halt, or frozen `passport-alive` produces **`0x88110400`** — including boot 51 (`adb reboot`), which [`HANDOFF.md`](../../HANDOFF.md) misattributed to `qcom,pshold`.
- **`0x88110200`** (`PON_POFF_REASON1 = 0x02 = BIT(1) = PS_HOLD`): **Immediate SoC/RPM `PS_HOLD` drop**, bypassing the PMIC watchdog timer. Causes include the TrustZone watchdog (`bide-msm8x60`, ~2–10 min if SMC kicks fail silently), hardware/rail brownout below SoC stability (consistent with BB10-alone `0x88110200` on cable power), RPM/subsystem fatal reset, KPSS watchdog bite, SoC thermal reset (`TSENS`), or direct `msm-poweroff`.
- **`PON_POFF_REASON2 = 0x00` in both codes**: PMIC-level UVLO (`BIT(5)`), PMIC over-temperature `OTST3` (`BIT(6)`), and stage-3 reset `STAGE3` (`BIT(7)`) are **clear (0)**. Whatever kills the phone, PM8941 itself is not hitting its `UVLO` or `OTST3` thresholds or an S3 button reset.
- **Key software hazards found in code & logs**:
  1. **`s2idle` vs `deadman=180`**: `CONFIG_SUSPEND_FREEZER=y` freezes `passport-alive` during `s2idle` (`Suspending console(s)` seen in boots 66, 71, 73, 74). Any sleep > 180 s permanently latches `dead = true` in [`passport-handoff.c`](../../upstream/passport-kernel/drivers/soc/qcom/passport-handoff.c), causing **`0x88110400`** ~100 s later even after wakeup.
  2. **Silent TZ SMC failure blind spot**: [`passport-handoff.c`](../../upstream/passport-kernel/drivers/soc/qcom/passport-handoff.c) only warns on non-zero SMC returns every 64 failures (~4.2 hours at `tzperiod = 240 s`), so a broken TZ kick drops `PS_HOLD` (`0x88110200`) within minutes with zero dmesg lines.
  3. **Unintended `mb-end-android` calls**: RIL `reboot,SIM is added.` (seen in boots 45, 48, 54) triggers `sys.powerctl` → `mb-end-android` → unbind `passport-handoff` → **`0x88110400`**.

---

## 1. Bit-by-Bit Decode of `0x88110200` and `0x88110400`

### 1.1 PM8941 PON Register Map (SPMI SID 0, Base `0x0800`)

From [`drivers/watchdog/pm8916_wdt.c`](../../upstream/passport-kernel/drivers/watchdog/pm8916_wdt.c#L12-L33), [`drivers/input/misc/pm8941-pwrkey.c`](../../upstream/passport-kernel/drivers/input/misc/pm8941-pwrkey.c#L39-L45), and BB10 `reset_cause_8941.c` output in `bb10-reset-boot17.txt`:

| PMIC Reg | Offset | Name | Bitfield / Meaning |
|---|---|---|---|
| `0x0808` | `0x08` | `PON_PON_REASON1` | Cause of power-on (`0x10` = `USB_CHG` bit 4, `0x01` = `HARD_RESET` bit 0 → `0x11` when both set) |
| `0x080C` | `0x0c` | `PON_POFF_REASON1` | Primary power-off reason (`BIT(2)` = `PMIC_WD`, `BIT(1)` = `PS_HOLD`, `BIT(0)` = `SOFT`) |
| `0x080D` | `0x0d` | `PON_POFF_REASON2` | Secondary power-off reason (`BIT(7)` = `STAGE3`/S3, `BIT(6)` = `OTST3`, `BIT(5)` = `UVLO`, `BIT(4)` = `TFT`, `BIT(3)` = `CHARGER`, `BIT(2)` = `AVDD_RB`) |
| `0x080E` | `0x0e` | `PON_SOFT_RESET_REASON1` | Soft/warm reset reason (`BIT(1)` = `PS_HOLD`; verified via Reset 13 `SW_INITIATED` `0x02000000` in `bb10-reset-boot17.txt`) |
| `0x0854..0x0858` | `0x54..0x58` | `PON_PMIC_WD_RESET_*` | Watchdog S1/S2 timers (`0x54/0x55`), S2 ctl (`0x56/0x57`), pet register (`0x58`) |
| `0x085A..0x085B` | `0x5a..0x5b` | `PON_PS_HOLD_RST_CTL*` | `PS_HOLD` reset type (`1` = `WARM_RESET`, `4` = `SHUTDOWN`, `7` = `HARD_RESET`) |

> **Note**: Mapping of `PMIC Reset Reason` byte positions (`[31:24]..[7:0]`) to `0x0808..0x080D` and `[31:24]` of `PMIC Reset Reason 2` to `0x080E` is inferred from comparing Reset 12 (`0x88110200` / `0x02000000`) and Reset 13 (`0x98110000` / `0x02000000`, `SW_INITIATED`, `is_hard_after_soft = 1`) in `bb10-reset-boot17.txt` against QPNP PON register offsets; BB10's `reset_cause_8941.c` source is not in this repo.

### 1.2 Byte-by-Byte Comparison

| Byte (Bits) | `0x88110200` | `0x88110400` | `0x98110000` (`SW_INITIATED` ref) | Register / Decoding |
|---|---|---|---|---|
| Byte 3 (`[31:24]`) | `0x88` | `0x88` | `0x98` | PON sequence/fault status flags (inferred; `0x10` bit set when `is_hard_after_soft = 1`) |
| Byte 2 (`[23:16]`) | `0x11` | `0x11` | `0x11` | **`PON_PON_REASON1` (`0x0808`)** = `0x10` (`USB_CHG`, bit 4) \| `0x01` (`HARD_RESET`, bit 0) |
| **Byte 1 (`[15:8]`)** | **`0x02`** | **`0x04`** | **`0x00`** | **`PON_POFF_REASON1` (`0x080C`)**: `0x02` = **`BIT(1)` (`PS_HOLD`)**; `0x04` = **`BIT(2)` (`PMIC_WD`)**; `0x00` = clean/soft |
| Byte 0 (`[7:0]`) | `0x00` | `0x00` | `0x00` | **`PON_POFF_REASON2` (`0x080D`)** = `0x00` (**no** `STAGE3`, `OTST3`, `UVLO`, `TFT`, `CHARGER`, `AVDD_RB`) |
| `Reason 2 [31:24]` | `0x02` (Reset 12) | *(check BB10 log)* | `0x02` | **`PON_SOFT_RESET_REASON1` (`0x080E`)** = `0x02` (`BIT(1)` = `PS_HOLD`) |

### 1.3 IMEM Cookie & `Boot Reason = 5`

In `bb10-reset-boot17.txt`, `Boot Reason = 5 system reset` co-occurs with:
- `ASIC Reset Reason = 0x00000000`, `watchdog_bark = 0`, `trustzone reset type = 0x00000000`
- `IMEM COOKIE corrupted : 0 != 9ccf9740`, `track_flag = 0x2`

Because PM8941 is configured for `HARD_RESET` (`PON_PS_HOLD_RST_CTL` type `7`) rather than `WARM_RESET` (`1`), **both** `PS_HOLD` and `PMIC_WD` power-cycle PM8941 and zero IMEM / `ramoops` (`0x013fc000`, per [`parts/02-boot-glue/DESIGN.md`](../02-boot-glue/DESIGN.md)). That is why `boot48..74/pstore` are all empty and why BB10 sees a corrupted IMEM cookie (`0`) and classifies the reboot as `Boot Reason 5`.

### 1.4 A third code: `0x08100200` (boot 83, run 111, run 112)

BB10 gives two records after these resets: `0x98110000 / 0x02000000` and `0x08100200 / 0x00000000` (Boot Reason 5).

| Byte | Value | Meaning (table 1.2) |
|---|---|---|
| Byte 2, `PON_REASON1` | `0x10` | `USB_CHG` only. The `HARD_RESET` bit is **not** set, but it is set in `0x88110200` |
| Byte 1, `POFF_REASON1` | `0x02` | `PS_HOLD`, the same as the older silent resets. It is not the PMIC watchdog (`0x04`) |
| Byte 0, `POFF_REASON2` | `0x00` | No low voltage, no PMIC over-temperature, no stage 3 |

A possible explanation is that the PMIC went fully off and the USB cable started it again. This is not proven.

| Start | Reset | What was seen |
|---|---|---|
| Boot 83, 2026-12-15 | at about 340 s | Idle, 48-55 °C, radio off |
| Run 111, 2026-12-23 19:48:50 | after 88,675 s (about 24.6 h) | Battery full, 39.8 °C. The overlay plane setting from the display test was still on |
| Run 112, 2026-12-24 11:24 | log ends at 54.0 s | After a real battery pull. The log ends at the start of hwcomposer and surfaceflinger |

- In runs 111 and 112 the log has no `mb-end` line, no reboot message, no kernel error and no heat message before the end.
- The kernel log on the card is written immediately (README.md, boot 82), so its end is the reset time within about 1 s.
  BB10's clock shows its start 45 s after the last line in run 112, and 37 s after it in run 111.
- Boot 68 (`0x88010200`, about 50 s) and boot 82 (52 s) also ended at the start of the display services. So this point
  is seen three times. In boot 68 the next start with the same files was good.
- Run 112 against the good start of run 111, first 47 s: the kernel's CPU, clock and voltage lines are the same.
  Different: the battery charged from 46.5 s, and Android repaired its data partition (with success).
- Run 112 was the first start with the new launcher (parts/08-launcher). See run 113.
- The cause is not known.

### 1.5 Run 113 (2026-12-24): stopped at 138.8 s with no reset

- Second start with the new launcher, after a real battery pull (two refusals, `verify kernel ... content mismatch`; the
  third try started Android). Wi-Fi at 73 s, `boot_completed` at 126.7 s, rear camera up at 134.9 s.
- The card log stops at 138.82 s, at `insmod q6routing.ko` (sound start). Good starts go on from there in 0.2 s. The log has
  no error before the stop.
- About 30 minutes later the screen was black, with no touch, no keyboard and no Wi-Fi. BB10 did not come back by
  itself, so the PMIC pets probably continued: a part of the kernel was still alive. A stop of the memory card, which
  holds Android and the log, would look like this. This is not proven.
- BB10 then gave `0x98100000 / 0x00100000` ("TFT watchdog") and `0x08100000 / 0x00200000` ("power loss").
- Not the cause of a difference: the L2 cache clock is 1728 MHz at the start in runs 110 to 113.
- Different: `boot_completed` came at 126.7 s; runs 109, 110 and 111 needed 110 to 113 s. The delay is after 53 s.
- Two bad starts of two with the new launcher. With the old one, the Mac did not find Android after 8 of 22 starts since
  2026-12-17 (for different reasons). So this can be chance.
- Control start, run 114 (same day, old launcher, same kernel, dtb, initrd and card): `boot_completed` at 117.7 s, sound
  drivers loaded at 128 s, ADSP up. A watch of 20 minutes (to 1,332 s) was clean: 42 of 42 answers over Wi-Fi, no reset,
  no `rxctl` timeout and no card error. It then ran to 14,486 s (4 h) and ended by a normal `adb reboot`. The old launcher stays on the phone. One good start is not proof against the new
  one: 2 bad of 2 with it, against 8 of 22 (not found) before.
- To record the kernel log when the card stops, keep `adb shell dmesg -w` open over Wi-Fi from the start. The Mac's adb can say
  "No route to host" while the port is open; restart the adb server then.

---

## 2. Mechanisms in Our Stack

### 2.1 Mechanisms Producing `0x88110400` (`PON_POFF_REASON1_PMIC_WD`, ~100 s after pets stop)

[`passport-handoff.c`](../../upstream/passport-kernel/drivers/soc/qcom/passport-handoff.c) pets PMIC registers `0x1644` and `0x0858` (`PH_PET_VAL = 1`) once per second inside `ph_watch_fn` (`usleep_range_idle(1000000, 1010000)`) only while `same >= 3 && !ph_dead()`. Note [`spmi-pmic-arb.c`](../../upstream/passport-kernel/drivers/spmi/spmi-pmic-arb.c#L615-L619) blocks PON control writes (`0x085a`, `0x085b`, etc.) with `-EPERM`, so Android cannot disarm PMIC WDT directly; stopping pets causes BB10 recovery ~100 s later.

1. **`mb-end-android` clean shutdown / Android reboot triggers**:
   - [`init.passport.boot.rc`](../02-boot-glue/init.passport.boot.rc) runs `mb-end-android "android ${sys.powerctl:-unknown}"` `on shutdown`.
   - [`mb-end-android`](../02-boot-glue/mb-end-android) writes `1` to `deadman`, unbinds `passport-handoff`, and executes `sleep 120`.
   - Any unexpected `sys.powerctl` event (such as RIL **`reboot,SIM is added.`** in boots 45, 48, 54, or `adb reboot` in boot 51) follows this path and produces **`0x88110400`** ~100 s after unbind.
2. **Deadman timeout during `s2idle` or hung `passport-alive`**:
   - [`init-wrapper`](../02-boot-glue/init-wrapper) arms `deadman=180` (`kx.deadman=N`, 60..3600).
   - [`passport-boot.sh`](../02-boot-glue/passport-boot.sh) (`alive-loop`) writes `echo 1 > $P/alive` every 15 s (only if `setprop vendor.passport.alive $now` succeeds, and stops if `sys.powerctl` is non-empty).
   - [`merged-base.config`](../01-kernel-config/results/merged-base.config) sets **`CONFIG_SUSPEND=y`** and **`CONFIG_SUSPEND_FREEZER=y`**. During `s2idle`, the freezer stops all userspace threads including `passport-alive`, while hrtimers/`jiffies` still advance on wake/tick. Any continuous `s2idle` stretch (or CPU starvation/property-service stall) ≥ 180 s latches `static bool dead = true` permanently inside `ph_dead()`, logging `passport-handoff: deadman: no alive write for 180 s, PMIC pets stop (BB10 in ~100 s)` and resetting with **`0x88110400`** ~100 s later.
3. **`maxrun` or `boot_budget` expiry**:
   - `init-wrapper` sets `maxrun=2400` (40 min) when `kx.test=1` (`0` otherwise), latching `ph_dead()` at `ph_start + m*HZ`.
   - `passport-boot.sh` enforces `boot_budget=1200` (20 min) if `sys.boot_completed != 1`, stopping `alive` writes so `deadman` fires 180 s later.
4. **Kernel panic, softlockup, or hung task halt**:
   - `merged-base.config` sets `CONFIG_PANIC_TIMEOUT=10`, `CONFIG_BOOTPARAM_SOFTLOCKUP_PANIC=1`, `CONFIG_BOOTPARAM_HUNG_TASK_PANIC=1`, `# CONFIG_PANIC_ON_OOPS is not set`.
   - If the kernel halts/locks up or `panic()` stops `ph_watch_fn` (or `msm-poweroff` fails/is blocked or waits 10 s after `ps_hold` write is ignored/altered), PMIC pets cease and **`0x88110400`** fires ~100 s later. (If `emergency_restart()` runs `do_msm_poweroff()` and `PS_HOLD` succeeds, that yields `0x88110200` instead; see below.)
5. **Non-fatal oops killing `ph_watch_fn` or kworker/timer starvation**:
   - With `CONFIG_PANIC_ON_OOPS` unset, an oops in `ph_watch_fn` or an SPMI wedge (`wait_for_completion` / IRQ storm) can freeze `ph_watch_fn` without immediately panicking, tripping PMIC WDT (`0x88110400`) after ~100 s.

### 2.2 Mechanisms Producing `0x88110200` (`PON_POFF_REASON1_PS_HOLD`, immediate drop)

1. **TrustZone watchdog (`bide-msm8x60`) bite**:
   - Per [`docs/findings.md`](../../docs/findings.md), TZ resets the SoC in **2–10 min** if unkicked (BB10 `bide` kicks every 8 min).
   - [`passport-handoff.c`](../../upstream/passport-kernel/drivers/soc/qcom/passport-handoff.c#L282-L298) kicks via `PH_TZ_FN_ID = 0x0003F840` every `ph_cfg.tzperiod = 240 s`.
   - **Critical gap**: `ph->tz_counter` is incremented *before* `ph_tz_smc()`, and `ph_tz_fn()` only calls `ph_count_failure()`, which logs once every **`PH_FAIL_LOG_EVERY = 64`** failures (~4.2 hours). `"TZ kick refused: status %u"` is only printed when `ph_tz_smc()` returns `0` with `c->status != 0`. If `ph_tz_smc()` returns an error (or if TZ stops accepting `0x0003F840` tokens after a state change, or if `tzperiod=240` + `s2idle` clock drift exceeds TZ's window), TZ drops `PS_HOLD` (**`0x88110200`**) silently.
2. **Hardware power / rail / battery transient (outside PM8941 `UVLO`)**:
   - Because BB10 *alone* on cable power also reset once with **`0x88110200`** at 35–36 °C ([`HANDOFF.md`](../../HANDOFF.md#L366-L371)), a non-Linux hardware fault exists: e.g. `VPH_PWR` / battery connector resistance dip or PMIC SMPS rail (`vdd_cx` / `vdd_mx` / Krait S5) transient that browns out MSM8974 / RPM (causing `PS_HOLD` to fall) *without* dipping `VPH_PWR` below PM8941's `PON_POFF_REASON2_UVLO` threshold (`POFF_REASON2 = 0x00`). Charging heat/current switching can exacerbate connector or SMBB transient behavior.
3. **RPM / Modem / Subsystem crash triggering SoC reset**:
   - On MSM8974, an unhandled RPM abort, `err_fatal` on modem/DSP when subsystem restart (`SSR`) is disabled or escalates to whole-SoC reset, or bus/SPMI fault drops `PS_HOLD` cleanly from the PMIC's perspective (**`0x88110200`**).
   - Relevant evidence: boots 66, 73, 74 ended immediately after bursts of `WARNING: drivers/spmi/spmi-pmic-arb.c:931 at pmic_arb_chained_irq` and `spmi-pmic-arb: masked unowned apid 40` / `apid 43` (e.g., at `3785.329544 s`). Unowned SPMI peripherals (owned by TZ/RPM/modem) losing or flooding interrupts can accompany RPM/PMIC-arbiter contention right before an RPM-initiated `PS_HOLD` drop.
4. **KPSS APCS watchdog bite (`CONFIG_QCOM_WDT=y`) or direct `msm-poweroff`**:
   - [`drivers/watchdog/qcom-wdt.c`](../../upstream/passport-kernel/drivers/watchdog/qcom-wdt.c) can bite on hard lockup if enabled, and [`drivers/power/reset/msm-poweroff.c`](../../upstream/passport-kernel/drivers/power/reset/msm-poweroff.c) (`do_msm_poweroff()`) writes `0` to `msm_ps_hold` on a `panic()` (`CONFIG_PANIC_TIMEOUT=10`) or `machine_restart()` that bypasses `mb-end-android` (e.g., `SysRq+b`, `reboot -f`, or kernel crash).
5. **MSM8974 SoC TSENS thermal trip (`PS_HOLD` assertion)**:
   - Unlike PM8941 die over-temp (`OTST3`, which sets `POFF_REASON2 BIT(6)` and is **0** here), MSM8974's internal TSENS/APCS thermal hardware pulls `PS_HOLD` low directly at critical junction temperature (~115–125 °C) — which appears as **`0x88110200`**. However, measured resets at 35–36 °C make TSENS unlikely for the cool resets.

---

## 3. Distinguishing Causes From Existing Logs

Because `HARD_RESET` clears `0x013fc000` (`pstore` is always empty after Boot Reason 5, as seen across `boot48..74/pstore`), use **four existing sources together**:

| Signal / Check | `0x88110400` (`PMIC_WD`) | `0x88110200` (`PS_HOLD`) | Notes / Where to Look |
|---|---|---|---|
| **BB10 `reset_cause` (`Boot Reason 5`)** | Byte 1 = `0x04` (`0x88110400`) | Byte 1 = `0x02` (`0x88110200`) | Authoritative split between ~100 s pet loss vs immediate `PS_HOLD` drop |
| **Delta: BB10 reset time − last `dmesg.log` / `state.log` / `kmsg.txt` line** | **~95–110 s** (or `100 s + deadman` if userland froze silently) | **~0–15 s** (instantaneous hardware/TZ/RPM drop) | Live Mac logs (`bootN/dmesg.log`, `state.log`, `logcat.log`) or SD FAT `android-logs/boot-N/kmsg.txt` (`-o sync,dirsync` via `kx.klog=1`) |
| **`mb-end:` / `unbinding passport-handoff` in `dmesg.log`** | Present (`android reboot,shell`, `SIM is added.`, etc.) | Absent (unless `PS_HOLD` dropped *during* `sleep 120`) | Check last 30 lines of `dmesg.log` & `logcat.log` (`sys.powerctl`) |
| **`deadman:` / `maxrun:` `pr_emerg` in `dmesg.log`** | Present (`deadman: no alive write for N s, PMIC pets stop`) | Absent | Note: `kmsg` stops emitting `deadman` *only* if kernel itself wedged or `s2idle` stayed asleep |
| **`Suspending console(s)` / `platform_pm_suspend` before gap** | Strong match if gap between suspend and next activity ≥ `180 s` | Unlikely unless TZ kick missed during a long > 8 min suspend | Seen repeatedly in `boot66`, `boot71`, `boot73`, `boot74` (`dmesg.log`) |
| **`pmic_arb_chained_irq` / `masked unowned apid` storm at end** | Possible only if storm wedged kernel `ph_watch_fn` | Strong signal of SPMI/RPM/subsystem contention right before `PS_HOLD` | Observed at end of `boot66`, `boot73`, `boot74` (e.g., `apid 40`, `apid 43` at `3785.329544 s`) |
| **`TZ kick refused` in `dmesg.log`** | No | Confirms TZ SMC token/state failure | Missing message does **not** rule out TZ failure (`ph_count_failure` suppresses 63/64 errors!) |
| **BB10 `reset_cause` temp & state vs `state.log`** | Any temp; occurs after `boot_budget`/`maxrun`/idle sleep | If cool (35–36 °C) on BB10 alone → hardware rail/TZ | Also check `HANDOFF.md` discrepancy example: boot 54 logged `mb-end: SIM is added.` yet `HANDOFF.md` noted `0x88110200` |

---

## 4. Ranked Causes & Cheap Reversible Tests

| Rank | Cause | Target Code | Evidence Fit | Cheap Reversible Phone Test (for phone driver) |
|---|---|---|---|---|
| **1** | **Hardware `VPH_PWR` / battery / SMPS rail transient** (outside PM8941 `UVLO`) | `0x88110200` | **Highest** for random 9–90 min cool/warm resets: BB10 *alone* hit `0x88110200` at 35–36 °C on cable power, proving an OS-independent `PS_HOLD` drop with `POFF_REASON2 = 0x00`. | Run BB10-only idle/stress test both on **battery-only** (fully seated, known-good battery) and **5 V / 500–700 mA USB cable** (low charging current, see [`CHARGE-LIMIT.md`](CHARGE-LIMIT.md)) to isolate battery contact vs SMBB switching vs thermal contribution. |
| **2** | **Silent TZ watchdog (`bide-msm8x60`) kick failure or window miss** | `0x88110200` | Fits random 9–90 min resets on cool/warm phone if an SMC call returns an error (unlogged 63/64 times) or `s2idle` stretches wall-clock time past TZ's ~8–10 min deadline (`tzperiod=240 s`). | Keep screen/wakelock awake (`kx.nosleep` or `/sys/power/wake_lock`), set `tzperiod=120` temporarily via sysfs (`passport-handoff`), and log *every* `ph_tz_smc()` non-zero return + `tz_counter` + wall-clock gap; observe if `0x88110200` frequency drops to zero on Android. |
| **3** | **`s2idle` freezing `passport-alive` past `deadman=180`** | `0x88110400` | Directly explained by code (`CONFIG_SUSPEND_FREEZER=y` + `deadman=180`) and repeated `platform_pm_suspend` entries in `boot66`/`71`/`73`/`74`. Any unplug/idle sleep ≥ 3 min permanently triggers **`0x88110400`**. | Hold a persistent test wakelock (`echo deadman_test > /sys/power/wake_lock`) *or* test `kx.deadman=900` (`bootargs`) for a 2-hour run. If `0x88110400` disappears while `0x88110200` remains, `s2idle` vs `deadman` caused the `0x88110400` events. |
| **4** | **Unintended `sys.powerctl` (`SIM is added.`, `adb reboot`, `maxrun`/`boot_budget`)** | `0x88110400` | Directly proven in `boot45`, `boot48`, `boot51`, `boot54` (`dmesg.log` shows `mb-end: android reboot,...` → `deadman: no alive write for 1 s`). | Grep `logcat.log` / `dmesg.log` for `sys.powerctl` and `mb-end:` on every `0x88110400` boot; verify `kx.test=1` (`maxrun=2400`) is off for endurance runs and disable/ignore `SIM is added.` RIL reboot property trigger during testing. |
| **5** | **RPM / Modem / Unowned SPMI contention (`apid 40`/`43`)** | `0x88110200` | `boot66`, `boot73`, `boot74` end right after `pmic_arb_chained_irq` + `masked unowned apid 40`/`43` bursts; modem was active in boot 33 (`0x88110200`). | Boot Android with modem/RILD disabled (`airplane mode` / no `rild` / no `BAM-DMUX` bringup) for 90+ min and compare reset rate and `spmi-pmic-arb` warnings. |
| **6** | **Kernel panic (`PANIC_TIMEOUT=10`) / softlockup / hung task** | `0x88110200` (if `do_msm_poweroff` runs) or `0x88110400` (if wedged) | `merged-base.config` enables softlockup & hung-task panics with 10 s timeout; hard reset clears `pstore`. | Boot with `kx.klog=1` (`sync,dirsync` `kmsg.txt`) + `no_console_suspend` (temporarily) + compare exact MAC log timestamp vs BB10 reset timestamp (`~0–10 s` panic vs `~100 s` hang). |
| **7** | **KPSS APCS WDT (`qcom-wdt`)** | `0x88110200` | Enabled (`CONFIG_QCOM_WDT=y`); would only fire on severe core/IRQ wedge. | Temporarily check `/dev/watchdog` / `qcom_wdt` bark/bite status or boot with `nowayout`/wdt logging; unlikely if `dmesg` shows active logging until reset. |
| **8** | **SoC TSENS critical over-temperature** | `0x88110200` | Lowest overall fit because cool (35–36 °C) resets also show `0x88110200`, and `POFF_REASON2` `OTST3` is `0`. | Check final `state.log` TSENS zone temperatures; rule out unless `TSENS > 105 °C` precedes a warm-only reset. |

---

## 5. Not Verified on the Phone

- **BB10 `reset_cause_8941.c` source code** is not in this repository: byte positions `[31:24]` (`0x88` vs `0x98`) and exact mapping of `PMIC Reset Reason` / `PMIC Reset Reason 2` to `0x0808..0x080E` are **inferred** by cross-referencing `bb10-reset-boot17.txt` Reset 12 vs Reset 13 against [`pm8916_wdt.c`](../../upstream/passport-kernel/drivers/watchdog/pm8916_wdt.c) and [`pm8941-pwrkey.c`](../../upstream/passport-kernel/drivers/input/misc/pm8941-pwrkey.c).
- **Reset-side verification**: No phone commands (`adb`, `ssh`, `fastboot`) were run during this analysis; the cheap tests in Section 4 have not yet been executed on the device, and the exact reason `boot54` logged `mb-end: SIM is added.` while `HANDOFF.md` noted `0x88110200` (whether `PS_HOLD` fired during `sleep 120` or the note came from an adjacent boot) was not re-checked on hardware.
