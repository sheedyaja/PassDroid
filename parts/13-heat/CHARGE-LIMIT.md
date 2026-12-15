# BlackBerry Passport Charge Current Limit (500–700 mA)

## Summary

- **Charger IC:** Qualcomm **PM8941 internal SMBB** (Switch-Mode Battery Charger and Boost) on **SPMI SID 0 (`0-00`), peripheral base `0x1000`**. There is **no external I2C charger IC** on the Passport (`blsp1_i2c3` `0x36` is only the read-only Maxim MAX17047 fuel gauge; `charger@2800` is the disabled PM8941 coin-cell charger; `CONFIG_CHARGER_BQ24190=m` is an unused config leftover).
- **Current Android setup:** `&smbb` (`charger@1000`, `qcom_smbb`) is `status = "disabled"` in the DT even though `CONFIG_CHARGER_QCOM_SMBB=y` is built in, because `CONFIG_SPMI_PASSPORT_GATE=y` (`drivers/spmi/spmi-pmic-arb.c`) blocks unwhitelisted PMIC writes (`-EPERM`). Android exposes `max170xx_battery` (`max17042_battery.ko`, read-only fuel gauge) and `passport-usbin` (`parts/09-v03/usbin/passport-usbin.c`, installed in boot 27 on `zImage-5`).
- **What `zImage-5` + `passport-usbin` v0.3 already allow:** Patch `parts/09-v03/06-7606e88f.patch` (compiled into `zImage-5`, not in the read-only `upstream/passport-kernel/` clone) allows exactly two charger writes on SID 0: `0x1344` (`IUSB_MAX`) = `0x0f` (`1500 mA` only) and `0x1049` (`CHG_CTRL`) = `0x80` (charging on) or `0x00` (charging off). BB10 leaves `MaxInputCurrent = 1500 mA`, `MaxChargeCurrent = 1700 mA`, `MaxSystemVoltage = 4350 mV`, `MinSystemVoltage = 3200 mV`, producing ~0.7–1.0 A net battery charging in Android.
- **Best target register for 500–700 mA:** Cap **`IBAT_MAX` (`0x1044`)** rather than `IUSB_MAX` (`0x1344`) alone. Because Android's current idle/light-active draw is ~480–850 mA, capping `IUSB_MAX` to 500–600 mA starves `VPH_PWR` and triggers battery discharge on load spikes; capping `IBAT_MAX` to 500–700 mA lets USB supply system load while throttling battery charge current and PMIC buck dissipation. Note that any write to `0x1044` or non-`0x0f` values of `0x1344` requires a narrow, explicitly approved addition to `CONFIG_SPMI_PASSPORT_GATE` (`AGENTS.md` Hard Rule 2).
- **Silent resets (`0x88110200`) context:** `HANDOFF.md` records that the same Boot Reason 5 / PMIC `0x88110200` reset also occurred in **BB10 alone** while sitting on cable power (charging, battery 35–36 °C). Lowering charge current directly cuts PM8941 buck heat and battery $I^2R$ heating as a clean A/B test, though it may not eliminate hardware/pack/connector causes on its own.

---

## 1. Charger IC & Current Android Setup

Evidence across the workspace confirms the **PM8941 SMBB** is the sole main charger:

1. **Device tree (`upstream/Blackberry-10-Linux-Passport/launcher/dts/qcom-msm8974pro-blackberry-passport.dts` and `<workspace>/cool/c51.dts`):**
   - On SPMI SID 0, `charger@1000` (`compatible = "qcom,pm8941-charger"`, `&smbb`) and `charger@2800` (`compatible = "qcom,pm8941-coincell"`) are both `status = "disabled"`.
   - Active I2C devices are only `blsp1_i2c2` (`0xf9924000`, `touchscreen@67`), `blsp2_i2c3` (`0xf9965000`, `touchpad@20`), and `blsp1_i2c3` (`0xf9925000`, `battery@36`, `maxim,max17047`, `shunt-resistor-micro-ohms = <10000>`). All other QUP I2C buses (`f9923000`, `f9928000`, `f9964000`, `f9967000`, `f9968000`) are `status = "disabled"`. No external SMB/BQ/TI charger IC exists on any bus.
2. **Kernel config & driver build (`parts/01-kernel-config/results/merged-base.config`, `merged-optin.config`):**
   - `CONFIG_CHARGER_QCOM_SMBB=y` is built in, `CONFIG_BATTERY_MAX17042=m`, `CONFIG_SPMI_PASSPORT_GATE=y`, and `CONFIG_DEBUG_FS=y` (`CONFIG_DEBUG_FS_ALLOW_ALL=y`). `CONFIG_CHARGER_BQ24190=m` is present only as an unused module with no DT node.
3. **Downstream & BB10 references (`<workspace>/ref-wseries/dev/rootdir/init.qcom.rc`, `<workspace>/batt.txt`):**
   - The MSM8974 reference device tree uses Qualcomm's downstream `qpnp_charger` driver (the downstream counterpart of mainline `qcom_smbb` for PM8941 SMBB).
   - BB10 PPS status (`batt.txt`) reports BB10's normal wall/host charger configuration:
     - `MaxInputCurrent = 1500` mA (`ActualLimit_I = 1500` mA)
     - `MaxChargeCurrent = 1700` mA
     - `MaxSystemVoltage = 4350` mV
     - `MinSystemVoltage = 3200` mV
4. **Passport Linux / Android power supplies (`parts/07-connectivity-power/DESIGN.md`, `parts/09-v03/`):**
   - `max17042_battery.ko` (plus `max17042-present.patch` forcing `present = 1`) registers `max170xx_battery`.
   - `passport-usbin.ko` v0.3 (`parts/09-v03/usbin/passport-usbin.c`) binds to SPMI device `0-00` under `qcom,spmi-pmic-arb` / `spmi-0`, polls `USB_INT_RT_STS` (`0x1310`) and `DC_INT_RT_STS` (`0x1410`) every 1000 ms, and exposes `passport-usbin` (`online`).
   - With `zImage-5` (`parts/09-v03/06-7606e88f.patch`), when `online == 1` and `CHG_CTRL` bit 7 (`CHG_EN`) is 0, `passport-usbin` (`charge_writes=3` default) writes `0x1344 = 0x0f` (1500 mA) and `0x1049 = 0x80` (`CHG_EN`), which resulted in ~0.7–1.0 A battery charging in Android (`HANDOFF.md` boot 27).

---

## 2. PM8941 SMBB Registers & Driver Strategy

### 2.1 Relevant PM8941 SMBB Registers (SPMI SID 0 / `0-00`, base `0x1000`)

From `upstream/passport-kernel/drivers/power/supply/qcom_smbb.c` and `parts/09-v03/06-7606e88f.patch`:

| Register (Abs on SID 0) | Name (`qcom_smbb.c`) | Encoding / Bits | BB10 / `zImage-5` Gate Status | Role for 500–700 mA Cap |
|---|---|---|---|---|
| `0x1040` | `SMBB_CHG_VMAX` (`VDD_MAX`) | `3240 + val * 10` mV | `4350 mV` (`0x6f`), **Denied** (keep RO) | Max charge voltage — never touch |
| `0x1041` | `SMBB_CHG_VSAFE` (`VDD_SAFE`) | `3240 + val * 10` mV | Hardware upper clamp for `VMAX`, **Denied** (keep RO) | Hardware protection — never touch |
| **`0x1044`** | **`SMBB_CHG_IMAX` (`IBAT_MAX`)** | `qcom_smbb.c`: `val * 50` mA (`200..3000` mA), hw-clamped to `ISAFE` *(verify offset vs `100 + val * 50` mA in Step 1)* | BB10 sets `1700 mA`, **Denied** in `zImage-5` | **Primary cap knob:** limits battery charge current while `VPH_PWR` still powers the system |
| `0x1045` | `SMBB_CHG_ISAFE` (`IBAT_SAFE`) | Same scale as `IBAT_MAX` | Hardware upper clamp for `IBAT_MAX`, **Denied** (keep RO) | Hardware protection — never touch |
| `0x1047` | `SMBB_CHG_VIN_MIN` | `3400 + val * 50` mV (`val <= 42`) | **Denied** (keep RO) | Input AICL / UVLO floor — never touch |
| **`0x1049`** | **`SMBB_CHG_CTRL`** | Bit 7 (`0x80`) `CHG_EN`; Bit 0 (`0x01`) `ON_BAT_FORCE` (**never set**) | **Allowed** in `zImage-5`: `{0x80, 0x00}` only | Zero-build A/B test to pause charging (`0x00`) or re-enable (`0x80`) |
| `0x1052` | `SMBB_CHG_VBAT_WEAK` | `2100 + val * 100` mV | BB10 `3200 mV` (`0x0b`), **Denied** (keep RO) | Pre-charge threshold — never touch |
| `0x1060` | `SMBB_CHG_TCHG_MAX_EN` | Bit 7 `TCHG_MAX_EN` | **Denied** (keep RO) | Hardware safety timer — keep BB10's setting |
| `0x1065` | `SMBB_CHG_WDOG_EN` | Bit 7 `WDOG_EN` | **Denied** (keep RO) | Charger safety watchdog — keep BB10's setting |
| `0x1208` | `SMBB_BAT_PRES_STATUS` | Bit 7 `BAT_PRES` | Read-only | Diagnostics |
| `0x1209` | `SMBB_BAT_TEMP_STATUS` | Bit 7 `TEMP_OK`, Bit 6 `HOT` | Read-only | Diagnostics (`batt_therm` hardware comparator) |
| `0x1249` | `SMBB_BAT_BTC_CTRL` | Comparator & JEITA range bits | **Denied** (keep RO) | Thermistor hardware shutdown — never touch |
| `0x1310` | `USB_INT_RT_STS` | Bit 1 `IN_VALID`, Bit 2 `CHG_GONE` | Read-only | Polled by `passport-usbin` (`0x3` plugged, `0x7` unplugged) |
| **`0x1344`** | **`SMBB_USB_IMAX` (`IUSB_MAX`)** | `qcom_smbb.c`: `val < 2 -> 100 + val * 50` mA; `val >= 2 -> val * 100` mA (`200..2500` mA) | **Allowed** in `zImage-5`: `{0x0f}` (`1500 mA`) only | **Secondary cap knob:** total USB bus input current (buck + system + charge) |
| `0x1410` | `DC_INT_RT_STS` | Bit 1 `IN_VALID` | Read-only | Polled by `passport-usbin` |
| `0x1444` | `SMBB_DC_IMAX` (`IDC_MAX`) | Same as `SMBB_USB_IMAX` | **Denied** (keep RO) | DC-in path |
| `0x1601` | `SMBB_MISC_REV2` | Hardware revision (`val + 1`) | Read-only | Identifies PM8941 SMBB silicon rev |
| `0x1644` | PMIC watchdog pet | `0x01` only | **Allowed** (`0x01`) | Do not interfere |

**`SEC_ACCESS` note:** Neither `IBAT_MAX` (`0x1044`) nor `IUSB_MAX` (`0x1344`) requires writing a `SEC_ACCESS` (`0xD0 = 0xA5`) register. `qcom_smbb.c` writes both directly via `regmap_write()` (only the `#if 0` `SMBB_USB_REV_BST` block uses `0x3d0`), and `passport-usbin` v0.3 proved direct single-byte writes to `0x1344` and `0x1049` on hardware.

### 2.2 Exact Register Values for 500–700 mA (and Intermediate Steps)

| Target Current | `IUSB_MAX` (`0x1344`, proven formula `val * 100` mA) | `IBAT_MAX` (`0x1044`, `qcom_smbb.c`: `val * 50` mA) | `IBAT_MAX` (`0x1044` if `100 + val * 50` mA — verify in Step 1) |
|---|---|---|---|
| **500 mA** | `0x05` | `0x0a` | `0x08` |
| **600 mA** | `0x06` | `0x0c` | `0x0a` |
| **700 mA** | `0x07` | `0x0e` | `0x0c` |
| **1000 mA** | `0x0a` | `0x14` | `0x12` |
| **1200 mA** | `0x0c` | `0x18` | `0x16` |
| **1500 mA** | `0x0f` *(BB10 / v0.3 value)* | `0x1e` | `0x1c` |
| **1700 mA** | — | `0x22` *(BB10 value check)* | `0x20` *(BB10 value check)* |

**Why verify `0x1044` before writing:** Mainline `qcom_smbb.c` uses `smbb_bat_imax_fn(index) = index * 50000` uA, while some downstream PM8941 SMBB variants encode `IBAT_MAX` with a +100 mA base offset (`100 + index * 50` mA). Because BB10 sets `MaxChargeCurrent = 1700 mA` (`batt.txt`), a single read-only dump of `0x1044` resolves it immediately: `0x22` means `val * 50 mA`, whereas `0x20` means `100 + val * 50 mA`.

### 2.3 Why NOT Enable Mainline `qcom_smbb` (`&smbb`)

Do **not** enable `charger@1000` (`&smbb`) in the DT:
- `smbb_charger_probe()` (`qcom_smbb.c:967-993`) unconditionally executes `smbb_charger_setup[]`, which:
  - **Disables the safety timer** (`SMBB_CHG_TCHG_MAX_EN = 0`)
  - **Disables the charger watchdog** (`SMBB_CHG_WDOG_EN = 0`)
  - **Overwrites JEITA battery temp comparator ranges** (`SMBB_BAT_BTC_CTRL`)
  - Overwrites `SMBB_CHG_IBAT_TERM_CHG`, `SMBB_CHG_CFG`, `SMBB_BUCK_REG_MODE`, `SMBB_USB_ENUM_TIMER_STOP`, `SMBB_MISC_BOOT_DONE`, and requests 8 SPMI interrupts
  - Exposes writable `POWER_SUPPLY_PROP_VOLTAGE_MAX` (`VDD_MAX`, `0x1040`) and `CURRENT_MAX` to Android health/userspace
- All of those writes fail `-EPERM` under `CONFIG_SPMI_PASSPORT_GATE=y` (causing `smbb_charger_probe()` to abort), and opening the gate for `qcom_smbb` would weaken BB10's hardware protections (`VDD_MAX`, safety timer, BTC thermal cutoff).

### 2.4 Recommended Driver Path (Bounded Gate + `passport-usbin` Extension)

Keep `&smbb` disabled and keep all protection registers (`0x1040`, `0x1041`, `0x1045`, `0x1047`, `0x1052`, `0x1060`, `0x1065`, `0x1249`) read-only. If Step 0/Step 1 shows a permanent 500–700 mA cap is desired:

1. **Bounded SPMI gate helper (requires explicit user decision under `AGENTS.md` Hard Rule 2):**
   Modeled on `passport_krait_rail_write_ok()` (`spmi-pmic-arb.c:647-651`), allow only single-byte writes within safe clamped byte ranges:
   - `SID 0, 0x1044` (`IBAT_MAX`), `len == 1`, `buf[0]` inside the verified 500–1700 mA range (`0x0a..0x22` if `val * 50 mA`, or `0x08..0x20` if `100 + val * 50 mA`)
   - Optionally `SID 0, 0x1344` (`IUSB_MAX`), `len == 1`, `buf[0] >= 0x05 && buf[0] <= 0x0f` (`500..1500 mA` — never `< 500 mA` and never `> 1500 mA`)
2. **`passport-usbin` control parameters + crucial v0.3 bug to fix:**
   - Look at `parts/09-v03/usbin/passport-usbin.c:170`:
     ```c
     if (ctrl & r->chg_en)
         return; /* BB10 left charging on: leave its setup alone */
     ```
     Because of this early return, if BB10 handed over with charging already enabled (`CHG_EN = 1`), any charge-cap logic placed below line 170 would be **silently skipped**. Also, unplugging/replugging resets `online` and can make hardware re-latch USB input limits.
   - Any capping code in `passport-usbin` must apply `IBAT_MAX` (and optional `IUSB_MAX`) **independently of whether `CHG_EN` was already set**, both at module load (when `online == true`) and on every `online` `0 -> 1` plug-in edge, and log the previous and read-back values.

---

## 3. Which Current Limit to Cap: `IBAT_MAX` vs `IUSB_MAX`

PM8941 SMBB is a power-path switching charger:

```
USBIN (5 V, limited by IUSB_MAX 0x1344)
   │
   ▼
[ Switching Buck ] ──► VPH_PWR / VSYS (~3.7–4.35 V)
                           ├──► System Load (SoC, display, Wi-Fi, modem: ~480–850+ mA)
                           └──► BATFET (limited by IBAT_MAX 0x1044) ──► Battery
```

- **Why capping `IBAT_MAX` (`0x1044`) to 500–700 mA is the primary recommendation:**
  - USB keeps supplying the full Android system load (so `VPH_PWR` stays up without pulling current from the battery during CPU/GPU/Wi-Fi bursts), while battery charging is throttled from `1700 mA` (observed `~700–1000 mA` net in Android) down to `500–700 mA`.
  - Directly reduces battery heating ($I^2R$) and cuts peak buck load by ~300–500 mA without risking brownout or supplemental discharge.
- **Why capping `IUSB_MAX` (`0x1344`) alone to 500–700 mA is problematic right now:**
  - At ~85–90% buck efficiency, `5 V * 500 mA = 2.5 W` delivers only `~2.2 W`, which is `~550 mA` at `4.0 V` `VPH_PWR`.
  - Android currently draws **~480 mA screen-off idle** and **~500–850 mA in light active use** (`<workspace>/heat/battery-run.log`).
  - Therefore, setting `IUSB_MAX = 500–600 mA` leaves ~0 mA for charging and puts the phone into frequent **supplemental mode** (battery discharging while plugged in whenever CPU or Wi-Fi spikes).
  - If you also want to lower `IUSB_MAX` to cap total PM8941 buck heat, pair `IBAT_MAX = 500–700 mA` with **`IUSB_MAX = 1000–1200 mA` (`0x0a`–`0x0c`)**, or reserve `IUSB_MAX = 700 mA` (`0x07`) until idle system draw is reduced per `IDLE-POWER-CANDIDATES.md`.
- **Zero-change diagnostic (`CHG_CTRL` `0x1049 = 0x00`):**
  - Already allowed by `zImage-5`'s gate! Turning off `CHG_EN` stops battery charging (`~0 mA` into the cell) while keeping `IUSB_MAX = 1500 mA` powering the system from USB. This immediately tests whether battery charging itself (heat / BATFET / connector IR drop) triggers the `0x88110200` resets.

---

## 4. Safe Step-by-Step Test Plan

All live tests on the phone should start with battery `< 40 °C`, rollback `zImage-5` + original `passport-usbin.ko` preserved on the card, and `dmesg` / `pstore` monitored.

### Step 0 — Immediate A/B test with zero kernel/gate changes (uses existing `zImage-5`)
1. On cable power, load (or reload) `passport-usbin.ko` with `charge_writes=4` (which writes `0x1049 = 0x00` on plug-in; already permitted in `06-7606e88f.patch`):
   - Trigger a plug-in edge (or check `dmesg` for `"charge test off: ctrl was 0x80, rc 0"`).
2. Read `/sys/class/power_supply/max170xx_battery/current_now` and `passport-usbin/online`:
   - Confirm `online` is `1` while `current_now` sits near `0 mA` (not charging at +700–1000 mA, and not discharging steadily).
   - Monitor battery thermistor (`batt_therm`) and PMIC/CPU temperatures and watch whether the `0x88110200` reset stops during cable-connected uptime.
3. Restore normal charging by reloading `passport-usbin.ko` with default `charge_writes=3` and replugging.

### Step 1 — Read-only SMBB register dump (no gate change, no writes)
- **Important guardrail:** Do **not** `cat /sys/kernel/debug/regmap/0-00/registers` — a full 64 KiB regmap read touches every peripheral on PM8941 SID 0 and can trigger side-effect/read-clear registers outside the charger.
- Instead, add a small read-only dump in `passport-usbin` (using its existing `ui.map` regmap on `0-00`) that reads **only** these 13 byte offsets:
  - `0x1040` (`VDD_MAX`), `0x1041` (`VDD_SAFE`), `0x1044` (`IBAT_MAX`), `0x1045` (`IBAT_SAFE`), `0x1047` (`VIN_MIN`), `0x1049` (`CHG_CTRL`), `0x1052` (`VBAT_WEAK`), `0x1208` (`BAT_PRES_STATUS`), `0x1209` (`BAT_TEMP_STATUS`), `0x1310` (`USB_INT_RT_STS`), `0x1344` (`IUSB_MAX`), `0x1410` (`DC_INT_RT_STS`), `0x1601` (`MISC_REV2`).
- Record:
  1. `0x1601` hardware rev (`rev = val + 1`).
  2. `0x1044` raw hex (`0x22` confirms `val * 50 mA` = 1700 mA; `0x20` confirms `100 + val * 50 mA`).
  3. `0x1045` (`IBAT_SAFE`) hardware ceiling.
  4. `0x1344` (`IUSB_MAX`) before and after an unplug/replug.

### Step 2 — Kernel gate + `passport-usbin` patch (requires user sign-off per `AGENTS.md` Rule 2)
1. Patch `drivers/spmi/spmi-pmic-arb.c` with a narrow range-checked rule (like `passport_krait_rail_write_ok()`):
   - Allow `SID 0, addr == 0x1044, len == 1` only for verified byte values between `500 mA` and `1700 mA` (`0x0a..0x22` if Step 1 shows `val * 50 mA`, or `0x08..0x20` if `100 + val * 50 mA`).
   - Optionally widen `SID 0, addr == 0x1344, len == 1` from `{0x0f}` to `buf[0] >= 0x05 && buf[0] <= 0x0f` (`500..1500 mA`).
   - Leave all other charger registers (`0x1040`, `0x1041`, `0x1045`, `0x1047`, `0x1052`, `0x1060`, `0x1065`, `0x1249`, `0x1444`) denied.
2. Extend `passport-usbin.c` with module/sysfs parameters (e.g. `ibat_max_ma` clamped `500..1700`, `iusb_max_ma` clamped `500..1500`, `0` = keep BB10 value) that apply cleanly even if `CHG_EN` (`0x1049` bit 7) is already set, re-apply on cable `online` `0 -> 1` edges, and log pre-write / post-readback values. Keep `zImage-5` as rollback.

### Step 3 — Staged live verification on the phone
1. **700 mA `IBAT_MAX` first (safest):** Load with `ibat_max_ma=700`, leave `iusb_max_ma=0` (`1500 mA`). Verify:
   - Readback of `0x1044` matches `0x0e` (or `0x0c`), no `spmi gate: deny` in `dmesg`.
   - With battery < 80% SoC (in CC phase), `/sys/class/power_supply/max170xx_battery/current_now` stays at or below `+700000` uA.
   - Monitor `batt_therm`, PMIC thermal alarm/VADC, and CPU temp over 30–60 min.
2. **Step down to 500–600 mA `IBAT_MAX`:** Test `ibat_max_ma=600` then `500`; confirm positive net charge current when screen is off, lower peak battery temperature, and no `0x88110200` reset.
3. **Optional `IUSB_MAX` cap:** Test `iusb_max_ma=1000` (`0x0a`) alongside `ibat_max_ma=500`. Check `max170xx_battery/current_now` under load (e.g. UI/YouTube) to confirm USB does not sag into continuous battery discharge; avoid `500–600 mA` `IUSB_MAX` until system idle draw is lowered.
4. **Edge & hand-back checks:** Unplug and replug USB cable (verify `passport-usbin` re-applies the cap), then reboot to BB10 and confirm BB10 restores normal `1500/1700 mA` charging (`batt.txt`) without sticky limits.

---

## 5. Risks & Not Verified Yet

### Risks
1. **PMIC write gate policy (`AGENTS.md` Hard Rule 2):** Any write to `0x1044` or non-`0x0f` values on `0x1344` is blocked (`-EPERM`) on `zImage-5`; changing `spmi-pmic-arb.c` requires explicit user approval and keeping strict value bounds so charger safety limits can never be raised above BB10's values.
2. **`VPH_PWR` starvation / accidental discharge if `IUSB_MAX` is too low:** Because Android currently draws ~480–850 mA, setting `IUSB_MAX = 500–600 mA` will cause the battery to slowly discharge even on a wall charger during CPU/radio spikes.
3. **Off-by-100 mA register formula uncertainty on `0x1044`:** Writing `0x0a` if hardware actually uses `100 + val * 50` yields 600 mA instead of 500 mA (safe, 100 mA higher), whereas writing `0x22` on a `100 + val * 50` chip attempts 1800 mA (harmlessly clamped by `IBAT_SAFE`, unless gate allows it). Step 1's read of BB10's `1700 mA` value removes this ambiguity.
4. **Early-return & replug regression in `passport-usbin.c:170`:** `if (ctrl & r->chg_en) return;` skips writing when BB10 already enabled charging; forgetting to remove that guard for the current-limit write makes the cap silently a no-op on boots where charging started enabled.
5. **Enabling full `qcom_smbb` or dumping full `regmap` debugfs:** Enabling `&smbb` attempts to disable the charger watchdog and safety timer and expose `VDD_MAX`; reading all 64 KiB of `/sys/kernel/debug/regmap/0-00/registers` reads unrelated PM8941 peripherals. Avoid both.
6. **Hardware reset cause may be multi-factor:** Because PMIC Boot Reason 5 / `0x88110200` also reproduced in **BB10 alone** on cable power (`HANDOFF.md`), a 500–700 mA cap reduces thermal and electrical stress during charging, but if the root cause is a degraded battery cell (`StateOfHealth: 85`, 606 cycles in `batt.txt`), loose battery/USB contact, or faulted cable/adapter, resets could still occur (test Step 0 first).
7. **Always keep BB10 protections untouched:** Never whitelist or modify `VDD_MAX` (`0x1040`), `VDD_SAFE` (`0x1041`), `IBAT_SAFE` (`0x1045`), `CHG_CTRL` `ON_BAT_FORCE` (`0x1049` bit 0), `TCHG_MAX_EN` (`0x1060`), `CHG_WDOG_EN` (`0x1065`), or `BTC_CTRL` (`0x1249`).

### Not Verified on the Phone
- Live values of `0x1040`, `0x1041`, `0x1044`, `0x1045`, `0x1047`, `0x1249`, and `0x1601` on this Passport (`IBAT_MAX` formula `val * 50` vs `100 + val * 50` mA).
- Whether `charge_writes=4` (`CHG_CTRL = 0x00`) alters battery temperature or stops `0x88110200` resets during cable-connected idle.
- Net battery current (`max170xx_battery/current_now`) and thermal behavior with `IBAT_MAX` = 500–700 mA and/or `IUSB_MAX` = 1000 mA.
- Whether BB10 cleanly reprograms `IBAT_MAX` back to `1700 mA` upon warm reset back to BB10.
