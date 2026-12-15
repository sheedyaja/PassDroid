#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Rebuild ONLY libminigbm_gralloc_gd.so with 0014-gbm_mesa-align-stride-of-spoofed-formats.patch, inside the
# existing Android build container, reusing aospext's meson/ninja tree in the out volume (no Soong, no full build).
# Needs the colima "android" VM (it stops the default profile and starts "android", like rebuild-vendor.sh).
# Run from the project folder (passport-android), the same way as ~/passport-root/rebuild-vendor.sh:
#     bash ~/passport-root/videofix/build-minigbm.sh
# Result: ~/passport-root/videofix/out/libminigbm_gralloc_gd.so (stripped). Touches no phone.
set -e
R=~/passport-root; V=$R/videofix; mkdir -p "$V/out"
[ -f AGENTS.md ] && [ -d parts/04-android-tree ] || { echo "run from the passport-android folder" >&2; exit 1; }
colima stop >/dev/null 2>&1 || true; colima start -p android >/dev/null 2>&1
export DOCKER_CONTEXT=colima-android PASSPORT_ANDROID_IMAGE=passport-android-build:m3 \
  PASSPORT_HOST_DISK_DIR="${PASSPORT_HOST_DISK_DIR:-}" PASSPORT_ANDROID_NAME=passport-minigbm-fix \
  PASSPORT_ANDROID_EXTRA="-v $V:/videofix"
rc=0
bash parts/04-android-tree/build/run.sh '
set -euo pipefail
M=/lineage/out/target/product/passport/obj/AOSPEXT/MINIGBM
F=$M/out_src/gbm_mesa_driver/gbm_mesa_internals.cpp
if grep -q "ALIGN(drv_stride_from_format(format, alloc_args.width, 0), 64)" $F; then echo "patch already in out_src"
else patch -p1 -d $M/out_src < /videofix/0014-gbm_mesa-align-stride-of-spoofed-formats.patch; fi
/lineage/prebuilts/build-tools/linux-x86/bin/ninja -C $M/build cros_gralloc/libminigbm_gralloc_gd.so
/lineage/prebuilts/clang/host/linux-x86/clang-r416183b1/bin/llvm-strip --strip-all \
  -o /videofix/out/libminigbm_gralloc_gd.so $M/build/cros_gralloc/libminigbm_gralloc_gd.so
sha256sum /videofix/out/libminigbm_gralloc_gd.so
' > "$V/out/build.log" 2>&1 || rc=$?
colima stop -p android >/dev/null 2>&1; colima start >/dev/null 2>&1
tail -5 "$V/out/build.log"; exit $rc
