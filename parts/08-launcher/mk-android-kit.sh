#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Derived from Passport Linux launcher/mk-kit.sh and launcher/stage.sh (upstream commit 015cc4b4),
# GPL-3.0-or-later.
#
# mk-android-kit.sh: assemble the Android kit, the folder a user unpacks onto the memory card and installs with one
# command on BB10 (android-install.sh), beside an installed Passport Linux. Nothing in the kit comes from a phone:
# the Wi-Fi/Bluetooth firmware is added by android-install.sh from the user's own BB10 (fwcpio), as an archive of
# fixed size in front of the initrd, exactly as for Debian. The kit carries no loader, watchdog tool or app: those
# are Passport Linux's and are shared (DESIGN.md, "Release kit").
#
# Usage: UPSTREAM=... ZIMAGE=... ANDROID_RAMDISK=... BUSYBOX=... MODROOT=... FIRMWARE=... KSRC=... [DTC=...]
#        [SPF2_KO=...] [BOOTARGS_EXTRA=...] sh mk-android-kit.sh OUTDIR
#   UPSTREAM  the Passport Linux checkout (read only: fwcpio/fwcpio.c for the firmware archive size,
#             loader/qload_layout.h for INITRD_FINAL, and the dts that part 02's mk-dtb-android.sh copies)
#   ZIMAGE    the kernel built with the Android config (part 01)
#   ANDROID_RAMDISK, BUSYBOX, MODROOT, FIRMWARE, SPF2_KO   as part 02's mk-android-initrd.sh takes them
#   KSRC, DTC  as part 02's mk-dtb-android.sh (and upstream mk-dtb.sh) take them
#   BOOTARGS_EXTRA  passed to mk-dtb-android.sh. Refused here if it holds androidboot.passport.boot_budget=0:
#             android-go.sh refuses such a dtb, so a kit with it could never launch
#   BOOTGLUE  part 02's folder (default: ../02-boot-glue beside this one)
# Checks before anything is written to OUTDIR (stage.sh's checks, for the initrd as the phone will load it):
#   1. the dtb's /chosen linux,initrd-end is INITRD_FINAL + firmware archive size + initrd size
#   2. the initrd holds exactly one lib/modules/<release>, the same one as MODROOT
#   3. the dtb carries androidboot.hardware=passport (android-go.sh's test for the Android dtb)
# Result: OUTDIR/passport-android-kit/ with KIT-SUMS.txt (the cksum list android-install.sh checks), and
# OUTDIR/passport-android-kit.zip.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
: "${UPSTREAM:?}" "${ZIMAGE:?}" "${ANDROID_RAMDISK:?}" "${BUSYBOX:?}" "${MODROOT:?}" "${FIRMWARE:?}" "${KSRC:?}"
OUT=${1:?usage: sh mk-android-kit.sh OUTDIR}
BOOTGLUE=${BOOTGLUE:-$D/../02-boot-glue}
U=$UPSTREAM/launcher
K=$OUT/passport-android-kit
DTC=${DTC:-dtc}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
die() { echo "mk-android-kit: $*" >&2; exit 1; }

case "${BOOTARGS_EXTRA:-}" in *androidboot.passport.boot_budget=0*)
  die "BOOTARGS_EXTRA has boot_budget=0: android-go.sh refuses that dtb (no self-reset for a boot loop)";; esac

# The firmware archive's size has one source: TOTAL in fwcpio.c.
FW_SIZE=$(sed -n 's/^#define TOTAL \([0-9]*\)L.*/\1/p' "$U/fwcpio/fwcpio.c")
[ -n "$FW_SIZE" ] || die "TOTAL not found in $U/fwcpio/fwcpio.c"
INITRD_FINAL=$(sed -n 's/^#define[[:space:]]\{1,\}INITRD_FINAL[[:space:]]\{1,\}\([^[:space:]]*\).*/\1/p' "$U/loader/qload_layout.h" | head -1)
[ -n "$INITRD_FINAL" ] || die "INITRD_FINAL not found in $U/loader/qload_layout.h"

# Build into T first; OUTDIR is touched only after every check passed.
mkdir -p "$T/k"
PHONE_FW=1 ANDROID_RAMDISK=$ANDROID_RAMDISK BUSYBOX=$BUSYBOX MODROOT=$MODROOT FIRMWARE=$FIRMWARE \
  SPF2_KO=${SPF2_KO:-} sh "$BOOTGLUE/mk-android-initrd.sh" "$T/k/initrd.xz"
# The device tree holds the end address of what the phone will load: FW_SIZE bytes of firmware archive, then
# this initrd. A stand-in of the same size (zero bytes for the firmware part) gives mk-dtb-android.sh that length.
head -c "$FW_SIZE" /dev/zero | cat - "$T/k/initrd.xz" > "$T/initrd-as-loaded"
UPSTREAM=$UPSTREAM KSRC=$KSRC DTC=$DTC BOOTARGS_EXTRA=${BOOTARGS_EXTRA:-} \
  sh "$BOOTGLUE/mk-dtb-android.sh" "$T/initrd-as-loaded" "$T/k/android.dtb"

# --- checks (from stage.sh) ---
dtb_initrd_end() {  # $1 dtb: the linux,initrd-end cell(s) as hex, nothing if absent
  if command -v fdtget >/dev/null 2>&1; then
    fdtget -t x "$1" /chosen linux,initrd-end 2>/dev/null
  else
    "$DTC" -I dtb -O dts "$1" 2>/dev/null | sed -n 's/.*linux,initrd-end = <\(.*\)>;.*/\1/p'
  fi
}
want=$((INITRD_FINAL + FW_SIZE + $(wc -c < "$T/k/initrd.xz")))
cells=$(dtb_initrd_end "$T/k/android.dtb" | sed 's/0x//g')
case "$cells" in ''|*[!0-9a-fA-F\ ]*) die "android.dtb has no readable linux,initrd-end";; esac
set -- $cells
[ $# -eq 1 ] || die "android.dtb linux,initrd-end is not one 32-bit cell"
[ $((0x$1)) -eq "$want" ] || die "initrd end mismatch: expected 0x$(printf '%x' "$want"), android.dtb has 0x$1"
rel=$(xz -dc "$T/k/initrd.xz" | cpio -it 2>/dev/null | sed -n 's#^\(\./\)\{0,1\}lib/modules/\([^/]*\)/.*#\2#p' | sort -u)
mod=$(ls "$MODROOT/lib/modules")
[ -n "$rel" ] && [ "$(echo "$rel" | wc -l | tr -d ' ')" = 1 ] || die "the initrd must hold exactly one lib/modules/<release>"
[ "$rel" = "$mod" ] || die "kernel release mismatch: initrd has $rel, MODROOT has $mod"
grep -q 'androidboot.hardware=passport' "$T/k/android.dtb" || die "android.dtb lacks androidboot.hardware=passport"

# --- the kit ---
rm -rf "$K"; mkdir -p "$K"
cp "$T/k/initrd.xz" "$T/k/android.dtb" "$K/"
cp "$ZIMAGE" "$K/zImage"
for f in android-go.sh linux-helper.sh android-install.sh; do cp "$D/$f" "$K/$f"; done
(cd "$K" && cksum $(ls | grep -v -e '^KIT-SUMS.txt$' -e '^android-install.sh$') > KIT-SUMS.txt)
# The kit as one zip (zip if it is there, else the Python zipfile module), for the phone's browser download.
rm -f "$OUT/passport-android-kit.zip"
if command -v zip >/dev/null 2>&1; then
  (cd "$OUT" && zip -q -r passport-android-kit.zip passport-android-kit)
else
  (cd "$OUT" && python3 -m zipfile -c passport-android-kit.zip passport-android-kit)
fi
echo "kit: $K (kernel release $rel)"; ls -l "$K" | awk 'NR>1 {print $5, $NF}'
