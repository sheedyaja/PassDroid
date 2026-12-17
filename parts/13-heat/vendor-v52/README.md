# Vendor v52 (test): GPU runtime suspend + no real-time full-speed boost

- Base: vendor v50 (cksum 3682484942). One file changed: `/etc/init/passport-gpu.rc` (this folder), label
  `vendor_configs_file`, mode 0644, root:root. Result cksum 2080286777 536870912 (image stays local).
- Before: `power/control on`, `autosuspend_delay_ms 3000` (GPU powered and clocked at 450 MHz all the time).
- After: `control auto`, 1000 ms delay (boot 84 live test: idle and 5 min of real use with YouTube, no freeze),
  plus `sched_util_clamp_min_rt_default 0`.
- The same GPU change is in `parts/04-android-tree/.../rootdir/etc/init.passport.rc` for the next full build.
- Written to the card 2026-12-17 with `update-vendor-v52.sh` (only over v50), read back OK.
