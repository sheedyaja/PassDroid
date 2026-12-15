#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/install-device-tree.sh
# (commit c9880b87): the same idea (the repository is the master copy; the copy in the source tree is rebuilt every
# time and --check reports drift), with the Passport's parts as sources and none of the Classic's blob, Google-apps
# and test-app steps.
#
# Install the BlackBerry Passport device tree into a LineageOS 19.1 source tree.
#
#   install-device-tree.sh <LineageOS source root> --manifest   # before repo sync: local manifests (sync.sh does this too)
#   install-device-tree.sh <LineageOS source root> --tree       # after repo sync, and after every edit of a part
#   install-device-tree.sh <LineageOS source root> --check      # only report whether the volume and the repository agree
#   install-device-tree.sh --stage <new folder>                 # assemble the tree into a new folder (for a look)
#
# The tree device/blackberry/passport is assembled from several parts of this repository, as build/tree-map.txt
# says (the static checker reads the same file): part 04's device folder, part 02's boot glue, part 03's fstab, and
# when present part 05 (graphics/), part 06 (input/), part 07 (connectivity/). Nothing else is copied: no firmware,
# no kernel modules (stage-inputs.sh), no keys.
#
# Environment: PASSPORT_GFX=mesa also installs part 05's local manifest with --manifest.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
MAP="$HERE/tree-map.txt"
DEV_REL=device/blackberry/passport
[ $# -ge 1 ] || { awk 'NR > 9 && /^#/ { sub(/^# ?/, ""); print; next } NR > 9 { exit }' "$0" >&2; exit 2; }

# Assemble the tree into $1 (a folder that must not exist yet).
stage() {
  local out=$1 kind dest src
  mkdir "$out"
  while read -r kind dest src; do
    case $kind in ''|\#*) continue ;; esac
    if [ ! -e "$REPO/$src" ]; then
      [ "$kind" = req ] && { echo "missing required source $src" >&2; return 1; }
      echo "   (optional $src not present: $dest left out)"
      continue
    fi
    case $src in
      */) mkdir -p "$out/$dest"
          # Whole folder; no hidden files, no build leftovers.
          (cd "$REPO/$src" && find . -type f ! -path '*/.*' ! -name '*.o' ! -name '*.pyc' -print) |
          while read -r f; do
            mkdir -p "$out/$dest/$(dirname "$f")"
            cp -p "$REPO/$src/$f" "$out/$dest/$f"
          done ;;
      *)  mkdir -p "$out/$(dirname "$dest")"
          cp -p "$REPO/$src" "$out/$dest" ;;
    esac
  done < "$MAP"
}

manifest() {
  local root=$1
  mkdir -p "$root/.repo/local_manifests"
  cp -v "$REPO/parts/04-android-tree/manifests/passport.xml" "$root/.repo/local_manifests/passport.xml"
  if [ "${PASSPORT_GFX:-sw}" = mesa ]; then
    cp -v "$REPO/parts/05-graphics/manifest-graphics.xml" "$root/.repo/local_manifests/passport-graphics.xml"
  fi
}

case ${2:-} in
  --manifest) manifest "$(cd "$1" && pwd)" ;;
  --tree)
    ROOT=$(cd "$1" && pwd)
    [ -d "$ROOT/build/make" ] || { echo "$ROOT does not look like a LineageOS source tree (no build/make)." >&2; exit 1; }
    tmp="$ROOT/.passport-tree.new"
    rm -rf "$tmp"
    stage "$tmp"
    rm -rf "${ROOT:?}/$DEV_REL"
    mkdir -p "$(dirname "$ROOT/$DEV_REL")"
    mv "$tmp" "$ROOT/$DEV_REL"
    echo "installed $DEV_REL from $REPO"
    ;;
  --check)
    ROOT=$(cd "$1" && pwd)
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    stage "$tmp/t" >/dev/null
    if diff -r "$tmp/t" "$ROOT/$DEV_REL" >/dev/null 2>&1; then
      echo "$DEV_REL agrees with the repository"
    else
      echo "$DEV_REL differs from the repository:" >&2
      diff -rq "$tmp/t" "$ROOT/$DEV_REL" >&2 || true
      exit 1
    fi
    ;;
  *)
    if [ "$1" = --stage ] && [ -n "${2:-}" ]; then
      stage "$2"
      echo "assembled into $2"
    else
      echo "usage: $0 <source root> --manifest|--tree|--check, or $0 --stage <new folder>" >&2
      exit 2
    fi
    ;;
esac
