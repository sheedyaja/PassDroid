#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Change files in a built vendor.img (raw ext4) in place, without an Android build. Same label, owner and mode as a
# neighbour file. Use when only files under /vendor change; the device tree carries the same changes for the next build.
#   patch-vendor-img.sh VENDOR.img PROJECT BUSYBOX MODROOT/lib/modules/RELEASE [EXTRA_RC]
# Needs debugfs and e2fsck (e2fsprogs).
set -eu
IMG=$1 P=$2 BB=$3 MR=$4 RC=${5:-}
T=$(mktemp -d); trap 'rm -rf $T' EXIT
C=$T/cmds; : > $C
put() {  # HOST IMAGE-PATH MODE LABEL
  [ -s "$1" ] || { echo "missing $1" >&2; exit 1; }
  if debugfs -R "stat $2" "$IMG" 2>/dev/null | grep -q '^Inode'; then echo "rm $2" >> $C; fi
  printf 'write %s %s\nsif %s mode 0%s\nsif %s uid 0\nsif %s gid %s\nea_set %s security.selinux "%s\\000"\n' \
    "$1" "$2" "$2" "$3" "$2" "$2" "$5" "$2" "$4" >> $C
}
V=u:object_r:vendor_file:s0
X=u:object_r:vendor_configs_file:s0
put $P/parts/07-connectivity-power/bin/passport-net.sh /bin/passport-net.sh 100755 $V 2000
put $P/parts/07-connectivity-power/bin/passport-fw.sh /bin/passport-fw.sh 100755 $V 2000
put $P/parts/04-android-tree/device/blackberry/passport/rootdir/bin/passport-bringup.sh /bin/passport-bringup.sh 100755 $V 2000
put $P/parts/06-input/keysd/passport-input-modules.sh /bin/passport-input-modules.sh 100755 $V 2000
if ! debugfs -R 'stat /etc/seccomp_policy' "$IMG" 2>/dev/null | grep -q '^Inode'; then
  printf 'mkdir /etc/seccomp_policy\nsif /etc/seccomp_policy mode 040755\nsif /etc/seccomp_policy gid 2000\nea_set /etc/seccomp_policy security.selinux "%s\\000"\n' "$X" >> $C
fi
put $P/parts/07-connectivity-power/seccomp/mediaextractor.policy /etc/seccomp_policy/mediaextractor.policy 100644 $X 0
put "$BB" /bin/busybox-passport 100755 $V 2000
put $P/parts/04-android-tree/device/blackberry/passport/rootdir/etc/init.passport.rc /etc/init/hw/init.passport.rc 100644 $X 0
debugfs -R 'cat /build.prop' "$IMG" 2>/dev/null > $T/build.prop
[ -s $T/build.prop ] || { echo "no /build.prop" >&2; exit 1; }
for k in ro.hw_timeout_multiplier; do
  grep -q "^$k=" $T/build.prop || grep "^$k=" $P/parts/04-android-tree/device/blackberry/passport/vendor.prop >> $T/build.prop
done
put $T/build.prop /build.prop 100600 $V 0
# The Bluetooth HAL exits and restarts for ever when it is not declared (phone, 2026-12-11).
debugfs -R 'cat /etc/vintf/manifest.xml' "$IMG" 2>/dev/null | grep -q 'android.hardware.bluetooth<' ||
  put $P/parts/07-connectivity-power/manifest_bluetooth.xml /etc/vintf/manifest/passport-bluetooth.xml 100644 $X 0
# hwservicemanager makes clients wait for a declared HAL: configstore is declared but not built.
debugfs -R 'cat /etc/vintf/manifest.xml' "$IMG" 2>/dev/null > $T/m0.xml
python3 -I - $T/m0.xml > $T/manifest.xml <<'PY'
import re,sys
s=open(sys.argv[1]).read()
b=[h for h in re.findall(r'[ \t]*<hal\b.*?</hal>\n',s,re.S) if 'android.hardware.configstore' in h]
assert len(b)<=1
for h in b: s=s.replace(h,'')
import xml.etree.ElementTree as E; E.fromstring(s.encode())
sys.stdout.write(s)
PY
put $T/manifest.xml /etc/vintf/manifest.xml 100644 $X 0
n=0
for k in $(debugfs -R 'ls -p /lib/modules' "$IMG" 2>/dev/null | cut -d/ -f6 | grep '\.ko$'); do
  f=$(find "$MR" -name "$k"); [ "$(echo "$f" | wc -l)" = 1 ] && [ -f "$f" ] || { echo "no single $k in $MR" >&2; exit 1; }
  put "$f" /lib/modules/$k 100644 $V 0; n=$((n + 1))
done
[ -z "$RC" ] || put "$RC" /etc/init/emu-root.rc 100644 $X 0
debugfs -w -f $C "$IMG" > $T/out 2>&1
grep -iE 'error|not found|no such|could not|ea_set:|denied|usage' $T/out && { echo "debugfs reported errors" >&2; exit 1; }
e2fsck -fn "$IMG" > $T/fsck 2>&1 || { cat $T/fsck >&2; exit 1; }
# Read back what was written.
for pair in $P/parts/07-connectivity-power/bin/passport-net.sh=/bin/passport-net.sh "$BB=/bin/busybox-passport"; do
  debugfs -R "cat ${pair#*=}" "$IMG" 2>/dev/null | cmp - "${pair%%=*}"
done
echo "patched: $n modules, scripts, busybox, manifest; e2fsck clean"
debugfs -R 'stat /bin/busybox-passport' "$IMG" 2>/dev/null | grep -E 'Mode|Group|selinux'
