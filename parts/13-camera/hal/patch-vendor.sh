#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport (part 13): add the camera to a copy of an existing vendor.img, without a full image build.
# Puts in the same files as device camera/camera.mk + BoardConfig.mk would:
#   AOSP camera provider 2.4 service, its rc, the -impl and the vendor libraries it needs (product out),
#   the libcamera HAL (hal/package.sh output), camera_hal.yaml, the feature xml, the vintf fragment,
#   init.passport.camera.rc + passport-camera.sh, the 17 camera modules, and ro.hardware.camera=libcamera.
# Labels come from the image's own etc/selinux/vendor_file_contexts. Nothing that exists is changed except
# build.prop (one line added). The camera stays off until persist.vendor.passport.camera=1 (rc file).
#
# Run in the build image (debugfs, readelf, python3):
#   patch-vendor.sh <base vendor.img> <product out> <camera-hal dir> <camera modules dir> <device camera dir> <out img>
set -euo pipefail
[ $# = 6 ] || { echo "usage: $0 <base img> <product out> <camera-hal> <modules> <device camera dir> <out img>" >&2; exit 2; }
BASE=$1 P=$2 HAL=$3 MOD=$4 DEV=$5 OUT=$6
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT

(cd "$HAL" && sha256sum -c --quiet SHA256SUMS)
(cd "$MOD" && sha256sum -c --quiet SHA256SUMS)
[ "$(ls "$MOD"/*.ko | wc -l)" = 17 ] || { echo "need the 17 camera modules" >&2; exit 1; }

# The vendor libraries the provider needs that the base image does not have (the rest are VNDK/LLNDK in /system).
dbg() { debugfs -R "$1" "$BASE" 2>/dev/null; }
have() { dbg "stat $1" | grep -q Inode; }
LIBS=(); seen=" "
queue=$(for f in "$P/vendor/bin/hw/android.hardware.camera.provider@2.4-service" \
                 "$P/vendor/lib/hw/android.hardware.camera.provider@2.4-impl.so"; do
          readelf -d "$f" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'; done | sort -u)
while [ -n "$queue" ]; do
  n=$(head -1 <<<"$queue"); queue=$(tail -n +2 <<<"$queue")
  case "$seen" in *" $n "*) continue;; esac; seen="$seen$n "
  have "/lib/$n" && continue
  if [ -f "$P/vendor/lib/$n" ]; then
    LIBS+=("$n"); queue="$queue"$'\n'"$(readelf -d "$P/vendor/lib/$n" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p')"
  fi
done
echo "vendor libraries added: ${#LIBS[@]}"

# path-in-image <- source, mode
FILES=(
  "/bin/hw/android.hardware.camera.provider@2.4-service|$P/vendor/bin/hw/android.hardware.camera.provider@2.4-service|0755"
  "/etc/init/android.hardware.camera.provider@2.4-service.rc|$P/vendor/etc/init/android.hardware.camera.provider@2.4-service.rc|0644"
  "/lib/hw/android.hardware.camera.provider@2.4-impl.so|$P/vendor/lib/hw/android.hardware.camera.provider@2.4-impl.so|0644"
  "/lib/hw/camera.libcamera.so|$HAL/lib/hw/camera.libcamera.so|0644"
  "/lib/libcamera.so|$HAL/lib/libcamera.so|0644"
  "/lib/libcamera-base.so|$HAL/lib/libcamera-base.so|0644"
  "/lib/libc++_shared.so|$HAL/lib/libc++_shared.so|0644"
  "/lib/libcamera/ipa/ipa_softisp.so|$HAL/lib/libcamera/ipa/ipa_softisp.so|0644"
  "/share/libcamera/ipa/softisp/uncalibrated.yaml|$HAL/share/libcamera/ipa/softisp/uncalibrated.yaml|0644"
  "/etc/libcamera/camera_hal.yaml|$DEV/camera_hal.yaml|0644"
  "/etc/permissions/android.hardware.camera.passport.xml|$DEV/android.hardware.camera.passport.xml|0644"
  "/etc/vintf/manifest/manifest_camera.xml|$DEV/manifest_camera.xml|0644"
  "/etc/init/init.passport.camera.rc|$DEV/init.passport.camera.rc|0644"
  "/bin/passport-camera.sh|$DEV/passport-camera.sh|0755"
)
for n in "${LIBS[@]}"; do FILES+=("/lib/$n|$P/vendor/lib/$n|0644"); done
for f in "$MOD"/*.ko; do FILES+=("/lib/modules/$(basename "$f")|$f|0644"); done
for e in "${FILES[@]}"; do
  IFS='|' read -r dst src _ <<<"$e"
  [ -f "$src" ] || { echo "missing $src" >&2; exit 1; }
  have "$dst" && { echo "already in the image: $dst" >&2; exit 1; }
done

# The general /vendor rules are in the system's plat_file_contexts, the specific ones in the image's own file.
[ -f "$P/system/etc/selinux/plat_file_contexts" ] || { echo "no plat_file_contexts in $P" >&2; exit 1; }
{ cat "$P/system/etc/selinux/plat_file_contexts"; dbg "cat /etc/selinux/vendor_file_contexts"; } > "$W/fc"
label() {  # libselinux order: an exact path wins, else the last matching regex
  python3 - "$W/fc" "/vendor$1" "$2" <<'PY'
import re, sys
fc, path, kind = sys.argv[1], sys.argv[2], sys.argv[3]
best = exact = None
for line in open(fc):
    t = line.split()
    if len(t) < 2 or t[0].startswith('#'): continue
    rx, ft, ctx = t[0], (t[1] if len(t) == 3 else ''), t[-1]
    if ft and ft != {'f': '--', 'd': '-d'}[kind]: continue
    if re.fullmatch(rx, path):
        if re.search(r'[.^$?*+|\[({\\]', rx): best = ctx
        else: exact = ctx
r = exact or best
if not r: sys.exit('no label for ' + path)
print(r)
PY
}
# Self-check: the matcher must give the labels the image already has.
for ref in /bin/hw/android.hardware.health@2.1-service:f /etc/init/init.passport.input.rc:f /lib/hw:d /lib:d \
           /lib/modules/passport-usbin.ko:f /bin/passport-net.sh:f /etc/permissions:d /etc/vintf/manifest:d; do
  p=${ref%:*}; want=$(dbg "ea_get $p security.selinux" | sed -n 's/.*= "\(.*\)\\000"/\1/p')
  got=$(label "$p" "${ref#*:}")
  [ "$got" = "$want" ] || { echo "label check failed: $p image=$want matcher=$got" >&2; exit 1; }
done
echo "label matcher agrees with the image"

cp "$BASE" "$W/img"
C="$W/cmds"; : > "$C"; n=0
setattrs() {  # path mode kind uid gid
  local l; l=$(label "$1" "$3"); n=$((n+1)); printf '%s\0' "$l" > "$W/l$n"
  echo "$1 $2 $l"
  { echo "sif $1 mode 0$( [ "$3" = d ] && echo 40 || echo 100 )${2#0}"; echo "sif $1 uid $4"; echo "sif $1 gid $5"
    echo "ea_set -f $W/l$n $1 security.selinux"; } >> "$C"
}
mkdirs() {
  local d=""; local part
  IFS=/ read -ra parts <<<"${1#/}"
  for part in "${parts[@]}"; do
    d="$d/$part"
    if ! have "$d" && ! grep -qx "mkdir $d" "$C"; then echo "mkdir $d" >> "$C"; setattrs "$d" 0755 d 0 2000; fi
  done
}
for e in "${FILES[@]}"; do
  IFS='|' read -r dst src mode <<<"$e"
  mkdirs "$(dirname "$dst")"
  echo "cd $(dirname "$dst")" >> "$C"; echo "write $src $(basename "$dst")" >> "$C"; echo "cd /" >> "$C"
  case "$dst" in /bin/*) g=2000;; *) g=0;; esac
  setattrs "$dst" "$mode" f 0 "$g"
done

# Existing files that get lines added: same file plus the lines, same mode, owner and label as before.
append() {  # <path in image> <grep pattern that must not be there yet> <text>
  local p=$1 f; f="$W/a$(basename "$p")"
  dbg "cat $p" > "$f"
  grep -q -E "$2" "$f" && { echo "$p already has $2" >&2; exit 1; }
  printf '%s' "$3" >> "$f"
  dbg "ea_get $p security.selinux" | sed -n 's/.*= "\(.*\)\\000"/\1/p' | tr -d '\n' > "$f.l"; printf '\0' >> "$f.l"
  local st mode uid gid; st=$(dbg "stat $p")
  mode=$(sed -n 's/.*Mode: *\([0-7]*\).*/\1/p' <<<"$st"); uid=$(sed -n 's/.*User: *\([0-9]*\).*/\1/p' <<<"$st")
  gid=$(sed -n 's/.*Group: *\([0-9]*\).*/\1/p' <<<"$st")
  { echo "rm $p"; echo "cd $(dirname "$p")"; echo "write $f $(basename "$p")"; echo "cd /"
    echo "sif $p mode 0100${mode#0}"; echo "sif $p uid $uid"; echo "sif $p gid $gid"
    echo "ea_set -f $f.l $p security.selinux"; } >> "$C"
}
append /build.prop '^ro.hardware.camera=' $'\n# part 13 camera (patch-vendor.sh)\nro.hardware.camera=libcamera\n'
# The camera nodes for the camera group (same lines as rootdir/etc/ueventd.passport.rc). Without them /dev/media0
# and the sub-devices stay root 0600 and the provider (user cameraserver) finds no camera.
append /etc/ueventd.rc '^/dev/(media|v4l-subdev)' $'\n# Rear camera (part 13, patch-vendor.sh)\n/dev/media*               0660   system     camera\n/dev/video*               0660   system     camera\n/dev/v4l-subdev*          0660   system     camera\n'

debugfs -w -f "$C" "$W/img" > "$W/log" 2>&1
if grep -i -E 'error|could not|not found|failed' "$W/log"; then echo "debugfs reported errors" >&2; exit 1; fi
e2fsck -fn "$W/img"
mv "$W/img" "$OUT"
echo "written $OUT"
