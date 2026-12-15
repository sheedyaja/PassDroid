#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport (part 04): put the build inputs that are never repository content into the source tree.
#
#   stage-inputs.sh <inputs folder> <LineageOS source root>
#   inside the container: run.sh with PASSPORT_INPUTS=<folder on the host>, then
#     /passport/parts/04-android-tree/build/stage-inputs.sh /passport-inputs /lineage
#
# <inputs folder> layout:
#   modules/lib/modules/<release>/...    part 01's "make modules_install INSTALL_MOD_PATH=modules" (exactly one
#                                        release), plus the three out-of-tree modules bb10_spf2, kpwr-poll and
#                                        passport-usbin anywhere under it or in extra-modules/
#   extra-modules/*.ko                   optional: the out-of-tree modules if they are not under modules/
#   sound-modules/*.ko                   optional: the sound set from the SND_JACK-off build (part 08,
#                                        audio/passport-sound.sh lists it). A module here with the same file name as
#                                        one under modules/ (snd-pcm, apr, q6*, ...) replaces it; the list is printed.
#                                        It must have the same vermagic. Without this folder Android has no sound.
#   camera-modules/*.ko                  optional: the camera set (part 13, kernel/build.sh "out/", all 17 modules).
#                                        Same rules as sound-modules/ (all or none, same vermagic, replaces a
#                                        module of the same name). Without this folder Android has no camera.
#   camera-hal/...                       optional: the libcamera camera HAL (part 13 hal/package.sh output: lib/,
#                                        share/, SHA256SUMS). Every file listed in hal/package.sh, checked against
#                                        SHA256SUMS. Without this folder the image has no camera HAL (camera/camera.mk).
#   firmware/regulatory.db, firmware/regulatory.db.p7s   wireless-regdb (ISC)
#   firmware/qcom/a330_pm4.fw, firmware/qcom/a330_pfp.fw  linux-firmware, only for PASSPORT_GFX=mesa (part 05
#                                        firmware.md has their sha256)
# Results:
#   <root>/vendor/passport-kernel/modules/*.ko   flat; BoardConfig.mk lists them as BOARD_VENDOR_KERNEL_MODULES
#   <root>/vendor/passport-firmware/...          device.mk (regdb) and part 05's device-graphics.mk (Adreno)
#   <root>/vendor/passport-camera-hal/...        camera/camera.mk and BoardConfig.mk (only with camera-hal/)
#
# Refuses: more or fewer than one kernel release, two modules with the same file name (sound-modules/ or
# camera-modules/ replacing one is the only exception), modules whose vermagic differ, a missing module that a part
# relies on later, and
# any of the files from the user's own BB10 (brcmfmac4339-sdio.bin/.txt/.clm_blob, BCM4335C0.hcd, dsp2.mbn,
# adsp.mdt): those never go into an image (AGENTS.md rule 5; part 02 and passport-sound.sh import them at boot).
set -euo pipefail
[ $# = 2 ] || { echo "usage: $0 <inputs folder> <LineageOS source root>" >&2; exit 2; }
IN=$(cd "$1" && pwd)
ROOT=$(cd "$2" && pwd)
[ -d "$ROOT/build/make" ] || { echo "$ROOT does not look like a LineageOS source tree." >&2; exit 1; }

# Modules needed after the ramdisk is gone, and who needs them.
#   brcmfmac brcmfmac-wcc brcmutil   Wi-Fi re-probe (part 02 DESIGN.md question 2)
#   bluetooth btbcm hci_uart         Bluetooth restart (part 02, part 07)
#   qcom-spmi-keypad rmi_core rmi_i2c kpwr-poll   late input load (part 06)
#   max17042_battery passport-usbin  gauge and charger (part 07)
#   qcom-spmi-vadc thermal-generic-adc            retry of the initrd's optional loads (part 02)
#   bb10_spf2                        diagnosis only; the initrd loads it first (part 02)
NEEDED="brcmfmac brcmfmac-wcc brcmutil bluetooth btbcm hci_uart qcom-spmi-keypad rmi_core rmi_i2c kpwr-poll
max17042_battery passport-usbin qcom-spmi-vadc thermal-generic-adc bb10_spf2"

rels=$(ls "$IN/modules/lib/modules" 2>/dev/null | wc -l)
[ "$rels" -eq 1 ] || { echo "$IN/modules/lib/modules must hold exactly one kernel release (found $rels)." >&2; exit 1; }
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
find "$IN/modules" "$IN/extra-modules" -name '*.ko' -type f 2>/dev/null > "$tmp/list" || true
dups=$(sed 's#.*/##' "$tmp/list" | sort | uniq -d)
[ -z "$dups" ] || { echo "module names appear twice: $dups" >&2; exit 1; }
# Optional sets: all of a set, or none. A module in a set replaces the one of the same name found so far.
#   opt_set <folder> <label> <module list>
opt_set() {
  local dir=$1 label=$2 list=$3 n repl= m
  find "$IN/$dir" -name '*.ko' -type f > "$tmp/set"
  sd=$(sed 's#.*/##' "$tmp/set" | sort | uniq -d)
  [ -z "$sd" ] || { echo "$label module names appear twice: $sd" >&2; exit 1; }
  for m in $list; do
    grep -q "/$m\.ko\$" "$tmp/set" || { echo "missing $label module $m.ko in $dir/" >&2; exit 1; }
  done
  while read -r f; do
    n=${f##*/}
    if grep -q "/$n\$" "$tmp/list"; then repl="$repl ${n%.ko}"; { grep -v "/$n\$" "$tmp/list" || true; } > "$tmp/l2"; mv "$tmp/l2" "$tmp/list"; fi
  done < "$tmp/set"
  cat "$tmp/set" >> "$tmp/list"
  echo "$dir/ replaces:${repl:- nothing}"
}
# The sound set (audio/passport-sound.sh).
SOUND="passport-adspon slimbus slim-qcom-ngd-ctrl passport-slimdt passport-aprdt passport-snd snd-timer snd-pcm
snd-compress snd-soc-core apr snd-q6dsp-common q6core q6afe q6afe-dai q6adm q6routing q6asm q6asm-dai"
if [ -d "$IN/sound-modules" ]; then
  opt_set sound-modules sound "$SOUND"
  NEEDED="$NEEDED qrtr-smd pdr_interface"
else
  echo "note: no sound-modules/ folder: the image has no sound modules (persist.vendor.passport.sound stays useless)"
fi
# The camera set (camera/passport-camera.sh, part 13).
CAMERA="mc v4l2-dv-timings videodev v4l2-async v4l2-fwnode v4l2-cci videobuf2-common videobuf2-memops
videobuf2-v4l2 videobuf2-dma-contig videobuf2-dma-sg passport-camdt-core passport-camdt-rear passport-camfix
i2c-qcom-cci qcom-camss imx135"
if [ -d "$IN/camera-modules" ]; then
  opt_set camera-modules camera "$CAMERA"
else
  echo "note: no camera-modules/ folder: the image has no camera modules (persist.vendor.passport.camera stays useless)"
fi
for m in $NEEDED; do
  grep -q "/$m\.ko\$" "$tmp/list" || { echo "missing module $m.ko" >&2; exit 1; }
done
# All modules must belong to one kernel build (vermagic, as part 01 checked for the out-of-tree ones).
while read -r f; do strings "$f" | sed -n 's/^vermagic=//p' | head -1; done < "$tmp/list" | sort -u > "$tmp/vm"
[ "$(wc -l < "$tmp/vm")" -eq 1 ] || { echo "modules from more than one kernel build (vermagic):" >&2; cat "$tmp/vm" >&2; exit 1; }

for f in brcmfmac4339-sdio.bin brcmfmac4339-sdio.txt brcmfmac4339-sdio.clm_blob BCM4335C0.hcd BCM.hcd dsp2.mbn adsp.mdt; do
  if find "$IN" -name "$f" | grep -q .; then
    echo "refusing: $f comes from the user's own BB10 and never goes into an image (AGENTS.md rule 5)." >&2; exit 1
  fi
done
for f in regulatory.db regulatory.db.p7s; do
  [ -s "$IN/firmware/$f" ] || { echo "missing $IN/firmware/$f (wireless-regdb)" >&2; exit 1; }
done

M="$ROOT/vendor/passport-kernel/modules"
F="$ROOT/vendor/passport-firmware"
rm -rf "$M" && mkdir -p "$M" "$F"
while read -r f; do install -m 644 "$f" "$M/"; done < "$tmp/list"
install -m 644 "$IN/firmware/regulatory.db" "$IN/firmware/regulatory.db.p7s" "$F/"
if [ -d "$IN/firmware/qcom" ]; then
  mkdir -p "$F/qcom"
  for f in a330_pm4.fw a330_pfp.fw; do
    [ -s "$IN/firmware/qcom/$f" ] && install -m 644 "$IN/firmware/qcom/$f" "$F/qcom/"
  done
fi
# The camera HAL (part 13): all files or none, each matching SHA256SUMS.
H="$ROOT/vendor/passport-camera-hal"
rm -rf "$H"
if [ -d "$IN/camera-hal" ]; then
  for f in lib/hw/camera.libcamera.so lib/libcamera.so lib/libcamera-base.so lib/libc++_shared.so \
           lib/libcamera/ipa/ipa_softisp.so share/libcamera/ipa/softisp/uncalibrated.yaml; do
    [ -s "$IN/camera-hal/$f" ] || { echo "camera-hal/ is missing $f (part 13 hal/package.sh makes all of them)" >&2; exit 1; }
    grep -q "  ./$f\$" "$IN/camera-hal/SHA256SUMS" || { echo "camera-hal/SHA256SUMS does not list $f" >&2; exit 1; }
  done
  (cd "$IN/camera-hal" && sha256sum -c --quiet SHA256SUMS) || { echo "camera-hal/ does not match its SHA256SUMS" >&2; exit 1; }
  mkdir -p "$H" && cp -R "$IN/camera-hal/lib" "$IN/camera-hal/share" "$IN/camera-hal/SHA256SUMS" "$H/"
  echo "staged the camera HAL into vendor/passport-camera-hal"
else
  echo "note: no camera-hal/ folder: the image has no camera HAL (apps see no camera)"
fi
echo "staged $(wc -l < "$tmp/list") modules ($(cat "$tmp/vm")) into vendor/passport-kernel/modules"
echo "staged firmware: $(cd "$F" && find . -type f | sort | tr '\n' ' ')"
