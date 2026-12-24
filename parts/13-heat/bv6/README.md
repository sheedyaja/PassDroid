# Test kernel bv6 (2026-12-24)

State: first run on the phone on 2026-12-24 (run 115), see "Result" at the end. Same configuration and release string as bv4; the L2 fixed-rate patch
(bv5) is not in it.

| Patch | Source | Purpose |
|---|---|---|
| 01-spm.patch | Passport Linux kernel v0.4, 7d9d622 | Each CPU sets up its own power-down sequence. Before, a CPU that was idle at that moment kept the boot loader's sequence |
| 02-iommu.patch | Passport Linux kernel v0.4, fb52abae | A resume does not turn on a detached IOMMU bank |
| 03-ppdone.patch | bb-passport-debian-by-lune, `apply-pp-done.py` | No "pp done time out" when the screen goes off and on |
| 04-planes.patch | this project | `msm.max_planes=N` registers at most N display planes. 0 (default) = no change |

Boot parameter for the test: `msm.max_planes=3`. The mixer check allows 3 layers also when the start stage is 2.

Patch 01 is also a candidate for the sudden stops (RESETS.md): which CPU is idle at that moment changes from start to start.
This is not proven.

Fault seen on the phone with bv4 (run 114, about 55 min): cpu1 entered `cpu-spc` 0 times (205,865 rejected); cpu2 and cpu3 about
171,000 and 165,000 times (about 6,300 rejected each). In boot 90 it was cpu2. cpu0 stays out of `cpu-spc` by our own setting.
Run 114 is stable with this fault, so the fault alone does not stop the phone at once.

## Test on the phone

1. Normal start, `overlay_planes` 0: all CPUs enter `cpu-spc`, no "pp done time out", number of planes = 3.
2. `vendor.hwc.drm.use_overlay_planes` 1, one framework restart, then `setprop ctl.restart lmkd`: no "too many planes".
3. The 480p30 video of DISPLAY-LAYERS.md, 35 s: CPU load against 44 %.

## Result, run 115 (2026-12-24, old launcher script)

- Test 1, good: at 130 s and at 1,694 s cpu1, cpu2 and cpu3 all enter `cpu-spc` (54,063 / 58,884 / 61,695 times at 1,694 s).
  0 "pp done time out", 0 `rxctl` timeouts, `max_planes` 3. This is one start; the fault did not occur in each start before.
- Video with `overlay_planes` 0: CPU 48.7 % busy, GPU at 200 MHz, 5 layers, all composed by the GPU. The value with bv4 was
  44 %. Google Play services were also busy in this sample, so the difference is not proven. bv6 alone does not lower the load.
- Test 2, partly good: with `overlay_planes` 1 there was no "too many planes", and 3 of 3 layers went to the display chip.
  The screen showed only the start animation. The video layer is not tested.
- Test 3, not valid: Android did not start again after the framework restart. lmkd used 98 % of one core and logd 50-67 %
  (../DISPLAY-LAYERS.md, "Test method trap"). The Android watchdog ended system_server at 1,063 s.
- The battery went from 44.6 to 49.1 C in this time. The CPU cap (bb10_spf2) went down to 576 MHz.
- The phone did not answer on Wi-Fi after about 1,750 s, and BB10 did not come back on USB. How the run ended is not known yet.
