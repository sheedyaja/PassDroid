#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
# mk-dtb-android.sh: build android.dtb for starting Android through the Passport hand-off, with upstream's own
# dts/mk-dtb.sh left unchanged (dtb-android.md says why each argument is there).
# Usage: UPSTREAM=.../Blackberry-10-Linux-Passport KSRC=/path/to/linux DTC=/path/to/dtc \
#        [BOOTARGS_EXTRA='...'] sh mk-dtb-android.sh INITRD [OUT.dtb]
#        sh mk-dtb-android.sh --print-args        print the Android arguments and the dts addition, build nothing
#   UPSTREAM  the Passport Linux checkout (read-only: its launcher/dts and launcher/loader/qload_layout.h are
#             copied to a temporary tree)
#   INITRD    the initrd from mk-android-initrd.sh: its size sets linux,initrd-end
#   BOOTARGS_EXTRA  more flags for a development boot (kx.test=1, androidboot.passport.boot_budget=0, ...)
# Three changes against Debian's dtb:
#   1. Boot arguments, through mk-dtb.sh's own BOOTARGS_EXTRA, which puts them at the FRONT of bootargs. The
#      length-sensitive kx.tzc= / kx.tzp= placeholders keep their text and length; tzpatch finds them by name.
#   2. /aliases mmc0 = &sdhc_2 (microSD) and mmc1 = &sdhc_3 (Wi-Fi SDIO), appended to the copied board file, so the
#      card is always mmcblk0 (part 03's fstab names it so; init-wrapper checks it). sdhc_1 (eMMC) stays disabled.
set -eu
D=$(cd "$(dirname "$0")" && pwd)

# The Android arguments. Values must not contain spaces, double quotes, '&' or backslashes (they go through a
# sed replacement inside mk-dtb.sh); '/' is escaped below.
ANDROID_ARGS="androidboot.hardware=passport androidboot.selinux=permissive androidboot.init_fatal_panic=true \
androidboot.passport.boot_budget=1200 firmware_class.path=/mnt/vendor/passport-fw printk.devkmsg=on panic=0"

ALIASES='
/* Android (part 02, mk-dtb-android.sh): the microSD card is always mmcblk0. */
/ {
	aliases {
		mmc0 = &sdhc_2;
		mmc1 = &sdhc_3;
	};
};'

ARGS="$ANDROID_ARGS${BOOTARGS_EXTRA:+ $BOOTARGS_EXTRA}"
case "$ARGS" in *'"'*|*'&'*|*'\'*) echo "mk-dtb-android: boot arguments must not hold \", & or \\" >&2; exit 1;; esac
case "$ARGS" in *kx.tzc*|*kx.tzp*|*kx.spin*) echo "mk-dtb-android: never set kx.tzc, kx.tzp or kx.spin here" >&2; exit 1;; esac

if [ "${1:-}" = --print-args ]; then
  echo "$ARGS"
  echo "$ALIASES"
  exit 0
fi

INITRD=$1
OUT=${2:-android.dtb}
: "${UPSTREAM:?set UPSTREAM to the Passport Linux checkout}"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/launcher/loader
cp -R "$UPSTREAM/launcher/dts" $T/launcher/dts
cp "$UPSTREAM/launcher/loader/qload_layout.h" $T/launcher/loader/
# 3. dts-patches/*.patch, in name order, on the copy (patch -p1 from the upstream root): fixes tested live on the
#    phone (CPU voltages for the fused grade, protected modem clocks, GPU 578 MHz point; parts/16-heat/INTEGRATION.md).
#    A patch that does not apply cleanly stops the build.
for p in "$D"/dts-patches/*.patch; do
  [ -f "$p" ] || continue
  patch -p1 -s -f -d $T < "$p" || { echo "mk-dtb-android: $(basename "$p") does not apply to upstream's dts" >&2; exit 1; }
  ! ls $T/launcher/dts/*.rej $T/launcher/dts/*.orig > /dev/null 2>&1 || { echo "mk-dtb-android: $(basename "$p") left .rej/.orig files" >&2; exit 1; }
done
B=$T/launcher/dts/qcom-msm8974pro-blackberry-passport.dts
grep -q '^&sdhc_2 {' $B && grep -q '^&sdhc_3 {' $B || { echo "mk-dtb-android: sdhc_2/sdhc_3 not in the board file" >&2; exit 1; }
grep -q 'aliases' $B && { echo "mk-dtb-android: the board file has aliases now: merge by hand" >&2; exit 1; }
printf '%s\n' "$ALIASES" >> $B
# mk-dtb.sh applies BOOTARGS_EXTRA with sed "s/bootargs = \"/bootargs = \"$BOOTARGS_EXTRA /": escape '/'.
ESC=$(printf '%s' "$ARGS" | sed 's,/,\\/,g')
BOOTARGS_EXTRA=$ESC sh $T/launcher/dts/mk-dtb.sh "$INITRD" "$OUT"
