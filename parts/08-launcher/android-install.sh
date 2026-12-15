#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Derived from Passport Linux launcher/bb10-scripts/install.sh (upstream commit 015cc4b4), GPL-3.0-or-later: the
# kit check, the firmware step and the helper start are taken from there.
#
# android-install.sh (runs ON BB10 as root, once per Android kit): add the Android staged set beside Debian's.
# Run it from the unpacked kit folder passport-android-kit (on the card, or anywhere):
#   u_root
#   /proc/boot/pathtrust !/accounts/1000/removable/sdcard/passport-android-kit/android-install.sh
#   sh /accounts/1000/removable/sdcard/passport-android-kit/android-install.sh
# It needs Passport Linux's launcher installed first (its install.sh or the app's Set up): the loader, the
# watchdog tools, the firmware tools and the app come from there and are shared, never replaced.
#
# What it does, in order (it stops at the first step that fails, and says which):
#   1. checks the kit's files against KIT-SUMS.txt, and that Passport Linux's launcher is installed
#   2. copies this phone's Wi-Fi and Bluetooth firmware (get-firmware.sh, from BB10's own /base) and the ADSP
#      firmware (/radio/lib/firmware/dsp2.mbn, for sound) to the card's FAT folder passport-firmware, where
#      Android imports it at every boot (part 02, passport-boot.sh fw-import; part 04 passport-sound.sh)
#   3. stages the Android set in /var/rootdata/linux/android: zImage, android.dtb, and initrd.xz with the same
#      firmware archive in front (fwcpio), as Debian's install does, so the initrd can start Wi-Fi
#   4. writes android/sums.txt, the list android-go.sh checks before every launch
#   5. installs android-go.sh and the helper that serves both systems (linux-helper.sh, as
#      /var/addons/passport-linux/init/start.sh), and restarts the helper
# Nothing of Debian's staged set (zImage, initrd.xz, linux.dtb, sums.txt, linux-go.sh in /var/rootdata/linux) and
# none of the shared tools (qload, tzpatch, hcalc, tzpcap, fwcpio, P) is written. Running it again is safe: it
# replaces the same files. removal.md in parts/08-launcher undoes it.
# A later Debian reinstall (install.sh, or the app's Set up) puts back upstream's helper, which refuses the
# Android requests ("ignored an unknown request"): run this again after one.
#
# Optional: CLM=<file> also copies /base/lib/firmware/bcm/<file> (one of BB10's per-variant bcm_blob_bcm4339_*.bin,
# the Wi-Fi country and power table; inference, part 07 WIFI-2026-12-12.md) to the card as
# passport-firmware/brcm/brcmfmac4339-sdio.clm_blob. Without CLM, a CLM copied before is removed, so the card
# never keeps a stale one. Which variant this phone uses is not known yet: no default.
#
# Host test only: PASSPORT_TEST_ROOT prefixes every absolute path; PYTHON and HSTART as in install.sh.
R=${PASSPORT_TEST_ROOT:-}
K=$(cd "$(dirname "$0")" && pwd)	# this script's folder: the kit
L=$R/var/rootdata/linux
AD=$L/android
ADDON=$R/var/addons/passport-linux
CARD=$R/accounts/1000/removable/sdcard
PYTHON=${PYTHON:-"PYTHONHOME=/base/usr python3.2"}
HSTART=${HSTART:-$R/var/tmp/passport-helper-start.py}
KIT_FILES="zImage initrd.xz android.dtb android-go.sh linux-helper.sh"
SHARED="qload tzpatch hcalc fwcpio get-firmware.sh linux-go.sh"	# from Passport Linux's install, read only
N=5

say()  { echo "android-install: $*"; }
fail() { echo "android-install: FAILED: $*"; exit 1; }
# BB10 only runs or reads as a script a file it trusts; the mark lasts until the next BB10 restart.
trust() { $R/proc/boot/pathtrust !$1 > /dev/null 2>&1; }

# The helper start, verbatim from install.sh: "on -d" from inside the app left the helper in the app's session, so
# it is started from Python: fork, the child makes a new session (setsid), points stdin/out/err at /dev/null and
# runs start.sh with "now" (no 60 s boot wait); the parent returns at once.
write_helper_start() {
	cat <<'PYEOF'
import os
import sys

start = sys.argv[1]
if os.fork() == 0:
    os.setsid()
    null = os.open("/dev/null", os.O_RDWR)
    for fd in (0, 1, 2):
        os.dup2(null, fd)
    os.execv("/bin/sh", ["sh", start, "now"])
PYEOF
}
start_helper() {
	write_helper_start > "$HSTART" || fail "cannot write $HSTART"
	trust "$HSTART"
	eval "$PYTHON" "$HSTART" "$ADDON/init/start.sh"
	rc=$?
	rm -f "$HSTART"
	return $rc
}
# pids of running helpers: "pid args" lines from pidin, the [s]h trick keeps grep's own line out.
helper_pids() { pidin -F "%a %A" 2>/dev/null | grep "[s]h $ADDON/init/start.sh" | while read p rest; do echo $p; done; }

# Passport Linux's own tools this script runs: BB10 forgets their trust at every restart (found 2026-12-11).
for f in get-firmware.sh fwcpio; do [ -f $L/$f ] && trust $L/$f; done
mkdir -p $L 2>/dev/null && [ -w $L ] || fail "cannot write $L: run this as root"
cd "$K" || fail "kit folder $K"

say "1/$N checking the kit"
[ -f KIT-SUMS.txt ] || fail "KIT-SUMS.txt is missing from $K"
while read -r sum size name; do
  set -- $(cksum "$name" 2>/dev/null)
  [ "$1 $2" = "$sum $size" ] || fail "$name is missing or damaged: copy the kit to the card again"
done < KIT-SUMS.txt
for f in $KIT_FILES; do [ -s "$f" ] || fail "$f is missing from the kit"; done
for f in $SHARED; do
  [ -s $L/$f ] || fail "Passport Linux is not installed ($L/$f missing): set it up first (its app or install.sh)"
done
# A launch running now would read the files this install replaces.
pidin -F "%A" 2>/dev/null | grep -q -e '[l]inux-go.sh' -e '[a]ndroid-go.sh' && fail "a launch is running: try again later"

say "2/$N copying this phone's Wi-Fi and Bluetooth firmware to the card"
[ -d $CARD ] || fail "no memory card found at $CARD"
sh $L/get-firmware.sh $CARD/passport-firmware > /dev/null || fail "get-firmware.sh (firmware files not found under /base/lib/firmware)"
# The ADSP firmware for sound (part 04 audio/passport-sound.sh reads it from the card). Optional: a phone without
# it still installs, and Android then has no sound.
DSPSRC=$R/radio/lib/firmware/dsp2.mbn
if [ -s $DSPSRC ]; then
  cp $DSPSRC $CARD/passport-firmware/dsp2.mbn.new && mv $CARD/passport-firmware/dsp2.mbn.new $CARD/passport-firmware/dsp2.mbn ||
    fail "copy dsp2.mbn"
else
  say "note: no $DSPSRC, Android will have no sound"
fi
CLMDST=$CARD/passport-firmware/brcm/brcmfmac4339-sdio.clm_blob
case ${CLM:-} in
  '') rm -f $CLMDST ;;
  */*|.*) fail "CLM must be a plain file name in /base/lib/firmware/bcm" ;;
  *) [ -s $R/base/lib/firmware/bcm/$CLM ] || fail "CLM file $CLM not found in /base/lib/firmware/bcm"
     cp $R/base/lib/firmware/bcm/$CLM $CLMDST.new && mv $CLMDST.new $CLMDST || fail "copy CLM" ;;
esac

say "3/$N staging Android in $AD"
mkdir -p $AD && chmod 700 $AD || fail "create $AD"
rm -rf $AD/fw $AD/fw.cpio
sh $L/get-firmware.sh $AD/fw > /dev/null || fail "get-firmware.sh"
$L/fwcpio $AD/fw $AD/fw.cpio || fail "fwcpio"
cat $AD/fw.cpio "$K/initrd.xz" > $AD/initrd.new && mv $AD/initrd.new $AD/initrd.xz || fail "write initrd"
rm -rf $AD/fw $AD/fw.cpio
for f in zImage android.dtb; do cp "$f" $AD/$f.new && mv $AD/$f.new $AD/$f || fail "copy $f"; done
# Optional: the image fetcher and its config (linux-helper.sh's install-android uses them when the images are not
# on the card). A kit without them still installs.
for f in android-fetch.py images.conf; do
  if [ -f "$f" ]; then cp "$f" $AD/$f || fail "copy $f"; fi
done

say "4/$N writing the launch check list"
(cd $AD && cksum zImage initrd.xz android.dtb > sums.txt) || fail "sums.txt"

say "5/$N installing the launch script and the helper for both systems"
# New files are written beside and renamed over the old: a running sh keeps reading its old file.
cp android-go.sh $L/android-go.sh.new && mv $L/android-go.sh.new $L/android-go.sh || fail "copy android-go.sh"
cp linux-helper.sh $L/linux-helper.sh.new && mv $L/linux-helper.sh.new $L/linux-helper.sh || fail "copy linux-helper.sh"
mkdir -p $ADDON/init $ADDON/data || fail "create $ADDON"
cp linux-helper.sh $ADDON/init/start.sh.new && chmod 755 $ADDON/init/start.sh.new &&
  mv $ADDON/init/start.sh.new $ADDON/init/start.sh || fail "copy helper"
for f in android-go.sh linux-helper.sh android/android-fetch.py; do [ -f $L/$f ] && trust $L/$f; done
trust $ADDON/init/start.sh
# The running helper is upstream's (no Android requests) or an older copy: stop it and start the new one, so the
# Android buttons work without a BB10 restart (this phone has no working power key to restart it with).
for p in $(helper_pids); do kill $p 2>/dev/null; done
start_helper || fail "start the boot helper"
say "done. Open the Linux app and tap Install Android (erases the card) or Launch Android."
