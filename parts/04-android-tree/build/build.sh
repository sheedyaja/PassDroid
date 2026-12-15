#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/build/build.sh (commit c9880b87):
# kept the confirmation, free-space check, preflight, log and memory monitor; dropped bb2droid's flavours, signing
# keys and build record (a userdebug bring-up build signed with the build's test keys); added the Passport checks
# (device tree installed and current, variant, kernel modules and firmware staged, static checker).
#
# Run a LineageOS 19.1 build for the BlackBerry Passport, inside the build container (build/run.sh):
#   # Analysis only (soong bootstrap, Android.bp analysis, kati). Compiles nothing. This is the "lunch" check.
#   run.sh '/passport/parts/04-android-tree/build/build.sh nothing'
#   # Images for milestone M2 (headless, software rendering):
#   PASSPORT_ANDROID_DETACH=1 run.sh \
#       'PASSPORT_BUILD_CONFIRM=1 /passport/parts/04-android-tree/build/build.sh systemimage vendorimage ramdisk'
#   # Progress: docker logs -f passport-android-build
#   # Result:   the last "rc=" line of /lineage/.passport-build/<number>-<targets>.log
# Then export.sh copies system.img, vendor.img and ramdisk.img out and makes the card files.
#
# Environment:
#   PASSPORT_LUNCH          lunch combination (default lineage_passport-userdebug; "user" is refused: the bring-up
#                      needs permissive SELinux and the su domain, BoardConfig.mk "SELinux")
#   PASSPORT_GFX            sw (default, M2) or mesa (M3, part 05; needs the Mesa local manifest, sync.sh)
#   PASSPORT_JOBS           value for m -j (default: soong's own choice for analysis, 8 otherwise)
#   PASSPORT_HIGHMEM_JOBS   NINJA_HIGHMEM_NUM_JOBS (default 1)
#   PASSPORT_BUILD_CONFIRM  must be 1 to start any target other than `nothing`
#   PASSPORT_MIN_FREE       free space in GiB required to start a target other than `nothing` (default 120)
#   PASSPORT_PREFLIGHT      1: only run the checks that can refuse a start, then exit; nothing is built
#   PASSPORT_ALLOW_NO_INPUTS 1: build images without the staged kernel modules / regulatory.db (the image then
#                      cannot reload Wi-Fi, Bluetooth, keypad or gauge drivers after the ramdisk is gone)
#   CCACHE_MAXSIZE     ccache limit (default 30G)
set -o pipefail   # no -u: the functions of build/envsetup.sh read undefined variables

ROOT="${LINEAGE_ROOT:-/lineage}"
LUNCH="${PASSPORT_LUNCH:-lineage_passport-userdebug}"
LOGDIR="$ROOT/.passport-build"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PART="$(cd "$HERE/.." && pwd)"
[ $# -ge 1 ] || { awk 'NR > 6 && /^#/ { sub(/^# ?/, ""); print; next } NR > 6 { exit }' "$0" >&2; exit 64; }

analysis_only=0
[ "$*" = "nothing" ] && analysis_only=1
makes_images=0
for goal in "$@"; do
  case $goal in systemimage | vendorimage | ramdisk | droid | droidcore) makes_images=1 ;; esac
done

cd "$ROOT" || exit 1

# --- Checks that can refuse a start. Before anything is written. ---------------------------------------------
case $LUNCH in
  lineage_passport-userdebug | lineage_passport-eng) ;;
  *) echo "PASSPORT_LUNCH must be lineage_passport-userdebug or -eng, not $LUNCH (no user build: BoardConfig.mk, SELinux)." >&2; exit 3 ;;
esac
export PASSPORT_GFX="${PASSPORT_GFX:-sw}"
case $PASSPORT_GFX in sw|mesa) ;; *) echo "PASSPORT_GFX must be sw or mesa" >&2; exit 3 ;; esac
if [ "$PASSPORT_GFX" = mesa ] && [ ! -f .repo/local_manifests/passport-graphics.xml ]; then
  echo "PASSPORT_GFX=mesa needs part 05's local manifest: PASSPORT_GFX=mesa sync.sh sync first." >&2; exit 3
fi
# The device tree in the volume must be the repository's (install-device-tree.sh --check).
"$HERE/install-device-tree.sh" "$ROOT" --check || {
  echo "device/blackberry/passport differs from the repository: run install-device-tree.sh $ROOT --tree" >&2; exit 3; }
# The repository's own static checks (tools/check-tree.py). They read only the repository.
python3 -I "$PART/tools/check-tree.py" check >/dev/null || {
  echo "tools/check-tree.py check fails; run it for details." >&2; exit 3; }
if [ $makes_images = 1 ] && [ "${PASSPORT_ALLOW_NO_INPUTS:-0}" != 1 ]; then
  ls vendor/passport-kernel/modules/*.ko >/dev/null 2>&1 || {
    echo "No kernel modules in vendor/passport-kernel/modules: run stage-inputs.sh (or PASSPORT_ALLOW_NO_INPUTS=1)." >&2; exit 3; }
  [ -s vendor/passport-firmware/regulatory.db ] || {
    echo "No vendor/passport-firmware/regulatory.db: run stage-inputs.sh (or PASSPORT_ALLOW_NO_INPUTS=1)." >&2; exit 3; }
fi
free_gib() {
  local v h; v=$(df -BG --output=avail "$ROOT/out" | tail -1 | tr -dc '0-9'); h="${PASSPORT_HOST_FREE_GIB:-}"
  if [ -n "$h" ] && [ "$h" -lt "$v" ]; then echo "$h"; else echo "$v"; fi
}
if [ $analysis_only = 0 ]; then
  if [ "${PASSPORT_BUILD_CONFIRM:-0}" != 1 ]; then
    echo "Any target other than 'nothing' starts a real compile of several hours. Run again with PASSPORT_BUILD_CONFIRM=1." >&2
    exit 3
  fi
  min="${PASSPORT_MIN_FREE:-120}"; f=$(free_gib)
  if [ "$f" -lt "$min" ]; then
    echo "Free space ${f} GiB < ${min} GiB (the smaller of the Docker virtual disk and the host). Not starting (PASSPORT_MIN_FREE sets the threshold)." >&2
    exit 2
  fi
fi
if [ "${PASSPORT_PREFLIGHT:-0}" = 1 ]; then
  echo "build.sh: checks passed ($*; lunch $LUNCH, graphics $PASSPORT_GFX)"
  exit 0
fi

# --- Build -------------------------------------------------------------------------------------------------------
mkdir -p "$LOGDIR"
n=$(ls "$LOGDIR" 2>/dev/null | sed -n 's/^\([0-9][0-9]*\)-.*\.log$/\1/p' | sort -n | tail -1)
n=$(printf '%02d' $(( 10#${n:-0} + 1 )))
tag="$n-$(echo "$*" | tr ' /' '__')"
LOG="$LOGDIR/$tag.log"
MON="$LOGDIR/$tag.mon"

if [ $analysis_only = 0 ]; then
  JOBS="${PASSPORT_JOBS:-8}"
  export NINJA_HIGHMEM_NUM_JOBS="${PASSPORT_HIGHMEM_JOBS:-1}"
  ccache -M "${CCACHE_MAXSIZE:-30G}" >/dev/null 2>&1 || true
else
  JOBS="${PASSPORT_JOBS:-}"
fi

( while true; do
    echo "$(date +%T) out=$(du -sm "$ROOT/out" 2>/dev/null | cut -f1)MiB mem_used=$(free -m | awk 'NR==2{print $3}')MiB swap=$(free -m | awk 'NR==3{print $3}')MiB load=$(cut -d' ' -f1 /proc/loadavg)"
    sleep 30
  done ) > "$MON" 2>&1 &
monpid=$!
trap 'kill $monpid 2>/dev/null' EXIT

{
  echo "== $(date) build.sh $* (lunch $LUNCH, graphics $PASSPORT_GFX, -j${JOBS:-default}, highmem ${NINJA_HIGHMEM_NUM_JOBS:-default}, free $(free_gib) GiB)"
  # shellcheck disable=SC1091
  source build/envsetup.sh >/dev/null
  lunch "$LUNCH" || { echo "lunch rc=$?"; exit 1; }
  start=$(date +%s)
  if [ -n "$JOBS" ]; then m -j"$JOBS" "$@"; else m "$@"; fi
  rc=$?
  echo "== $(date) m $* rc=$rc elapsed=$(( $(date +%s) - start ))s out=$(du -sm out | cut -f1)MiB free=$(free_gib)GiB"
  [ $analysis_only = 0 ] && ccache -s 2>/dev/null | grep -E 'cache size|hit rate|cache hit|cache miss' || true
  exit $rc
} 2>&1 | tee "$LOG"
exit "${PIPESTATUS[0]}"
