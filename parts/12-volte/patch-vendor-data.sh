#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Mobile data on by default in a built vendor.img (raw ext4), in place, without an Android build: the device tree
# (telephony/passport-ril.rc, telephony.mk) carries the same change for the next build.
#   patch-vendor-data.sh VENDOR.img PROJECT PASSPORT-BAMDMUX.ko LIBQ20-RIL.so
# Puts passport-bamdmux.ko, the new libq20-ril.so and part 12's passport-ril.rc (the card's vendor image has that
# one: it sets the RIL properties itself). Needs debugfs and e2fsck (e2fsprogs).
set -eu
IMG=$1 P=$2 KO=$3 LIB=$4
T=$(mktemp -d); trap 'rm -rf $T' EXIT
C=$T/cmds; : > $C
V=u:object_r:vendor_file:s0
X=u:object_r:vendor_configs_file:s0
put() {  # HOST IMAGE-PATH MODE LABEL GID
  [ -s "$1" ] || { echo "missing $1" >&2; exit 1; }
  if debugfs -R "stat $2" "$IMG" 2>/dev/null | grep -q '^Inode'; then echo "rm $2" >> $C; fi
  printf 'write %s %s\nsif %s mode 0%s\nsif %s uid 0\nsif %s gid %s\nea_set %s security.selinux "%s\\000"\n' \
    "$1" "$2" "$2" "$3" "$2" "$2" "$5" "$2" "$4" >> $C
}
for f in /etc/init/passport-ril.rc /lib/libq20-ril.so /lib/modules/passport-qmux.ko; do
  debugfs -R "stat $f" "$IMG" 2>/dev/null | grep -q '^Inode' || { echo "not in the image: $f" >&2; exit 1; }
done
put "$KO" /lib/modules/passport-bamdmux.ko 100644 $V 0
put "$LIB" /lib/libq20-ril.so 100644 $V 0
put $P/parts/12-volte/ril/passport-ril.rc /etc/init/passport-ril.rc 100644 $X 0
debugfs -w -f $C "$IMG" > $T/out 2>&1
grep -iE 'error|not found|no such|could not|ea_set:|denied|usage' $T/out && { echo "debugfs reported errors" >&2; exit 1; }
e2fsck -fn "$IMG" > $T/fsck 2>&1 || { cat $T/fsck >&2; exit 1; }
for pair in "$KO=/lib/modules/passport-bamdmux.ko" "$LIB=/lib/libq20-ril.so"; do
  debugfs -R "cat ${pair#*=}" "$IMG" 2>/dev/null | cmp - "${pair%%=*}"
done
debugfs -R 'cat /etc/init/passport-ril.rc' "$IMG" 2>/dev/null | cmp - $P/parts/12-volte/ril/passport-ril.rc
echo "patched: data on; e2fsck clean"
