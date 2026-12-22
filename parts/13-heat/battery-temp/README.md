# Correct battery temperature for Android (2026-12-22)

State: works on the phone. It is in the vendor image and loads by itself at startup (see "Startup check").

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

## Startup check (2026-12-22, kernel bv4, L2 patch off, module in the vendor image)

The module loaded by itself in both starts that reached Android. dmesg shows
"max17042 1-0036: temperature from battery-thermal" at 42 s and 46 s.

| Reading, 11 s apart | Gauge | `battery-thermal` zone |
|---|---|---|
| 1 | 40.2 C | 40.4 C |
| 2 | 40.3 C | 40.5 C |
| 3 | 40.5 C | 40.5 C |

`dumpsys battery` gave 40.5 C and health Good. There were no kernel errors. The gauge can be up to 10 s behind the
zone, because the driver reads the sensor at most one time in 10 s.

One start before these two stopped in the initrd, before the vendor partition was open, so this module had no part in
it. The cause of that stop is not known. In the first of the two good starts the Wi-Fi chip stopped after 7 min with
rxctl timeouts. The same fault occurred before this module was made (docs/research/wifi-rxctl-timeout.md).

Not tested: a battery at 50 C or more.
