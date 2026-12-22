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

Overnight run (2026-12-21 22:09 to 2026-12-22 08:04, 9.9 h, mostly idle with the cable in): no reset, no Wi-Fi, RPM or
GPU timeout, two display "pp done" timeouts, `set_errors` 0. Highest battery 43.3 C, chip at rest 41 to 43 C.

Power test, same method as bv4 (2026-12-22 08:04 to 08:21, cable out):

| State | bv4 (L2 1728 MHz) | bv5 (L2 499 MHz) |
|---|---|---|
| Screen off | 1.50 W | 1.53 W |
| Home screen, normal light | 2.20 W | 2.27 W |
| Video, normal light | 3.4 to 3.9 W | 3.72 W |
| Video, low light | 3.73 W | 3.47 W |
| Chip at the end of the video steps | 72 C, 77 C | 67 C, 71 C |

The fixed low L2 gives no power saving that this method can see. The chip was 5 to 6 C cooler, but the bv5 run started
with the battery 4.8 C cooler, so this is not proven. Conclusion: the L2 rate is not the main heat source.

User report (2026-12-22): the phone feels slower on bv5. With no power saving and a slower phone, bv5 with
`fixed_khz=499200` is not kept. Plan: back to bv4 with `passport_l2.enable=0` (3 of 3 good starts, 3 h 37 min run).

Back on bv4 with `passport_l2.enable=0` (2026-12-22 08:46). bv5 ended cleanly after 10 h 32 min with no Wi-Fi or RPM
error. bv5 and its device tree stay on BB10 as zImage.bv5 and android.dtb.l2fix.
