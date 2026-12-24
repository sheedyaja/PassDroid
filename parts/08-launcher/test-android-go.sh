#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test for android-go.sh: runs it against a fake BB10 root (PASSPORT_TEST_ROOT) with fake BB10 commands on
# PATH: pidin, slay, cksum (logs, then the host's POSIX cksum), sleep (logs, returns at once), and in the fake root
# /proc/boot/pathtrust, the PPS objects (battery, backlight, buttons), and stand-ins for qload, tzpatch and hcalc
# that log their arguments. Nothing here touches a phone or a device. Prints PASS/FAIL per case; exits 1 on any FAIL.
# Usage: sh test-android-go.sh [SHELL]   (the shell that runs android-go.sh; default sh)
here=$(cd "$(dirname "$0")" && pwd)
SH=${1:-sh}
T=$(mktemp -d "${TMPDIR:-/tmp}/android-go-test.XXXXXX") || exit 1
trap '[ -n "${KEEP:-}" ] || rm -rf "$T"' EXIT	# KEEP=1 keeps the fake roots for a look
fails=0
total=0

check() {  # check LABEL COMMAND...
	label=$1
	shift
	total=$((total + 1))
	if "$@" >/dev/null 2>&1; then
		echo "PASS $label"
	else
		echo "FAIL $label"
		fails=$((fails + 1))
	fi
}

# --- fake commands on PATH (shared by every case; they log to $LOG, read state from $S) ---
B=$T/bin
mkdir -p "$B"
cat > "$B/pidin" <<'EOF'
#!/bin/sh
# pidin -P bide-msm8x60 -F "%a" | pidin -P bide-msm8x60 mem | pidin (process list from $S/procs)
echo "pidin $*" >> "$LOG"
if [ "$1" = -P ] && [ "$3" = -F ]; then echo "pid"; echo "4242"; exit 0; fi
if [ "$1" = -P ] && [ "$3" = mem ]; then
	echo "     pid tid name               prio STATE       code  data        stack"
	echo "bide-msm8x60 @78100000 400K 12K"
	exit 0
fi
cat "$S/procs"
EOF
cat > "$B/slay" <<'EOF'
#!/bin/sh
# slay -f NAME: removes NAME from the process list unless $S/stubborn holds it
echo "slay $*" >> "$LOG"
[ -f "$S/stubborn" ] && grep -qx "$2" "$S/stubborn" && exit 0
grep -v "$2" "$S/procs" > "$S/procs.new"; mv "$S/procs.new" "$S/procs"
EOF
cat > "$B/cksum" <<'EOF'
#!/bin/sh
echo "cksum $*" >> "$LOG"
exec /usr/bin/cksum "$@"
EOF
# A stubbed second is 0.02 s, so that the programs started in the background (the wait for the CPUs) get their time.
cat > "$B/sleep" <<'EOF'
#!/bin/sh
echo "sleep $*" >> "$LOG"
[ "$1" = 1 ] && exec /bin/sleep 0.02
exit 0
EOF
# on -C N PROGRAM: runs PROGRAM unless CPU N is listed in $S/off. $S/off-for: after that many calls all CPUs are on.
cat > "$B/on" <<'EOF'
#!/bin/sh
echo "on $*" >> "$LOG"
if [ -s "$S/off" ] && grep -qx "$2" "$S/off"; then
	[ -f "$S/off-for" ] && [ "$(grep -c '^on ' "$LOG")" -gt "$(cat "$S/off-for")" ] || exit 1
fi
shift 2
exec "$@"
EOF
chmod 755 "$B"/*

# new_root NAME: a fake BB10 root with Passport Linux and the Android staged set installed, a cool phone, a card with
# Android on it, bide running, USB services running, the screen dark.
new_root() {
	R=$T/$1
	S=$R/.state
	LOG=$S/log
	mkdir -p "$S" "$R/var/rootdata/linux/android" "$R/proc/boot" "$R/pps/system/BattMgr" "$R/pps/system/buttons" \
		"$R/pps/services/backlight/display0" "$R/accounts/1000/removable/sdcard" "$R/accounts/1000/shared/misc" "$R/dev/thermal"
	echo 512 > "$R/dev/thermal/tsens5"
	: > "$LOG"
	L=$R/var/rootdata/linux
	A=$L/android
	printf 'pathtrust %%s\n' > /dev/null
	{ echo '#!/bin/sh'; echo 'echo "pathtrust $*" >> "$LOG"'; } > "$R/proc/boot/pathtrust"
	# qload stand-in: logs "qload ARGS"; --dry-run exits with $S/dry-rc (default 0), printing $S/dry-out once per
	# line of it if present; --go prints the go output and returns (a real go does not return on success): call number n
	# prints line n of $S/go-out, and the usual failure after its last line. $S/dry-good: the check passes from that call on.
	cat > "$L/qload" <<'EOF'
#!/bin/sh
echo "qload $*" >> "$LOG"
case "$1" in
--dry-run)
	if [ -s "$S/dry-out" ]; then head -1 "$S/dry-out"; sed 1d "$S/dry-out" > "$S/dry-out.n"; mv "$S/dry-out.n" "$S/dry-out"; fi
	[ -f "$S/dry-good" ] && [ "$(grep -c '^qload --dry-run' "$LOG")" -ge "$(cat "$S/dry-good")" ] && exit 0
	exit $(cat "$S/dry-rc" 2>/dev/null || echo 0) ;;
--go)
	g=$(sed -n "$(grep -c '^qload --go' "$LOG")p" "$S/go-out" 2>/dev/null)
	[ -n "$g" ] && { echo "$g"; exit 1; }
	echo "hand-off reached (test stand-in)"; echo "FAIL: kcall returned rc=2"; exit 2 ;;
esac
EOF
	cat > "$L/tzpatch" <<'EOF'
#!/bin/sh
echo "tzpatch $*" >> "$LOG"
cp "$4" "$5"
# $S/tz-seq: call number n exits with word n (the last one sticks); else $S/tz-rc, else 0
if [ -s "$S/tz-seq" ]; then
	n=$(grep -c '^tzpatch' "$LOG"); i=0
	for r in $(cat "$S/tz-seq"); do i=$((i + 1)); [ $i = $n ] && break; done
	exit $r
fi
exit $(cat "$S/tz-rc" 2>/dev/null || echo 0)
EOF
	cat > "$L/hcalc" <<'EOF'
#!/bin/sh
echo "hcalc $*" >> "$LOG"
printf 'p-value-for-test' > "$2"
EOF
	chmod 755 "$R/proc/boot/pathtrust" "$L/qload" "$L/tzpatch" "$L/hcalc"
	printf 'not-a-real-key' > "$L/P"
	printf 'android-zimage' > "$A/zImage"
	printf 'android-initrd' > "$A/initrd.xz"
	printf 'dtb\000bootargs\000androidboot.hardware=passport androidboot.passport.boot_budget=1200 kx.tzc=XXXX\000' > "$A/android.dtb"
	(cd "$A" && /usr/bin/cksum zImage initrd.xz android.dtb > sums.txt)
	echo '@BattMgr' > "$R/pps/system/BattMgr/status"
	echo 'Temperature::{"Level":80,"Temperature":3150,"Voltage":4000}' >> "$R/pps/system/BattMgr/status"
	echo 'CurrentBrightness:n:0.000' > "$R/pps/services/backlight/display0/state"
	: > "$R/pps/system/buttons/status"
	touch "$R/accounts/1000/removable/sdcard/android-installed"
	printf 'usbmgr\nio-usb-dcd\nbide-msm8x60\n' > "$S/procs"
	export S LOG
}

# temp UNITS: the battery object with this Temperature (0.01 C)
temp() { printf '@BattMgr\nTemperature::{"Level":80,"Temperature":%s,"Voltage":4000}\n' "$1" > "$R/pps/system/BattMgr/status"; }
# go [ARGS]: run android-go.sh in the current root; status and output kept
go() {
	PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R $SH "$here/android-go.sh" "$@" > "$S/out" 2>&1
	echo $? > "$S/rc"
}
rc() { cat "$S/rc"; }
st() { cat "$R/accounts/1000/shared/misc/passport-linux/status"; }
lastst() { tail -1 "$R/accounts/1000/shared/misc/passport-linux/status"; }
nogo() { ! grep -q 'qload --go' "$LOG"; }
noloader() { ! grep -q '^qload' "$LOG"; }

# 1. normal launch: reaches the loader's go with the expected arguments, every step on the way
new_root normal
go
check "normal: the go ran with the self-reset options and the Android set" \
	grep -qx 'qload --go --fail-reset --safe-park --deadman --tight-park zImage initrd.xz run.dtb' "$LOG"
check "normal: the dry run ran first with the same arguments" \
	grep -qx 'qload --dry-run --fail-reset --safe-park --deadman --tight-park zImage initrd.xz run.dtb' "$LOG"
check "normal: dry run before tzpatch before go" sh -c "
	a=\$(grep -n '^qload --dry-run' '$LOG' | cut -d: -f1); b=\$(grep -n '^tzpatch' '$LOG' | head -1 | cut -d: -f1)
	c=\$(grep -n '^qload --go' '$LOG' | cut -d: -f1); [ \$a -lt \$b ] && [ \$b -lt \$c ]"
check "normal: tzpatch got bide's pid, the counter address, the shared P and the Android dtb" \
	grep -qx "tzpatch 4242 $((0x78100000 + 0x18e74 + 0x100)) $R/var/rootdata/linux/P android.dtb run.dtb" "$LOG"
check "normal: the loader ran from a fresh trusted copy in the Android folder" \
	sh -c "grep -q 'pathtrust !$R/var/rootdata/linux/android/q[0-9][0-9][0-9][0-9][0-9][0-9]\$' '$LOG'"
check "normal: tzpatch ran from a fresh trusted copy" \
	sh -c "grep -q 'pathtrust !$R/var/rootdata/linux/android/z[0-9][0-9][0-9][0-9][0-9][0-9]\$' '$LOG'"
check "normal: every staged file was checksummed" sh -c "grep -q '^cksum zImage' '$LOG' && grep -q '^cksum initrd.xz' '$LOG' && grep -q '^cksum android.dtb' '$LOG'"
check "normal: the USB services were stopped" sh -c "grep -q 'slay -f usbmgr' '$LOG' && grep -q 'slay -f io-usb-dcd' '$LOG'"
check "normal: usb-left 0 reported" grep -q 'usb-left: 0' "$R/accounts/1000/shared/misc/passport-linux/status"
check "normal: the dark screen was woken through PPS (down, then up)" \
	test "$(cat "$R/pps/system/buttons/status")" = "$(printf 'bid_power::b_down\nbid_power::b_up')"
check "normal: Starting Android said" grep -q 'Starting Android' "$R/accounts/1000/shared/misc/passport-linux/status"
check "normal: a returning loader ends in FAILED: loader returned" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: loader returned: FAIL: kcall returned rc=2'"
check "normal: exit 1 after a returned go" test "$(rc)" = 1
check "normal: no status line mentions a button, key or press" \
	sh -c "! grep -i -e button -e press -e 'hold ' -e ' key' '$R/accounts/1000/shared/misc/passport-linux/status'"
check "normal: Debian's staged names were not used" sh -c "! grep -q 'linux.dtb' '$LOG'"
check "normal: P was not recomputed" sh -c "! grep -q '^hcalc' '$LOG'"
check "normal: run.dtb written in the Android folder" test -s "$R/var/rootdata/linux/android/run.dtb"

# 1b. screen already on: no PPS events
new_root screenon
echo 'CurrentBrightness:n:0.800' > "$R/pps/services/backlight/display0/state"
go
check "screen on: no PPS button event" test ! -s "$R/pps/system/buttons/status"
check "screen on: go reached" grep -q '^qload --go' "$LOG"

# 1c. a USB service that survives one slay is slain again
new_root stubborn
echo usbmgr > "$S/stubborn"
go
check "usb survivor: reported" grep -q 'usb-left: 1' "$R/accounts/1000/shared/misc/passport-linux/status"
check "usb survivor: slain twice" test "$(grep -c 'slay -f usbmgr' "$LOG")" = 2

# 1d. no P yet: hcalc computes it into the shared folder
new_root nop
rm -f "$R/var/rootdata/linux/P"
go
check "no P: hcalc ran" grep -q '^hcalc 4242' "$LOG"
check "no P: P saved in the shared folder" test -s "$R/var/rootdata/linux/P"
check "no P: go reached" grep -q '^qload --go' "$LOG"

# 2. a changed staged file stops it before the loader
for f in zImage initrd.xz android.dtb; do
	new_root changed-$f
	printf 'X' >> "$R/var/rootdata/linux/android/$f"
	go
	check "changed $f: FAILED staged file changed" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: staged file changed: $f'"
	check "changed $f: loader never ran" noloader
done
new_root nosums
rm "$R/var/rootdata/linux/android/sums.txt"
go
check "no sums.txt: FAILED" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: staged file changed: sums.txt'"
check "no sums.txt: loader never ran" noloader

# 3. too warm: 30 waits a minute apart, then FAILED: too warm, no loader
new_root hot
temp 4610
go
check "too warm: FAILED: too warm" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: too warm'"
check "too warm: 30 waits of 60 s" test "$(grep -c '^sleep 60$' "$LOG")" = 30
check "too warm: temperature shown as 46.1 C" grep -q 'Phone too warm (46.1 C), waiting' "$R/accounts/1000/shared/misc/passport-linux/status"
check "too warm: loader never ran" noloader
new_root notemp
echo '@BattMgr' > "$R/pps/system/BattMgr/status"
go
check "temperature unreadable: treated as too warm" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: too warm'"
check "temperature unreadable: loader never ran" noloader
# just below 45.0 C passes without a wait, 45.0 C does not
new_root under45
temp 4499
go
check "44.99 C: passes the gate, no wait" sh -c "grep -q '^qload --go' '$LOG' && ! grep -q '^sleep 60\$' '$LOG'"
new_root at45
temp 4500
go
check "45.00 C: too warm, loader never ran" sh -c "grep -q 'FAILED: too warm' '$R/accounts/1000/shared/misc/passport-linux/status' && ! grep -q '^qload' '$LOG'"

# 4. dry-run failure stops it before tzpatch and the go
new_root dryfail
echo 1 > "$S/dry-rc"
go
check "dry run rc=1: FAILED: loader dry run rc=1" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: loader dry run rc=1'"
check "dry run rc=1: five tries" test "$(grep -c '^qload --dry-run' "$LOG")" = 5
check "dry run rc=1: each try ran from a new copy, and no copy was deleted" \
	test "$(ls "$R/var/rootdata/linux/android" | grep -c '^q[0-9][0-9][0-9][0-9][0-9][0-9]')" = 5
check "dry run rc=1: no tzpatch" sh -c "! grep -q '^tzpatch' '$LOG'"
check "dry run rc=1: no go" nogo
check "dry run rc=1: USB untouched" sh -c "! grep -q '^slay' '$LOG'"
# a content mismatch that passes on the repeat goes on, and so does a loader that BB10 misread (139)
new_root dryonce
echo 1 > "$S/dry-rc"; echo 3 > "$S/dry-good"
printf 'FAIL: verify initrd: content mismatch at 0x1000\nFAIL: verify kernel: content mismatch at 0x2000\n' > "$S/dry-out"
go
check "dry run mismatch twice: three tries, then go" sh -c "[ \$(grep -c '^qload --dry-run' '$LOG') = 3 ] && grep -q '^qload --go' '$LOG'"
check "dry run mismatch: the reason is in the status, without the word FAIL (the Mac's script stops at it)" \
	sh -c "grep 'loader check, try 1' '$R/accounts/1000/shared/misc/passport-linux/status' | grep 'content mismatch' | grep -vq FAIL"
new_root dry139
echo 139 > "$S/dry-rc"; echo 2 > "$S/dry-good"
go
check "dry run 139 once: a second copy, then go" sh -c "[ \$(grep -c '^qload --dry-run' '$LOG') = 2 ] && grep -q '^qload --go' '$LOG'"
# --dry stops after the dry run
new_root dryonly
go --dry
check "--dry: stops after Loader ready" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: dry run only, stopped'"
check "--dry: no go, no tzpatch" sh -c "! grep -q 'qload --go' '$LOG' && ! grep -q '^tzpatch' '$LOG'"

# 5. tzpatch: rc 3 is retried 5 times then fails; rc 1 fails at once
new_root tz3
echo 3 > "$S/tz-rc"
go
check "tzpatch rc=3: five tries" test "$(grep -c '^tzpatch' "$LOG")" = 5
check "tzpatch rc=3: FAILED, no go" sh -c "grep -q 'FAILED: watchdog patch rc=3' '$R/accounts/1000/shared/misc/passport-linux/status' && ! grep -q 'qload --go' '$LOG'"
new_root tz1
echo 1 > "$S/tz-rc"
go
check "tzpatch rc=1: one try, FAILED, no go" sh -c "[ \$(grep -c '^tzpatch' '$LOG') = 1 ] && grep -q 'FAILED: watchdog patch rc=1' '$R/accounts/1000/shared/misc/passport-linux/status' && ! grep -q 'qload --go' '$LOG'"

new_root tz139
echo '139 0' > "$S/tz-seq"
go
check "tzpatch misread (139): a new copy, then go" sh -c "grep -q '^qload --go' '$LOG' && [ \$(ls '$R/var/rootdata/linux/android' | grep -c '^z[0-9][0-9][0-9][0-9][0-9][0-9]') = 2 ]"

# 5b. the go: refusals that leave BB10 as it was are repeated, each time with a new counter; nothing else is
SEQ() { grep -e '^on -C 1' -e '^tzpatch' -e '^qload --go' "$LOG" | cut -c1-2 | tr '\n' ' '; }	# on, tz, ql
new_root gorefused
printf 'FAIL: tight-park workers not ready\nFAIL: verify initrd: content mismatch at 0x1000\n' > "$S/go-out"
go
check "go refused twice: wait for the CPUs, new counter and go, three times" \
	test "$(SEQ)" = "tz on tz ql on tz ql on tz ql "
check "go refused: a refusal line has no FAIL (the Mac's script stops at it)" \
	sh -c "grep 'start refused, try 1' '$R/accounts/1000/shared/misc/passport-linux/status' | grep 'workers not ready' | grep -vq FAIL"
check "go refused, then another failure: that one is reported and not repeated" \
	sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: loader returned: FAIL: kcall returned rc=2'"
new_root gocpu
for i in 1 2 3 4 5 6; do echo 'FAIL: tight-park workers not ready'; done > "$S/go-out"
go
check "go refused every time: five tries" test "$(grep -c '^qload --go' "$LOG")" = 5
check "go refused for a CPU every time: the text says too warm" \
	sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: too warm to start Android'"
new_root goother
go
check "another go failure: one go only" test "$(grep -c '^qload --go' "$LOG")" = 1
check "the chip temperature is logged with the go" grep -q 'Starting Android (about 2 minutes), try 1, chip 512' "$R/accounts/1000/shared/misc/passport-linux/status"

# 5c. the wait for CPUs 1-3
new_root cpuoff
printf '1\n2\n' > "$S/off"
echo 'FAIL: tight-park workers not ready' > "$S/go-out"; echo 3 > "$S/off-for"
go
check "CPUs 1 and 2 off: waits 60 s, says so, tries again when they are on" \
	sh -c "grep -q 'a CPU stayed off for 60 s' '$R/accounts/1000/shared/misc/passport-linux/status' && [ \$(grep -c '^qload --go' '$LOG') = 2 ]"
check "CPUs off: the user sees the wait" grep -q 'Phone too warm to start Android yet' "$R/accounts/1000/shared/misc/passport-linux/status"
new_root cpuon
touch "$R/var/rootdata/linux/android/cpu1.on"
go
check "all CPUs on: no such text" sh -c "! grep -q 'too warm' '$R/accounts/1000/shared/misc/passport-linux/status'"
check "no busy loops (they heat the chip and BB10 switches CPUs off)" sh -c "! grep -q 'lt 1000000' '$here/android-go.sh'"
check "no copy of a program is deleted by the launch" sh -c "! sed 's/#.*//' '$here/android-go.sh' | grep -E 'rm [^;]*(\\$[HQZ]|\[qz)'"
Q=$here/../../upstream/Blackberry-10-Linux-Passport/launcher/loader/qload.c
check "the loader still prints 'workers not ready' and 'content mismatch'" \
	sh -c "grep -q 'FAIL: tight-park workers not ready' '$Q' && grep -q 'content mismatch' '$Q'"

# 6. the armed recovery: not the Android dtb, or a dtb with boot_budget=0, is refused before the loader
new_root debiandtb
printf 'dtb\000bootargs\000maxcpus=4 rdinit=/init kx.tzc=XXXX\000' > "$R/var/rootdata/linux/android/android.dtb"
(cd "$R/var/rootdata/linux/android" && /usr/bin/cksum zImage initrd.xz android.dtb > sums.txt)
go
check "Debian dtb in the Android set: refused" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: not the Android device tree'"
check "Debian dtb in the Android set: loader never ran" noloader
new_root budget0
printf 'dtb\000bootargs\000androidboot.hardware=passport androidboot.passport.boot_budget=0 kx.tzc=XXXX\000' > "$R/var/rootdata/linux/android/android.dtb"
(cd "$R/var/rootdata/linux/android" && /usr/bin/cksum zImage initrd.xz android.dtb > sums.txt)
go
check "boot_budget=0: refused" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: device tree has the development flag boot_budget=0'"
check "boot_budget=0: loader never ran" noloader
new_root budget1200
printf 'dtb\000bootargs\000androidboot.hardware=passport androidboot.passport.boot_budget=600 kx.tzc=XXXX\000' > "$R/var/rootdata/linux/android/android.dtb"
(cd "$R/var/rootdata/linux/android" && /usr/bin/cksum zImage initrd.xz android.dtb > sums.txt)
go
check "boot_budget=600: accepted" grep -q '^qload --go' "$LOG"
# the options themselves: a copy of the script with --deadman removed from QOPTS must refuse
new_root nodeadman
sed 's/^QOPTS="--fail-reset --safe-park --deadman --tight-park"/QOPTS="--fail-reset --safe-park --tight-park"/' "$here/android-go.sh" > "$T/nodeadman.sh"
check "mutation applied (QOPTS without --deadman)" sh -c "! grep -q '^QOPTS=.*--deadman' '$T/nodeadman.sh'"
PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R $SH "$T/nodeadman.sh" > "$S/out" 2>&1
check "QOPTS without --deadman: refused" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: loader options lack the self-reset'"
check "QOPTS without --deadman: loader never ran" noloader
sed 's/^QOPTS="--fail-reset --safe-park --deadman --tight-park"/QOPTS="--safe-park --deadman --tight-park"/' "$here/android-go.sh" > "$T/noreset.sh"
new_root noreset
PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R $SH "$T/noreset.sh" > "$S/out" 2>&1
check "QOPTS without --fail-reset: refused" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: loader options lack the self-reset'"
# QOPTS is not taken from the environment
new_root envqopts
QOPTS="--go" QBAD= go
check "QOPTS from the environment ignored" grep -qx 'qload --go --fail-reset --safe-park --deadman --tight-park zImage initrd.xz run.dtb' "$LOG"
check "the script sets QOPTS itself (no \${QOPTS:-})" sh -c "! grep -q 'QOPTS:-' '$here/android-go.sh'"

# 7. the card
new_root nocard
rm -rf "$R/accounts/1000/removable/sdcard"
go
check "no card: FAILED: no memory card, no loader" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: no memory card' && ! grep -q '^qload' '$LOG'"
new_root notinstalled
rm "$R/accounts/1000/removable/sdcard/android-installed"
go
check "card without Android: FAILED: Install Android, no loader" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: Android is not on this card' && ! grep -q '^qload' '$LOG'"
new_root installrun
rm "$R/accounts/1000/removable/sdcard/android-installed"
echo "erase-card-and-install-android v1" > "$R/accounts/1000/removable/sdcard/android-install"
go
check "install run (consent marker, not installed yet): go reached" grep -q '^qload --go' "$LOG"

# 8. Android not set up
new_root nosetup
rm -rf "$R/var/rootdata/linux/android"
go
check "no Android folder: FAILED: Android is not set up" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: Android is not set up'"

# 9. a restage during the heat wait cancels the run
new_root restage
temp 4500
# the fake sleep cools the phone and restages on its first call
cat > "$T/bin2-sleep" <<EOF
#!/bin/sh
echo "sleep \$*" >> "\$LOG"
printf '@BattMgr\nTemperature::{"Temperature":3000}\n' > "$R/pps/system/BattMgr/status"
echo restaged >> "$R/var/rootdata/linux/android/sums.txt"
EOF
mkdir -p "$T/bin2"; cp "$B"/* "$T/bin2/"; mv "$T/bin2-sleep" "$T/bin2/sleep"; chmod 755 "$T/bin2/sleep"
PATH="$T/bin2:$PATH" PASSPORT_TEST_ROOT=$R $SH "$here/android-go.sh" > "$S/out" 2>&1
check "restaged during the heat wait: FAILED, no loader" sh -c "tail -1 '$R/accounts/1000/shared/misc/passport-linux/status' | grep -q 'FAILED: restaged during heat wait' && ! grep -q '^qload' '$LOG'"

# 10. the safety steps that are the same in the upstream base (015cc4b4) are still in android-go.sh, with their comment
U=$here/../../upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/linux-go.sh
for line in \
	'# Staged-file check: sums.txt holds the `cksum` lines of the staged files; any change fails the run.' \
	'# A restage during a long heat wait cancels this run: the launcher, still waiting, would otherwise boot the' \
	"# BB10's USB device controller keeps DMA-ing into its old buffers after the hand-off, over the kernel: stop it." \
	'QOPTS="--fail-reset --safe-park --deadman --tight-park"	# qload options'; do
	check "upstream line kept: ${line%%:*}" sh -c 'grep -qF -- "$1" "$2" && grep -qF -- "$1" "$3"' sh "$line" "$U" "$here/android-go.sh"
done
# BB10 builtin-only limits: no head, awk or printf in the script itself (comments aside)
check "no head/awk/printf in android-go.sh code" sh -c "! sed 's/#.*//' '$here/android-go.sh' | grep -w -e head -e awk -e printf"

echo "$total checks: $((total - fails)) passed, $fails failed ($SH)"
[ "$fails" -eq 0 ]
