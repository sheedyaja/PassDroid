#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Derived from Passport Linux launcher/initrd/mk-initrd.sh (upstream commit 015cc4b4), GPL-3.0-or-later.
#
# mk-android-initrd.sh: build initrd.xz for starting Android on the Passport through the hand-off.
# Usage: ANDROID_RAMDISK=... BUSYBOX=... MODROOT=... FIRMWARE=... [SPF2_KO=...] [PHONE_FW=1] sh mk-android-initrd.sh [OUT]
#   ANDROID_RAMDISK  the ramdisk.img of the Android build (gzip or lz4 newc cpio) holding first-stage /init and
#                    /fstab.passport (part 04 installs part 03's fstab there)
#   BUSYBOX   a static armhf busybox (e.g. from Debian's busybox-static armhf package: dpkg-deb -x)
#   BUSYBOX_RUN  how to run that busybox on this host, if it cannot (e.g. qemu-arm on an Apple-silicon Docker)
#   MODROOT   the kernel's modules_install directory (contains lib/modules/<release>)
#   FIRMWARE  a directory holding, in the layout the kernel requests them:
#               brcm/brcmfmac4339-sdio.bin, brcm/brcmfmac4339-sdio.txt   Wi-Fi firmware and NVRAM
#               brcm/BCM4335C0.hcd                                       Bluetooth patch (also installed as BCM.hcd)
#               qcom/a330_pfp.fw, qcom/a330_pm4.fw                       Adreno 330 microcode (linux-firmware)
#               regulatory.db, regulatory.db.p7s                         wireless-regdb
#             See upstream bb10-scripts/get-firmware.sh for the files that come from the phone's own BB10.
#   SPF2_KO   bb10_spf2.ko (upstream modules/bb10_spf2), added to the module tree if it is not there yet
#   PHONE_FW=1  leave out the three files that come from the phone's own BB10 (release kits; upstream install.sh
#             adds them on the phone as a second archive in front of this one, fwcpio)
# The result: the Android ramdisk with its /init renamed /android-init, init-wrapper as /init, upstream's mb-end
# as /sbin/mb-end, busybox in /bin, the modules in /lib/modules/<release>, the firmware in /lib/firmware.
# Everything added sits in /bin, /sbin, /lib, /tmp, /fat and /init; cpio-merge.py refuses to replace any file of
# Android's. The kernel loads the initrd only up to linux,initrd-end, so build the dtb (mk-dtb-android.sh)
# against this file. Builds on a Linux host (depmod); test.sh runs it with stand-ins on any host.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-initrd.xz}
: "${ANDROID_RAMDISK:?set ANDROID_RAMDISK to the ramdisk.img of the Android build}"
: "${BUSYBOX:?set BUSYBOX to a static armhf busybox}" "${MODROOT:?set MODROOT}" "${FIRMWARE:?set FIRMWARE}"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
A=$T/add

mkdir -p $A/bin $A/sbin $A/tmp $A/fat $A/lib/firmware
install -m 755 "$BUSYBOX" $A/bin/busybox
install -m 755 "$D/init-wrapper" $A/init
install -m 755 "$D/mb-end" $A/sbin/mb-end
install -m 755 "$D/qthermal" $A/sbin/qthermal
# The applets init-wrapper and mb-end call.
for a in sh mount umount modprobe sed grep cut cat mkdir cp mv rm ls sleep sync dmesg readlink unshare; do
  ${BUSYBOX_RUN:-} "$BUSYBOX" --list | grep -qx $a || { echo "busybox lacks $a"; exit 1; }
done

cp -R "$MODROOT/lib/modules" $A/lib/
REL=$(ls $A/lib/modules)
NREL=$(ls $A/lib/modules | wc -l)
[ $NREL -eq 1 ] || { echo "MODROOT must hold exactly one kernel release"; exit 1; }
if [ -n "${SPF2_KO:-}" ] && [ -z "$(find $A/lib/modules -name bb10_spf2.ko)" ]; then
  mkdir -p $A/lib/modules/$REL/extra && install -m 644 "$SPF2_KO" $A/lib/modules/$REL/extra/
fi
depmod -b $A $REL
# Android's first-stage init loads the modules listed in /lib/modules/<release>/modules.load by itself
# (first_stage_init.cpp LoadKernelModules); the wrapper must stay the only one loading them, in its order.
[ -z "$(find $A/lib/modules -name 'modules.load*')" ] || { echo "a modules.load is in MODROOT: remove it"; exit 1; }

BRCM="brcm/brcmfmac4339-sdio.bin brcm/brcmfmac4339-sdio.txt brcm/BCM4335C0.hcd"
[ -z "${PHONE_FW:-}" ] || BRCM=
for f in $BRCM qcom/a330_pfp.fw qcom/a330_pm4.fw regulatory.db regulatory.db.p7s; do
  [ -s "$FIRMWARE/$f" ] || { echo "missing $FIRMWARE/$f"; exit 1; }
  mkdir -p "$(dirname $A/lib/firmware/$f)"
  install -m 644 "$FIRMWARE/$f" $A/lib/firmware/$f
done
# hci_bcm asks for the chip-name file first and BCM.hcd second.
[ -z "$BRCM" ] || cp $A/lib/firmware/brcm/BCM4335C0.hcd $A/lib/firmware/brcm/BCM.hcd
# Optional: the CLM, when the firmware folder has one (brcmfmac loads it only if it exists).
[ -z "$BRCM" ] || [ ! -s "$FIRMWARE/brcm/brcmfmac4339-sdio.clm_blob" ] ||
  install -m 644 "$FIRMWARE/brcm/brcmfmac4339-sdio.clm_blob" $A/lib/firmware/brcm/brcmfmac4339-sdio.clm_blob

python3 -I "$D/cpio-merge.py" "$ANDROID_RAMDISK" $A $T/initrd.cpio
# The kernel's xz decoder only accepts CRC32 (or no) integrity checks.
xz -9 --check=crc32 -c $T/initrd.cpio > "$OUT"
SIZE=$(wc -c < "$OUT")
echo "$OUT: $((SIZE)) bytes, kernel $REL"
