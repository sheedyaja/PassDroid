# Kernel bv5: one fixed, low L2 rate

Built 2026-12-21. bv4 plus one option in `drivers/soc/qcom/passport-l2.c` (apply after both bv4 patches):
`passport_l2.fixed_khz=N` sets the L2 clock once at start and never changes it.

- Why: the L2 stays at 1728 MHz while the shared CPU rail goes down to 800 mV. The vendor table pairs our 800 mV steps
  (CPU 600 MHz and below) with an L2 of 499.2 MHz or less. Patch 01 of bv4 scales the L2 with the CPU, but 2 of 4 starts
  with it reset in the first 90 s, against 0 of 3 with it off.
- Limit: a fixed rate above 499200 kHz is refused, and the L2 then stays at the boot rate.
- Setting: `passport_l2.enable=0 passport_l2.fixed_khz=499200` on the kernel command line (device tree `bootargs`).
- Check: `/sys/module/passport_l2/parameters/l2_khz` and `set_errors`; the log line "passport-l2: L2 fixed at".
- Cost: memory-heavy work gets slower. To measure.

Release string and configuration are the same as bv4. zImage cksum 3370191307, 8063296 bytes.

First start (2026-12-21 22:09, launched from the Mac, no battery pull before it): good. L2 at 499200 kHz, `set_errors` 0,
Android start completed at 135 s. In 15 min: no Wi-Fi, RPM, GPU or display timeout, no kernel WARNING, 599 of 600 pings
answered. Idle with the cable in: chip 49 C, battery 40 C. Heat and speed under load are not measured yet.
