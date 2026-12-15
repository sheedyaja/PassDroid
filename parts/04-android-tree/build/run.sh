#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/build/run.sh (commit c9880b87):
# other names and mounts; the signing-key mount and the hardware-test-app mount are dropped (the bring-up build is
# userdebug, signed with the build's test keys).
#
# Enter the LineageOS 19.1 build container for the BlackBerry Passport.
#
#   parts/04-android-tree/build/run.sh                    # interactive shell
#   parts/04-android-tree/build/run.sh 'repo --version'   # run one command
#
# Volumes (ext4 inside the Docker VM, case-sensitive):
#   passport-android-src    -> /lineage       source tree and .repo
#   passport-android-out    -> /lineage/out   build output (separate so it can be dropped alone)
#   passport-android-ccache -> /ccache        ccache
# Read-only bind mounts:
#   this repository (passport-android/) -> /passport          build scripts, manifests, patches, every part
#   $PASSPORT_INPUTS (optional)        -> /passport-inputs   files that are never repository content: the kernel
#                                                          modules of part 01's build and the redistributable
#                                                          firmware (build/stage-inputs.sh says what it expects)
# The repository is the master copy of the device tree. After an edit, copy it into the source volume again:
#   run.sh '/passport/parts/04-android-tree/build/install-device-tree.sh /lineage --tree'
#
# Environment:
#   PASSPORT_ANDROID_IMAGE          image name (default passport-android-build)
#   PASSPORT_ANDROID_SRC_VOLUME     source volume (default passport-android-src)
#   PASSPORT_ANDROID_OUT_VOLUME     output volume (default passport-android-out)
#   PASSPORT_ANDROID_CCACHE_VOLUME  ccache volume (default passport-android-ccache)
#   PASSPORT_ANDROID_NAME    container name (default passport-android-build)
#   PASSPORT_ANDROID_MEMORY  memory limit for the container (e.g. 28g). Empty: the whole Docker VM.
#   PASSPORT_ANDROID_EXTRA   extra arguments for docker run
#   PASSPORT_ANDROID_DETACH  1: start the command in a background container and return at once (for a sync or a
#                       build that takes hours). Follow it with `docker logs -f passport-android-build`. A command
#                       that is one call of build.sh or sync.sh first has its checks run in the foreground
#                       (PASSPORT_PREFLIGHT=1: free space, confirmation; nothing is fetched or built).
#   PASSPORT_INPUTS     absolute path of a folder on this computer with the build inputs (see stage-inputs.sh)
#   TZ                  time zone inside the container (default UTC)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
IMAGE="${PASSPORT_ANDROID_IMAGE:-passport-android-build}"
NAME="${PASSPORT_ANDROID_NAME:-passport-android-build}"
SRC_VOLUME="${PASSPORT_ANDROID_SRC_VOLUME:-passport-android-src}"
OUT_VOLUME="${PASSPORT_ANDROID_OUT_VOLUME:-passport-android-out}"
CCACHE_VOLUME="${PASSPORT_ANDROID_CCACHE_VOLUME:-passport-android-ccache}"
INPUTS="${PASSPORT_INPUTS:-}"
case $INPUTS in
  "") ;;
  /*) [ -d "$INPUTS" ] || { echo "PASSPORT_INPUTS: $INPUTS is not a folder." >&2; exit 1; } ;;
  *) echo "PASSPORT_INPUTS must be the absolute path of a folder on this computer." >&2; exit 1 ;;
esac
[ -f "$REPO/AGENTS.md" ] && [ -d "$REPO/parts/04-android-tree" ] || { echo "run.sh must stay in parts/04-android-tree/build of the repository." >&2; exit 1; }

# Docker Desktop on macOS does not always put its command-line tools on PATH.
command -v docker >/dev/null 2>&1 || export PATH="$PATH:/Applications/Docker.app/Contents/Resources/bin"
command -v docker >/dev/null 2>&1 || { echo "docker not found on PATH." >&2; exit 1; }
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
  echo "Image $IMAGE does not exist. Build it first:" >&2
  echo "  docker build --platform linux/amd64 -t $IMAGE $HERE" >&2
  exit 1
fi

for v in "$SRC_VOLUME" "$OUT_VOLUME" "$CCACHE_VOLUME"; do
  docker volume inspect "$v" >/dev/null 2>&1 || docker volume create "$v" >/dev/null
done

# If the container is already running, attach to it (a second shell during a build).
if [ -n "$(docker ps -q -f "name=^${NAME}$")" ]; then
  if [ $# -gt 0 ]; then
    exec docker exec -i "$NAME" /bin/bash -lc "$*"
  fi
  exec docker exec -it "$NAME" /bin/bash -l
fi

# The Docker virtual disk can only grow as far as the host disk has free space. Pass that figure in so the
# scripts can check it (macOS Docker Desktop keeps the disk under ~/Library/Containers; elsewhere use /).
# PASSPORT_HOST_DISK_DIR names the folder that holds the VM disk when it is elsewhere (e.g. a Colima data disk on
# an external drive).
# With no PASSPORT_HOST_DISK_DIR and a Colima context, use that profile's data disk folder (it can be a link to
# an external drive; the trailing / makes df measure the drive it points to, not the Mac disk).
RAW_DIR="${PASSPORT_HOST_DISK_DIR:-}"
if [ -z "$RAW_DIR" ]; then
  ctx="$(docker context show 2>/dev/null || true)"
  case "$ctx" in
    colima*) [ -d "$HOME/.colima/_lima/_disks/$ctx/" ] && RAW_DIR="$HOME/.colima/_lima/_disks/$ctx/" ;;
  esac
  [ -n "$RAW_DIR" ] || RAW_DIR="$HOME/Library/Containers/com.docker.docker/Data/vms/0/data"
fi
[ -d "$RAW_DIR" ] || RAW_DIR=/
HOST_FREE_GIB="$(df -Pk "$RAW_DIR" 2>/dev/null | awk 'NR==2{printf "%d", $4/1048576}')"

args=(
  --rm
  --platform linux/amd64
  --hostname passport-android
  --init
  --ulimit nofile=1048576:1048576
  -v "$SRC_VOLUME":/lineage
  -v "$OUT_VOLUME":/lineage/out
  -v "$CCACHE_VOLUME":/ccache
  -v "$REPO":/passport:ro
  -e USE_CCACHE=1
  -e CCACHE_EXEC=/usr/bin/ccache
  -e CCACHE_DIR=/ccache
  -e TZ="${TZ:-UTC}"
  -e PASSPORT_HOST_FREE_GIB="${HOST_FREE_GIB:-}"
  -w /lineage
)
[ -n "$INPUTS" ] && args+=(-v "$INPUTS":/passport-inputs:ro)
[ -n "${PASSPORT_ANDROID_MEMORY:-}" ] && args+=(--memory "$PASSPORT_ANDROID_MEMORY" --memory-swap -1)
# shellcheck disable=SC2206
[ -n "${PASSPORT_ANDROID_EXTRA:-}" ] && args+=(${PASSPORT_ANDROID_EXTRA})

B=/passport/parts/04-android-tree/build
# True when the command is exactly one call of build.sh or sync.sh, optionally after VAR=value words.
has_preflight() {
  local cmd word
  cmd=${1//\\$'\n'/ }
  case $cmd in *[!A-Za-z0-9_=./:,+@%\ $'\t'-]*) return 1 ;; esac
  for word in $cmd; do
    case $word in
      [A-Za-z_]*=*) ;;
      $B/build.sh | $B/sync.sh) return 0 ;;
      *) return 1 ;;
    esac
  done
  return 1
}

if [ $# -gt 0 ]; then
  if [ "${PASSPORT_ANDROID_DETACH:-0}" = 1 ]; then
    if has_preflight "$*"; then
      docker run --name "$NAME-preflight" "${args[@]}" -e PASSPORT_PREFLIGHT=1 "$IMAGE" /bin/bash -lc "$*" || {
        rc=$?
        echo "Not started in the background: the command refused (exit status $rc, see above)." >&2
        exit "$rc"
      }
    fi
    docker run -d --name "$NAME" "${args[@]}" "$IMAGE" /bin/bash -lc "$*" >/dev/null
    echo "Started in the background: $NAME  (follow with: docker logs -f $NAME)"
    exit 0
  fi
  tty_flag=-i; [ -t 0 ] && tty_flag=-it
  exec docker run "$tty_flag" --name "$NAME" "${args[@]}" "$IMAGE" /bin/bash -lc "$*"
fi
exec docker run -it --name "$NAME" "${args[@]}" "$IMAGE" /bin/bash -l
