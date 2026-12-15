#!/vendor/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Adapted for the BlackBerry Passport from bb2droid devices/classic/android/device/bluetooth/q20-bt-addr.sh
# (upstream commit c9880b87). Changes: paths and names; the HAL that consumes the file is different (below).
#
# passport-bt-addr.sh: chooses the Bluetooth address (BD_ADDR) of this phone. Installed as /vendor/bin/passport-bt-addr.sh
# and run once in post-fs-data by init.passport.connectivity.rc, as user bluetooth.
#
# Who reads the result: the Passport's Bluetooth HAL is AOSP's btlinux HAL (system/bt/vendor_libs/linux/interface,
# android12L-release) on the kernel's hci0. That HAL sets no address at all: the stack uses whatever the
# controller reports. DESIGN.md ("Bluetooth address") says when that is good enough and when part 04's small HAL
# addition (Broadcom Write_BD_ADDR, HCI 0xFC01, from this file) is needed. This script only maintains the file:
#   /data/vendor/bluetooth/bdaddr      "xx:xx:xx:xx:xx:xx\n", 0440, the address to program.
#
# Rules:
#   A  The kernel command line has a well-formed androidboot.btmacaddr (part 08 may pass BB10's own address):
#      that value is written to the file. (bb2droid removes the file instead, because its HAL reads the
#      property itself; ours does not.)
#   B  Otherwise a locally administered address made once on this phone (bdaddr.local) is used. The first time it
#      is drawn from /dev/urandom; the first byte has 0x02 set and 0x01 clear; an address whose last three bytes
#      fall in the inquiry-reserved range 9E8B00-9E8B3F is drawn again.
# The address is never logged.
# Host test only: P7_ROOT prefixes every absolute path.
R=${P7_ROOT:-}
umask 077

dir=$R/data/vendor/bluetooth
eff=$dir/bdaddr
loc=$dir/bdaddr.local

say() { log -p i -t passport-bt-addr "$*" 2>/dev/null; }
lower() { echo "$1" | tr 'A-F' 'a-f'; }

# Six pairs of lower-case hex digits joined by ':', not all zero, individual/group bit of the first byte clear.
valid() {
	case "$1" in
	[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]:[0-9a-f][0-9a-f]) ;;
	*) return 1 ;;
	esac
	[ "$1" != 00:00:00:00:00:00 ] || return 1
	b=$(printf '%d' "0x${1%%:*}")
	[ $((b & 1)) = 0 ]
}

# Write to a temporary file and rename it.
put() {
	printf '%s\n' "$1" > "$2.tmp" && chmod 0440 "$2.tmp" && mv -f "$2.tmp" "$2" && return 0
	rm -f "$2.tmp"
	return 1
}

[ -d "$dir" ] || { say "no $dir"; exit 1; }

# --- A: kernel command line ---
c=$(lower "$(getprop ro.boot.btmacaddr)")
if [ -n "$c" ]; then
	if valid "$c"; then
		[ "$(head -c 17 "$eff" 2>/dev/null)" = "$c" ] || put "$c" "$eff" || { say "could not write $eff"; exit 1; }
		say "address from androidboot.btmacaddr"
		exit 0
	fi
	say "androidboot.btmacaddr is malformed, ignored"
fi

# --- B: this phone's local address ---
mac=
[ -f "$loc" ] && mac=$(lower "$(head -c 17 "$loc")")
how=kept
if ! valid "$mac"; then
	mac=
	n=0
	while [ -z "$mac" ] && [ $n -lt 8 ]; do
		n=$((n + 1))
		h=$(od -An -v -N6 -tx1 $R/dev/urandom | tr -d ' \n')
		[ "${#h}" = 12 ] || continue
		case "$(echo "$h" | cut -c7-12)" in
		9e8b[0-3][0-9a-f]) continue ;;
		esac
		# 252 = 0xfc. Hex parsing is left to printf.
		b0=$(printf '%d' "0x$(echo "$h" | cut -c1-2)")
		b0=$(( (b0 & 252) | 2 ))
		mac=$(printf '%02x:%s:%s:%s:%s:%s' "$b0" "$(echo "$h" | cut -c3-4)" "$(echo "$h" | cut -c5-6)" \
			"$(echo "$h" | cut -c7-8)" "$(echo "$h" | cut -c9-10)" "$(echo "$h" | cut -c11-12)")
	done
	valid "$mac" || { say "could not make an address"; exit 1; }
	put "$mac" "$loc" || { say "could not write $loc"; exit 1; }
	how=new
fi
if [ "$(head -c 17 "$eff" 2>/dev/null)" != "$mac" ]; then
	put "$mac" "$eff" || { say "could not write $eff"; exit 1; }
fi
say "locally administered address ($how)"
exit 0
