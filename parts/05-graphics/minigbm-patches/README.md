# minigbm patches (gbm_mesa backend, meson build)

Copied unchanged from GloDroid `glodroid_device`, `patches/vendor/minigbm/`, commit
95fe5bd75c761dd7b34c0821b2a10082c8ca2b7d (branch master, read 2026-12-10). Licence: Apache-2.0 (the repo's
LICENSE); authors and dates are in each patch header (Roman Stratiienko and others). minigbm itself is BSD-style.

GloDroid applies them, with aospext, to AOSP `platform/external/minigbm` at
dd9c86425b040a6f0795e4a27f788985d34ece66 (GloDroid `glodroid_manifest` master, `glodroid.xml`); that is the
revision `manifest-graphics.xml` pins. GloDroid ships this on Android 13; Android 12L is not tested by anyone.

Dry run on the host, 2026-12-10: all 13 apply in order with `patch -p1 -f` (as aospext does) to that
commit's tree; the result has `meson.build` and `gbm_mesa_driver/`.

What they add, in short: an "external driver" hook, the `gbm_mesa` backend (allocates through Mesa's libgbm,
so the buffer layout is the one freedreno expects), a dma-buf-heaps backend, a meson build, and the property
`vendor.gralloc.minigbm.backend` (auto, gbm_mesa, dmaheaps). The meson build also compiles minigbm's own
`msm` backend, which "auto" would pick on this kernel; `device-graphics.mk` sets the property to `gbm_mesa`
(DESIGN.md says why).

`0013-WIP-Add-build_deploy.sh-script.patch` only adds a helper script; it is kept so the set stays identical
to GloDroid's.
