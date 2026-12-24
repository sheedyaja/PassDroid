# Test kernel bv6 (2026-12-24)

State: built without warnings. Not yet on the phone. Same configuration and release string as bv4; the L2 fixed-rate patch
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
