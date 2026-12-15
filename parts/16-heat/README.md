# CPU voltage from the chip's own fuse (heat fix, boot 29 test)

Finding (boot 28): the dtb (upstream v0.3 too) gives every CPU OPP 985 mV, 300 MHz included. The kernel does apply it
(PM8841 s5-s8 = 985000 uV). cpufreq itself is real: a timed loop on CPU2 took 1.22x longer at 307 MHz than at 384 MHz.
So throttled cores still leak at 985 mV, and leakage rises with temperature: heat kept rising at 300 MHz up to the
118 C thermal shutdown of boot 27.

This Passport's speed fuse (qfprom 0xfc4b80b0 = 0x80012d99 0x3822239e, read only via /sys/bus/nvmem/devices/qfprom1)
decodes as speed bin 1, PVS 14, version 1, both blow bits set (qcom-cpufreq-nvmem get_krait_bin_format_b).
Factory voltages for speed1-pvs14-v1 come from the Xperia Z2 port's table (generated from Sony's factory tables,
audited against Sony's kernel): 750 mV at 300 MHz up to 965 mV at 2188.8 MHz.

cool.dtb = the good android.dtb (safe.dtb, cksum 3100949037) with only the 13 opp-microvolt values changed to
factory value of the next higher factory frequency + 25 mV, max 985 mV (2188.8 MHz stays 985). Byte patch, same size;
a decompile diff shows only those lines. Stage with stage-d.sh (keeps android.dtb.safe); rollback: stage safe.dtb.

## Results
- Boot 29, cool.dtb (+25 mV, 2026-12-12 10:44): returned to BB10 at about 81 s; kmsg ends clean, no oops. Cause unknown.
- Boot 30, cool50.dtb (factory +50 mV, cksum 1787194141, staged as android.dtb; android.dtb.safe on BB10 = rollback):
  stable after 10 min. The PM8841 s5 rail follows the highest core request (regulator_summary: 840-985 mV; the sysfs
  microvolts file can show a stale 985). Idle CPU 47-56 C, battery 38-39 C (fan on, cable off). Boot 28 on safe.dtb
  was 92-96 C at the same uptime (cable on, no fan): not a clean A/B yet.
- The Wi-Fi/adb link drops once at about 80 s after start (boots 29 and 30); in boot 30 Android kept running.
