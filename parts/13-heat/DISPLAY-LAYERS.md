# Video heat: where the CPU time goes, and the display layers (2026-12-23)

State: cause of one part of the load found. No fix built. No heat saved yet.

## Baseline

480p30 H.264 test video from the phone's storage (Gallery player, no sound, cable in, kernel bv4, L2 patch off),
35 s sample. The CPU was 44 % busy (1.75 cores), the same as in the YouTube tests of 2026-12-21. `top -H`, in cores:

| Work | Cores |
|---|---|
| Display: surfaceflinger, RenderEngine, composer | 0.43 |
| mediaserver, extractor and codec transport | about 0.40 |
| Video decoder | 0.17 |
| cpufreq threads (sugov) | 0.10 |
| Audio decoder | 0.09 |
| Audio output | 0.08 |

The listed threads add up to 1.27 cores. The rest is in threads below the list limit.

## Display layers

`vendor.hwc.drm.use_overlay_planes=0` was set for bring-up, so the GPU composes each 1440x1440 frame. The display chip
has 8 planes and Android uses 1.

Test with the property at 1 (composer and framework restarted one time): the kernel refuses the layer set with
`mdp5_crtc_atomic_check: too many planes! cnt=6..8, start stage=1..2`, and all layers go back to the GPU. The check needs
`cnt + start - 1` below the number of mixer stages. drm_hwcomposer plans for all 8 planes and does not try fewer.

There is no valid video measurement with the layers on: the first run met a framework restart, the second one had the
home screen in front.

Built on 2026-12-24, first run without a valid video result (bv6/README.md): a kernel parameter that registers only 3 planes (default: no change). Then the composer must give
the surplus layers to the GPU, and the video can keep its own plane.

## Test method trap

After `stop` and `start`, lmkd stayed in an `epoll_wait failed (errno=22)` loop at 99 % CPU. system_server blocked in
`LmkdConnection.write`, and its watchdog restarted it after some minutes. `setprop ctl.restart lmkd` one time after
each framework restart was the plan, but in run 115 it came 4 s after `start`, before system_server was up, and lmkd used 98 %
of a core again. So do not restart the framework for this test. Set the property before Android starts, and let the test
script stop by itself when the battery is at 47 C.
