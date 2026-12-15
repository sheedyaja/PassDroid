#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/build/sync.sh (commit c9880b87):
# the default manifest is the official LineageOS one, the local manifest is manifests/passport.xml (plus part 05's
# with PASSPORT_GFX=mesa), names changed. The logic is unchanged.
#
# Shallow source sync of LineageOS 19.1.
#
# Manifest: the official LineageOS/android, branch lineage-19.1 (its "aosp" remote is pinned to
# refs/tags/android-12.1.0_r22). bb2droid used LineageOS-UL because the Classic's Linux 3.4 kernel has no eBPF
# and no cgroup v2; that reason does not hold for the Passport's mainline 7.3.8 kernel (part 01 enables BPF
# syscall, cgroups, PSI, binder), so the official manifest is used and none of LineageOS-UL's forks are needed.
#
# Run inside the build container (build/run.sh):
#   run.sh '/passport/parts/04-android-tree/build/sync.sh plan'    # print the plan and free space, fetch nothing
#   run.sh '/passport/parts/04-android-tree/build/sync.sh init'    # repo init + local manifests (hundreds of MiB)
#   run.sh 'PASSPORT_SYNC_CONFIRM=1 /passport/parts/04-android-tree/build/sync.sh sync'   # full sync (tens of GiB)
#   run.sh '/passport/parts/04-android-tree/build/sync.sh one <path>...'   # only the named projects
#   run.sh '/passport/parts/04-android-tree/build/sync.sh size'    # report sizes after a sync
#
# Environment:
#   PASSPORT_SYNC_JOBS      parallel fetches (default 6). Lower it when GitHub answers 429.
#   PASSPORT_SYNC_MIN_FREE  free space in GiB required to start a full sync (default 100)
#   PASSPORT_SYNC_CONFIRM   must be 1 to start a full sync (guards against starting one by mistake)
#   PASSPORT_MANIFEST_URL / PASSPORT_MANIFEST_BRANCH   default LineageOS/android, lineage-19.1
#   PASSPORT_GFX            sw (default) or mesa: mesa also installs parts/05-graphics/manifest-graphics.xml
#                      (Mesa 26.2.7, minigbm, aospext, libdrm 2.4.109) for milestone M3
#   PASSPORT_PREFLIGHT      1: `sync` only runs the checks that can refuse a start; nothing is fetched or written
#   PASSPORT_HOST_FREE_GIB  free space on the host disk in GiB, passed in by run.sh
set -euo pipefail

ROOT="${LINEAGE_ROOT:-/lineage}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MANIFESTS="$HERE/../manifests"
# The local manifests this script installs (install_local below).
TRIM="$MANIFESTS/passport.xml"
GFX_MANIFEST="$HERE/../../05-graphics/manifest-graphics.xml"
URL="${PASSPORT_MANIFEST_URL:-https://github.com/LineageOS/android.git}"
BRANCH="${PASSPORT_MANIFEST_BRANCH:-lineage-19.1}"
JOBS="${PASSPORT_SYNC_JOBS:-6}"
MIN_FREE="${PASSPORT_SYNC_MIN_FREE:-100}"
GFX="${PASSPORT_GFX:-sw}"
case $GFX in sw|mesa) ;; *) echo "PASSPORT_GFX must be sw or mesa" >&2; exit 64 ;; esac
# Leaves out the nine darwin host prebuilts (clang, gcc, go, gdb, bazel, python).
GROUPS_ARG="default,-darwin"

cd "$ROOT"

# Usable space = min(free space of the Docker virtual disk, free space of the Mac host).
vm_free_gib() { df -BG --output=avail "$ROOT" | tail -1 | tr -dc '0-9'; }
free_gib() {
  local v h; v=$(vm_free_gib); h="${PASSPORT_HOST_FREE_GIB:-}"
  if [ -n "$h" ] && [ "$h" -lt "$v" ]; then echo "$h"; else echo "$v"; fi
}

plan() {
  echo "manifest       : $URL ($BRANCH)"
  echo "groups         : $GROUPS_ARG"
  echo "local manifest : $(basename "$TRIM")$([ "$GFX" = mesa ] && echo " + manifest-graphics.xml (part 05)")"
  echo "parallel jobs  : $JOBS"
  echo "source volume  : $ROOT  virtual disk free $(vm_free_gib) GiB, Mac host free ${PASSPORT_HOST_FREE_GIB:-unknown} GiB"
  echo "usable space   : $(free_gib) GiB (a full sync needs at least ${MIN_FREE} GiB)"
  if [ -d .repo/manifests ]; then
    echo "projects       : $(repo manifest -o - 2>/dev/null | grep -c '<project') (after remove-project and groups)"
  else
    echo "projects       : unknown before repo init"
  fi
}

# The local manifests: passport.xml always; part 05's only for the Mesa build (M3), removed otherwise so a
# headless build never picks up the libdrm bump by accident.
install_local() {
  mkdir -p .repo/local_manifests
  cp -v "$TRIM" .repo/local_manifests/passport.xml
  if [ "$GFX" = mesa ]; then
    [ -f "$GFX_MANIFEST" ] || { echo "PASSPORT_GFX=mesa but $GFX_MANIFEST is missing (part 05)" >&2; exit 1; }
    cp -v "$GFX_MANIFEST" .repo/local_manifests/passport-graphics.xml
  else
    rm -fv .repo/local_manifests/passport-graphics.xml
  fi
}

init() {
  # --depth=1: the latest commit only, no history. --git-lfs: the LineageOS WebView prebuilt uses LFS.
  repo init -u "$URL" -b "$BRANCH" --depth=1 --git-lfs --no-clone-bundle -g "$GROUPS_ARG"
  install_local
  plan
}

# The checks that can refuse a full sync.
sync_checks() {
  local free; free=$(free_gib)
  if [ "$free" -lt "$MIN_FREE" ]; then
    echo "Free space ${free} GiB < ${MIN_FREE} GiB. Not starting (PASSPORT_SYNC_MIN_FREE sets the threshold)." >&2
    exit 2
  fi
  if [ "${PASSPORT_SYNC_CONFIRM:-0}" != 1 ]; then
    echo "A full sync downloads tens of GiB. Run again with PASSPORT_SYNC_CONFIRM=1." >&2
    plan
    exit 3
  fi
}

sync_all() {
  [ -d .repo/manifests ] || init
  install_local
  sync_checks
  date
  # -c current branch only, --no-tags skip tags, --no-clone-bundle skip bundles,
  # --optimized-fetch do not re-query pinned revisions that are already present,
  # --prune drop projects that left the manifest, --force-sync allow a revision change in a
  # shallow repository, --retry-fetches retry transient errors.
  repo sync -c --no-tags --no-clone-bundle --optimized-fetch --prune --force-sync \
            --retry-fetches=5 -j"$JOBS" 2>&1 | tee "$ROOT/.passport-sync.log"
  date
  size
}

sync_one() {
  [ -d .repo/manifests ] || init
  # Copied here too: a single project is often re-fetched right after editing passport.xml.
  install_local
  repo sync -c --no-tags --no-clone-bundle --force-sync --retry-fetches=5 -j"$JOBS" "$@"
}

size() {
  echo "== sizes (GiB)"
  du -s -BM --exclude=out . 2>/dev/null | awk '{printf "source (with .repo, without out): %.1f\n", $1/1024}'
  du -s -BM .repo 2>/dev/null | awk '{printf ".repo: %.1f\n", $1/1024}'
  du -s -BM out 2>/dev/null | awk '{printf "out: %.1f\n", $1/1024}'
  echo "free: $(free_gib)"
  echo "== the 20 largest projects (work tree, MiB)"
  repo list -p 2>/dev/null | xargs -r du -s -BM 2>/dev/null | sort -rn | head -20
}

if [ "${PASSPORT_PREFLIGHT:-0}" = 1 ]; then
  [ "${1:-plan}" = sync ] && sync_checks
  echo "sync.sh: checks passed (${1:-plan})"
  exit 0
fi

case "${1:-plan}" in
  plan) plan ;;
  init) init ;;
  sync) sync_all ;;
  one)  shift; sync_one "$@" ;;
  size) size ;;
  *) echo "usage: $0 plan|init|sync|one <path>...|size" >&2; exit 64 ;;
esac
