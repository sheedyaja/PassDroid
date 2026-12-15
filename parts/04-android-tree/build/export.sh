#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport (part 04, 2026-12-10) from bb2droid android/build/export.sh (commit c9880b87):
# no build record (bb2droid's flavours are not used); instead it makes the card files part 08's installer takes.
#
# Copy the images of the last build out of the Docker output volume to a new folder on this computer and make the
# files the card and the initrd builder need.
#
#   parts/04-android-tree/build/export.sh <new folder>
#
# Result in <new folder>:
#   ramdisk.img                 for part 02's mk-android-initrd.sh (ANDROID_RAMDISK=...)
#   android-system.img.xz       system.img (raw ext4, 4 GiB), xz-compressed
#   android-vendor.img.xz       vendor.img (raw ext4, 512 MiB), xz-compressed
#   android-*.img.xz.sha256     three lines in Passport Linux's format (launcher/initrd/install-card):
#                                 line 1: sha256 of the .xz     android-system.img.xz
#                                 line 2: sha256 of the raw     android-system.img
#                                 line 3: byte size of the raw  android-system.img
#   (part 08 REPORT.md, requests to part 04)
# The folder must not exist; it is made as <folder>.part and renamed at the end. Needs xz and sha256sum (or
# shasum) on this computer. The raw images are about 4.5 GiB together while being compressed.
#
# Environment:
#   PASSPORT_ANDROID_IMAGE        image name (default passport-android-build)
#   PASSPORT_ANDROID_OUT_VOLUME   output volume (default passport-android-out)
#   PASSPORT_ANDROID_NAME         container name prefix (default passport-android-build)
set -euo pipefail

[ $# = 1 ] || { awk 'NR > 5 && /^#/ { sub(/^# ?/, ""); print; next } NR > 5 { exit }' "$0" >&2; exit 64; }
IMAGE="${PASSPORT_ANDROID_IMAGE:-passport-android-build}"
OUT_VOLUME="${PASSPORT_ANDROID_OUT_VOLUME:-passport-android-out}"
NAME="${PASSPORT_ANDROID_NAME:-passport-android-build}-export"
command -v docker >/dev/null 2>&1 || export PATH="$PATH:/Applications/Docker.app/Contents/Resources/bin"
command -v docker >/dev/null 2>&1 || { echo "docker not found on PATH." >&2; exit 1; }
sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

target="$1"
case $target in /*) ;; *) target="$PWD/$target" ;; esac
if [ -e "$target" ] || [ -e "$target.part" ]; then
  echo "$target or $target.part exists already; give a new folder." >&2
  exit 1
fi
docker volume inspect "$OUT_VOLUME" >/dev/null 2>&1 || { echo "No volume $OUT_VOLUME." >&2; exit 1; }
mkdir -p "$target.part"
trap 'rm -rf "$target.part"' EXIT

docker run --rm --name "$NAME" --platform linux/amd64 \
  -v "$OUT_VOLUME":/out:ro -v "$target.part":/export \
  "$IMAGE" /bin/bash -c '
    set -e
    p=/out/target/product/passport
    for f in system.img vendor.img ramdisk.img; do
      [ -f "$p/$f" ] || { echo "no $f in the output volume: build systemimage vendorimage ramdisk first" >&2; exit 1; }
      cp "$p/$f" /export/
    done'

cd "$target.part"
for part in system vendor; do
  raw=$part.img
  # The installer checks the ext4 superblock magic (0xEF53 at byte 1080) like bb2droid's card tool did.
  [ "$(od -An -tx1 -j1080 -N2 "$raw" | tr -d ' \n')" = 53ef ] || { echo "$raw is not a raw ext4 image (sparse?)" >&2; exit 1; }
  size=$(wc -c < "$raw" | tr -d ' ')
  rawsha=$(sha "$raw")
  mv "$raw" "android-$part.img"
  xz -T0 -6 --check=crc32 "android-$part.img"
  xzsha=$(sha "android-$part.img.xz")
  printf '%s  %s\n%s  %s\n%s  %s\n' "$xzsha" "android-$part.img.xz" "$rawsha" "android-$part.img" "$size" "android-$part.img" \
    > "android-$part.img.xz.sha256"
done
cd - >/dev/null
mv "$target.part" "$target"
trap - EXIT
echo "Exported to $target"
ls -l "$target"
