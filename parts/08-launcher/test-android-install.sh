#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test for android-install.sh: installs a stub Android kit into a fake BB10 root (PASSPORT_TEST_ROOT) that has
# Passport Linux installed (stub tools, a stub Debian staged set). Fake pidin on PATH; the "running helper" is a
# real sleeping process of this test, so the install's kill can only hit it. The helper start (Python on the phone)
# is a recorder. Checks the Android set, its sums, the firmware, the helper, and that nothing of Debian's changed.
# Prints PASS/FAIL per case; exits 1 on any FAIL.
# Usage: sh test-android-install.sh [SHELL]
here=$(cd "$(dirname "$0")" && pwd)
SH=${1:-sh}
T=$(mktemp -d "${TMPDIR:-/tmp}/android-install-test.XXXXXX") || exit 1
OLD=
trap '[ -n "$OLD" ] && kill $OLD 2>/dev/null; [ -n "${KEEP:-}" ] || rm -rf "$T"' EXIT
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

B=$T/bin
mkdir -p "$B"
# pidin -F "%a %A": "pid args" of the running helper (pid in $S/helper-pid) and of a running launch ($S/launch)
cat > "$B/pidin" <<'EOF'
#!/bin/sh
echo "pidin $*" >> "$LOG"
p=$(cat "$S/helper-pid" 2>/dev/null)
case "$2" in
"%a %A") echo "pid Arguments"; [ -n "$p" ] && echo "$p sh $HELPER"; [ -f "$S/launch" ] && echo "99999 sh /var/rootdata/linux/android-go.sh" ;;
"%A") echo "Arguments"; [ -n "$p" ] && echo "sh $HELPER"; [ -f "$S/launch" ] && echo "sh /var/rootdata/linux/android-go.sh" ;;
esac
exit 0
EOF
# the helper start's Python, recorded
cat > "$B/fakepython" <<'EOF'
#!/bin/sh
echo "python $*" >> "$LOG"
EOF
chmod 755 "$B"/*

# the stub kit, made once
KIT=$T/kit/passport-android-kit
mkdir -p "$KIT"
printf 'android-zimage' > "$KIT/zImage"
printf 'android-initrd-xz' > "$KIT/initrd.xz"
printf 'dtb androidboot.hardware=passport' > "$KIT/android.dtb"
cp "$here/android-go.sh" "$here/linux-helper.sh" "$here/android-install.sh" "$KIT/"
(cd "$KIT" && /usr/bin/cksum zImage initrd.xz android.dtb android-go.sh linux-helper.sh > KIT-SUMS.txt)

# new_root NAME: Passport Linux installed (stub tools and Debian set), a card, a helper running
new_root() {
	R=$T/$1
	S=$R/.state
	LOG=$S/log
	L=$R/var/rootdata/linux
	CARD=$R/accounts/1000/removable/sdcard
	HELPER=$R/var/addons/passport-linux/init/start.sh
	export S LOG HELPER
	mkdir -p "$S" "$L" "$R/proc/boot" "$CARD" "$R/var/addons/passport-linux/init" "$R/var/tmp"
	: > "$LOG"
	{ echo '#!/bin/sh'; echo 'echo "pathtrust $*" >> "$LOG"'; } > "$R/proc/boot/pathtrust"
	for f in qload tzpatch hcalc tzpcap; do printf "stub-$f" > "$L/$f"; done
	printf 'not-a-real-key' > "$L/P"
	# get-firmware.sh DEST: three files in DEST/brcm
	printf 'mkdir -p $1/brcm; for f in brcmfmac4339-sdio.bin brcmfmac4339-sdio.txt BCM4335C0.hcd; do echo fw-$f > $1/brcm/$f; done\n' > "$L/get-firmware.sh"
	# fwcpio DIR OUT: a fixed-size archive standing in for the firmware cpio
	printf '#!/bin/sh\n[ -d "$1/brcm" ] || exit 1\nprintf FWCPIO-FIXED-SIZE > "$2"\n' > "$L/fwcpio"
	chmod 755 "$R/proc/boot/pathtrust" "$L/fwcpio"
	cp "$here/../../upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/linux-go.sh" "$L/linux-go.sh"
	cp "$here/../../upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/linux-helper.sh" "$L/linux-helper.sh"
	cp "$L/linux-helper.sh" "$HELPER"
	printf 'debian-zimage' > "$L/zImage"; printf 'debian-initrd' > "$L/initrd.xz"; printf 'debian-dtb' > "$L/linux.dtb"
	(cd "$L" && /usr/bin/cksum zImage initrd.xz linux.dtb > sums.txt)
	(cd "$L" && /usr/bin/cksum zImage initrd.xz linux.dtb sums.txt linux-go.sh qload tzpatch hcalc tzpcap fwcpio get-firmware.sh P) > "$S/debian-before"
}
# a running "helper": a sleeping process of this test
start_old() { sleep 300 & OLD=$!; echo $OLD > "$S/helper-pid"; }
inst() {
	PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R PYTHON="sh $B/fakepython" HSTART=$R/var/tmp/hstart.py \
		$SH "${1:-$KIT}/android-install.sh" > "$S/out" 2>&1
	echo $? > "$S/rc"
}

# 1. a normal install
new_root normal
start_old
inst
A=$L/android
check "normal: exit 0" test "$(cat "$S/rc")" = 0
check "normal: done line" grep -q 'android-install: done' "$S/out"
check "normal: zImage staged" cmp -s "$KIT/zImage" "$A/zImage"
check "normal: android.dtb staged" cmp -s "$KIT/android.dtb" "$A/android.dtb"
check "normal: initrd.xz = firmware archive + kit initrd" test "$(cat "$A/initrd.xz")" = "FWCPIO-FIXED-SIZEandroid-initrd-xz"
check "normal: sums.txt matches the staged files" sh -c "cd '$A' && while read -r s z n; do set -- \$(/usr/bin/cksum \"\$n\"); [ \"\$1 \$2\" = \"\$s \$z\" ] || exit 1; done < sums.txt && [ \$(wc -l < sums.txt) -eq 3 ]"
check "normal: sums.txt names the Android set" test "$(cut -d' ' -f3 "$A/sums.txt" | tr '\n' ' ')" = "zImage initrd.xz android.dtb "
check "normal: no firmware left over in the Android folder" sh -c "[ ! -e '$A/fw' ] && [ ! -e '$A/fw.cpio' ] && [ ! -e '$A/initrd.new' ]"
check "normal: firmware copied to the card's passport-firmware" sh -c "[ -s '$CARD/passport-firmware/brcm/brcmfmac4339-sdio.bin' ] && [ -s '$CARD/passport-firmware/brcm/BCM4335C0.hcd' ]"
check "normal: android-go.sh installed" cmp -s "$here/android-go.sh" "$L/android-go.sh"
check "normal: the helper for both systems installed in L" cmp -s "$here/linux-helper.sh" "$L/linux-helper.sh"
check "normal: the helper for both systems installed as start.sh" cmp -s "$here/linux-helper.sh" "$HELPER"
check "normal: start.sh executable" test -x "$HELPER"
check "normal: no .new files left" sh -c "! ls '$L'/*.new '$R/var/addons/passport-linux/init'/*.new 2>/dev/null | grep -q ."
check "normal: android-go.sh and start.sh trust-marked" sh -c "grep -q 'pathtrust !$L/android-go.sh' '$LOG' && grep -q 'pathtrust !$HELPER' '$LOG'"
sleep 0.2 2>/dev/null || sleep 1
check "normal: the old helper was stopped" sh -c "! kill -0 $OLD"
check "normal: the new helper was started (Python, start.sh)" grep -q "python $R/var/tmp/hstart.py $HELPER" "$LOG"
check "normal: the start program removed" test ! -e "$R/var/tmp/hstart.py"
(cd "$L" && /usr/bin/cksum zImage initrd.xz linux.dtb sums.txt linux-go.sh qload tzpatch hcalc tzpcap fwcpio get-firmware.sh P) > "$S/debian-after"
check "normal: Debian's staged set, linux-go.sh, the tools and P unchanged" cmp -s "$S/debian-before" "$S/debian-after"
# the helper start program is upstream's (the same Python lines)
UPI=$here/../../upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/install.sh
check "helper start program is upstream's" sh -c "[ \"\$(sed -n '/^write_helper_start() {\$/,/^}\$/p' '$UPI')\" = \"\$(sed -n '/^write_helper_start() {\$/,/^}\$/p' '$here/android-install.sh')\" ]"

# 1b. running it again is safe and gives the same result
cp "$A/sums.txt" "$S/sums1"
inst
check "again: exit 0" test "$(cat "$S/rc")" = 0
check "again: same sums" cmp -s "$S/sums1" "$A/sums.txt"

# 1d. the ADSP firmware: a note without it, copied with it
check "dsp: no dsp2.mbn -> note, no file" sh -c "grep -q 'no .*dsp2.mbn' '$S/out' && [ ! -e '$CARD/passport-firmware/dsp2.mbn' ]"
mkdir -p "$R/radio/lib/firmware"; printf 'dsp-stand-in' > "$R/radio/lib/firmware/dsp2.mbn"
inst
check "dsp: exit 0" test "$(cat "$S/rc")" = 0
check "dsp: copied to the card" cmp -s "$R/radio/lib/firmware/dsp2.mbn" "$CARD/passport-firmware/dsp2.mbn"
check "dsp: no .new left" test ! -e "$CARD/passport-firmware/dsp2.mbn.new"

# 1c. the optional CLM copy
mkdir -p "$R/base/lib/firmware/bcm"; printf 'clm-stand-in' > "$R/base/lib/firmware/bcm/bcm_blob_bcm4339_windermerena.bin"
CLMF=$CARD/passport-firmware/brcm/brcmfmac4339-sdio.clm_blob
check "clm: none without CLM" test ! -e "$CLMF"
(CLM=bcm_blob_bcm4339_windermerena.bin; export CLM; inst)
check "clm: exit 0" test "$(cat "$S/rc")" = 0
check "clm: copied as brcmfmac4339-sdio.clm_blob" cmp -s "$R/base/lib/firmware/bcm/bcm_blob_bcm4339_windermerena.bin" "$CLMF"
inst
check "clm: removed again by an install without CLM" test ! -e "$CLMF"
(CLM=bcm_blob_nothere.bin; export CLM; inst)
check "clm: unknown file fails" grep -q 'FAILED: CLM file bcm_blob_nothere.bin not found' "$S/out"
(CLM=../bcm/x; export CLM; inst)
check "clm: a path is refused" grep -q 'FAILED: CLM must be a plain file name' "$S/out"

# 2. a damaged kit file: stop at step 1, nothing staged
mkdir -p "$T/bad"; cp -R "$KIT" "$T/bad/"
printf X >> "$T/bad/passport-android-kit/initrd.xz"
new_root damaged
inst "$T/bad/passport-android-kit"
check "damaged kit: FAILED, names the file" grep -q 'FAILED: initrd.xz is missing or damaged' "$S/out"
check "damaged kit: nothing staged" test ! -e "$L/android"
check "damaged kit: helper not replaced" cmp -s "$L/linux-helper.sh" "$HELPER"
mkdir -p "$T/nosums"; cp -R "$KIT" "$T/nosums/"; rm "$T/nosums/passport-android-kit/KIT-SUMS.txt"
new_root nosums
inst "$T/nosums/passport-android-kit"
check "no KIT-SUMS.txt: FAILED" grep -q 'FAILED: KIT-SUMS.txt is missing' "$S/out"

# 3. Passport Linux not installed
new_root noqload
rm "$L/qload"
inst
check "no qload: FAILED, Passport Linux not installed" grep -q 'FAILED: Passport Linux is not installed' "$S/out"
check "no qload: nothing staged" test ! -e "$L/android"

# 4. a launch running
new_root running
touch "$S/launch"
inst
check "launch running: FAILED" grep -q 'FAILED: a launch is running' "$S/out"
check "launch running: nothing staged" test ! -e "$L/android"

# 5. no card
new_root nocard
rm -rf "$CARD"
inst
check "no card: FAILED" grep -q 'FAILED: no memory card' "$S/out"
check "no card: nothing staged" test ! -e "$L/android"

echo "$total checks: $((total - fails)) passed, $fails failed ($SH)"
[ "$fails" -eq 0 ]
