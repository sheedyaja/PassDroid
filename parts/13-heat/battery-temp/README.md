# Correct battery temperature for Android (2026-12-22)

State: works on the phone, loaded by hand (boot 107). Not in the vendor image yet: a restart brings the old module back.

- Problem: Android reads `max170xx_battery/temp`. The gauge's thermistor input is not connected to the pack (the
  thermistor goes to the PM8941), so Android saw 34 C while `battery-thermal` was at 50 C.
- Fix: `01-max17042-pack-temp.patch`. The gauge driver returns the `battery-thermal` zone for TEMP and HEALTH.
  At most one ADC read per 10 s. A failed read keeps the last good value. A step of more than 10 C needs a second
  reading that agrees. Until the zone exists, the gauge register is used as before.
- Apply after `parts/01-kernel-config/patches/max17042-present.patch`.
- Built as a module only (W=1, no warnings) for 7.3.8-passport-m3-ge82b94abbad0. The kernel image does not change.
- Effect in Android: higher values. BatteryService powers off above `config_shutdownBatteryTemperature` (68 C by
  default, not checked in our image). The patch does not cool the phone.
- Test: copy the module to `/data/local/tmp` and run `live-test.sh` as root. It swaps the module until the next
  restart. Pass: the gauge and the zone agree within 1 C, and `dumpsys battery` shows the same value in tenths.

## Result (boot 107, 2026-12-22, kernel bv4, L2 patch off)

| | Gauge driver | `battery-thermal` |
|---|---|---|
| Old module | 36.0 C | 42.7 C |
| New module, 6 readings in 55 s | 42.9 to 43.3 C | 42.9 to 43.3 C (the same each time) |

`dumpsys battery` showed 432 (43.2 C), health Good. `live-test.sh` holds Android's battery values during the swap, so that
the missing battery is not read as 0 %. Not tested: a hot battery (50 C and more), and loading at boot.
