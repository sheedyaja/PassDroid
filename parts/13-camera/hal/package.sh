#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport camera HAL (part 13): make the camera-hal/ input folder for part 04's stage-inputs.sh from
# the libcamera build (README.md). Stripped files only; no IPA signature (the phone has no crypto library, the
# patched IPA manager trusts modules under /vendor/lib/libcamera/ipa).
#   package.sh <libcamera install root (DESTDIR/vendor)> <libc++_shared.so> <out folder>
# Run inside passport-camhal:trixie (llvm-strip). Layout of <out folder>:
#   lib/hw/camera.libcamera.so  lib/libcamera.so  lib/libcamera-base.so  lib/libc++_shared.so
#   lib/libcamera/ipa/ipa_softisp.so  share/libcamera/ipa/softisp/uncalibrated.yaml
set -euo pipefail
[ $# = 3 ] || { echo "usage: $0 <install root> <libc++_shared.so> <out>" >&2; exit 2; }
S=$1 CXX=$2 O=$3
rm -rf "$O" && mkdir -p "$O/lib/hw" "$O/lib/libcamera/ipa" "$O/share/libcamera/ipa/softisp"
put() { install -m 644 "$1" "$2"; llvm-strip --strip-unneeded "$2"; }
put "$S/lib/libcamera-hal.so" "$O/lib/hw/camera.libcamera.so"
put "$S/lib/libcamera.so" "$O/lib/libcamera.so"
put "$S/lib/libcamera-base.so" "$O/lib/libcamera-base.so"
put "$CXX" "$O/lib/libc++_shared.so"
put "$S/lib/libcamera/ipa/ipa_softisp.so" "$O/lib/libcamera/ipa/ipa_softisp.so"
install -m 644 "$S/share/libcamera/ipa/softisp/uncalibrated.yaml" "$O/share/libcamera/ipa/softisp/"
(cd "$O" && find . -type f ! -name SHA256SUMS | sort | xargs sha256sum > SHA256SUMS)
du -sh "$O"
