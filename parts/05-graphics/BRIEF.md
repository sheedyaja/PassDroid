# Part 05: graphics — brief

Depends on part 04 and milestone M2.

## Goal
GPU-rendered Android UI on the 1440x1440 command-mode DSI panel: milestone M3.

## Approach
Mesa freedreno built inside the Android tree, with the two Adreno 3xx patches from `upstream/Blackberry-10-Linux-Passport/image/src/mesa/patches/`; a gbm-based gralloc; drm_hwcomposer; Adreno 330 microcode (`a330_pfp.fw`, `a330_pm4.fw` from linux-firmware) in the vendor firmware path. Adreno 330 gives OpenGL ES 3.0 and no Vulkan, so HWUI renders with GL.

## Inputs
`upstream/.../launcher/dts/passport-display.dtsi`, `passport-gpu.dtsi`, `launcher/docs/how-it-works.md` (kernel commits 9, 10, 11, 17, 18, 20: the GPU and display fixes and the bugs they fixed), `launcher/docs/status.md` (screen blank and wake are broken upstream).

## Deliverables
Manifest additions, BoardConfig graphics settings, density and display properties, a note on screen-off behaviour given that blanking is broken, `REPORT.md`.

## Done when
Launcher visible and drawn by the GPU on the phone, with no GPU faults in the kernel log over ten app launches.
