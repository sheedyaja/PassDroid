#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test for mk-android-kit.sh with stub builders in place of part 02's mk-android-initrd.sh and
# mk-dtb-android.sh: the stub initrd is a real xz-compressed newc cpio holding lib/modules/<release>, the stub dtb a
# real dtb (dtc) whose linux,initrd-end is computed from the file it is handed, as mk-dtb.sh does. The real upstream
# fwcpio.c and qload_layout.h are read (not changed). Needs dtc, xz, cpio. Prints PASS/FAIL per case; exits 1 on
# any FAIL.
# Usage: sh test-mk-android-kit.sh
here=$(cd "$(dirname "$0")" && pwd)
UPSTREAM=$(cd "$here/../../upstream/Blackberry-10-Linux-Passport" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/mk-android-kit-test.XXXXXX") || exit 1
trap '[ -n "${KEEP:-}" ] || rm -rf "$T"' EXIT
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
for t in dtc xz cpio; do command -v $t > /dev/null || { echo "SKIP: $t not installed"; exit 1; }; done

FW_SIZE=$(sed -n 's/^#define TOTAL \([0-9]*\)L.*/\1/p' "$UPSTREAM/launcher/fwcpio/fwcpio.c")
INITRD_FINAL=$(sed -n 's/^#define[[:space:]]\{1,\}INITRD_FINAL[[:space:]]\{1,\}\([^[:space:]]*\).*/\1/p' "$UPSTREAM/launcher/loader/qload_layout.h" | head -1)

# --- stub part 02 builders (BOOTGLUE) ---
G=$T/bootglue
mkdir -p "$G"
# mk-android-initrd.sh OUT: an xz cpio with lib/modules/$STUB_REL/ (STUB_REL default 7.3.8-passport); records PHONE_FW
cat > "$G/mk-android-initrd.sh" <<'EOF'
#!/bin/sh
set -e
w=$(mktemp -d); mkdir -p $w/lib/modules/${STUB_REL:-7.3.8-passport}/kernel; echo x > $w/lib/modules/${STUB_REL:-7.3.8-passport}/kernel/m.ko
echo init > $w/init
(cd $w && find . | cpio -o -H newc 2>/dev/null) | xz -9 --check=crc32 > "$1"
echo "${PHONE_FW:-unset}" > "$RECORD.phone_fw"
rm -rf $w
EOF
# mk-dtb-android.sh INITRD OUT: initrd-end = INITRD_FINAL + size(INITRD) (+ STUB_SKEW); bootargs from STUB_ARGS
cat > "$G/mk-dtb-android.sh" <<'EOF'
#!/bin/sh
set -e
end=$((INITRD_FINAL + $(wc -c < "$1") + ${STUB_SKEW:-0}))
echo "$BOOTARGS_EXTRA" > "$RECORD.extra"
printf '/dts-v1/;\n/ { chosen { bootargs = "%s"; linux,initrd-start = <%s>; linux,initrd-end = <0x%x>; }; };\n' \
	"${STUB_ARGS-androidboot.hardware=passport androidboot.passport.boot_budget=1200 maxcpus=4 kx.tzc=XXXX}" "$INITRD_FINAL" "$end" |
	$DTC -I dts -O dtb -o "$2" -
EOF
chmod 755 "$G"/*

mkdir -p "$T/modroot/lib/modules/7.3.8-passport" "$T/fw"
printf 'android-kernel' > "$T/zImage"
printf 'ramdisk' > "$T/ramdisk.img"
printf 'busybox' > "$T/busybox"

# run OUT: mk-android-kit.sh with the stubs; exit status visible
run() {
	BOOTGLUE=$G UPSTREAM=$UPSTREAM ZIMAGE=$T/zImage ANDROID_RAMDISK=$T/ramdisk.img BUSYBOX=$T/busybox \
	MODROOT=$T/modroot FIRMWARE=$T/fw KSRC=$T/ksrc DTC=dtc RECORD=$T/rec INITRD_FINAL=$INITRD_FINAL \
		sh "$here/mk-android-kit.sh" "$1" > "$T/out" 2>&1
}

# 1. a good run
check "good: run" run "$T/good"
K=$T/good/passport-android-kit
for f in zImage initrd.xz android.dtb android-go.sh linux-helper.sh android-install.sh KIT-SUMS.txt; do
	check "good: kit has $f" test -s "$K/$f"
done
for f in qload tzpatch hcalc tzpcap fwcpio linux-go.sh P Linux.bar; do
	check "good: kit has no $f (shared from Passport Linux, or per phone)" test ! -e "$K/$f"
done
check "good: no firmware in the kit" sh -c "! ls -R '$K' | grep -i -e brcm -e '\\.hcd' -e firmware"
check "good: the initrd was built without the phone's firmware (PHONE_FW=1)" test "$(cat "$T/rec.phone_fw")" = 1
check "good: zImage is the given kernel" cmp -s "$T/zImage" "$K/zImage"
check "good: scripts are this part's" sh -c "cmp -s '$here/android-go.sh' '$K/android-go.sh' && cmp -s '$here/linux-helper.sh' '$K/linux-helper.sh' && cmp -s '$here/android-install.sh' '$K/android-install.sh'"
check "good: KIT-SUMS.txt lists every kit file but itself and the installer" \
	test "$(cut -d' ' -f3 "$K/KIT-SUMS.txt" | sort | tr '\n' ' ')" = "android-go.sh android.dtb initrd.xz linux-helper.sh zImage "
check "good: KIT-SUMS.txt sums are right" sh -c "cd '$K' && while read -r s z n; do set -- \$(cksum \"\$n\"); [ \"\$1 \$2\" = \"\$s \$z\" ] || exit 1; done < KIT-SUMS.txt"
end=$(fdtget -t x "$K/android.dtb" /chosen linux,initrd-end 2>/dev/null || dtc -I dtb -O dts "$K/android.dtb" | sed -n 's/.*linux,initrd-end = <0x\(.*\)>;.*/\1/p')
check "good: initrd-end covers the firmware archive and the initrd" \
	test "$((0x${end#0x}))" -eq "$((INITRD_FINAL + FW_SIZE + $(wc -c < "$K/initrd.xz")))"
check "good: zip written" sh -c "python3 -m zipfile -l '$T/good/passport-android-kit.zip' | grep -q 'passport-android-kit/android.dtb'"
check "good: the installer passes its own kit check on the result" sh -c "cd '$K' && while read -r s z n; do set -- \$(cksum \"\$n\" 2>/dev/null); [ \"\$1 \$2\" = \"\$s \$z\" ] || exit 1; done < KIT-SUMS.txt"

# 2. a dtb built against the wrong length: refused, OUTDIR untouched
STUB_SKEW=4096; export STUB_SKEW
run "$T/skew"; rc=$?
unset STUB_SKEW
check "initrd-end off: fails" test "$rc" -ne 0
check "initrd-end off: says so" grep -q 'initrd end mismatch' "$T/out"
check "initrd-end off: no kit written" test ! -e "$T/skew/passport-android-kit"

# 3. kernel release mismatch
STUB_REL=7.3.9-other; export STUB_REL
run "$T/rel"; rc=$?
unset STUB_REL
check "release mismatch: fails" test "$rc" -ne 0
check "release mismatch: says so" grep -q 'kernel release mismatch' "$T/out"
check "release mismatch: no kit written" test ! -e "$T/rel/passport-android-kit"

# 4. not the Android dtb
STUB_ARGS="maxcpus=4 kx.tzc=XXXX"; export STUB_ARGS
run "$T/noandroid"; rc=$?
unset STUB_ARGS
check "no androidboot.hardware: fails" test "$rc" -ne 0
check "no androidboot.hardware: no kit written" test ! -e "$T/noandroid/passport-android-kit"

# 5. boot_budget=0 asked for: refused before anything is built
BOOTARGS_EXTRA="androidboot.passport.boot_budget=0"; export BOOTARGS_EXTRA
run "$T/budget0"; rc=$?
unset BOOTARGS_EXTRA
check "BOOTARGS_EXTRA boot_budget=0: fails" test "$rc" -ne 0
check "BOOTARGS_EXTRA boot_budget=0: says why" grep -q 'boot_budget=0' "$T/out"
check "BOOTARGS_EXTRA boot_budget=0: no kit written" test ! -e "$T/budget0/passport-android-kit"
# other extra arguments are passed through to the dtb builder
BOOTARGS_EXTRA="kx.test=1"; export BOOTARGS_EXTRA
run "$T/extra"; rc=$?
unset BOOTARGS_EXTRA
check "BOOTARGS_EXTRA kx.test=1: passed to mk-dtb-android.sh" sh -c "[ $rc -eq 0 ] && grep -qx 'kx.test=1' '$T/rec.extra'"

echo "$total checks: $((total - fails)) passed, $fails failed"
[ "$fails" -eq 0 ]
