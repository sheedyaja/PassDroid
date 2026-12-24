#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host test for the adapted linux-helper.sh: one request per run, against a fake BB10 root (PASSPORT_TEST_ROOT) with
# stand-ins for linux-go.sh and android-go.sh that only record that they ran. A fake sleep on PATH ends the
# helper's loop after the request was handled. Also checks that the Debian branches are upstream's, line for line.
# Prints PASS/FAIL per case; exits 1 on any FAIL.
# Usage: sh test-helper.sh [SHELL]
here=$(cd "$(dirname "$0")" && pwd)
SH=${1:-sh}
UP=$here/../../upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts
T=$(mktemp -d "${TMPDIR:-/tmp}/helper-test.XXXXXX") || exit 1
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

B=$T/bin
mkdir -p "$B"
# python3.2: the image fetchers' stand-in; writes what was asked, exits with $S/fetch-rc (default 0)
cat > "$B/python3.2" <<'EOF'
#!/bin/sh
echo "python3.2 $*" >> "$LOG"
exit $(cat "$S/fetch-rc" 2>/dev/null || echo 0)
EOF
chmod 755 "$B"/*

# new_root NAME: Passport Linux and Android installed, go scripts that record their run
new_root() {
	R=$T/$1
	S=$R/.state
	LOG=$S/log
	export S LOG
	L=$R/var/rootdata/linux
	CARD=$R/accounts/1000/removable/sdcard
	ST=$R/accounts/1000/shared/misc/passport-linux/status
	mkdir -p "$S" "$L/android" "$R/proc/boot" "$CARD" "$R/accounts/1000/shared/misc"
	: > "$LOG"
	{ echo '#!/bin/sh'; echo 'echo "pathtrust $*" >> "$LOG"'; } > "$R/proc/boot/pathtrust"
	chmod 755 "$R/proc/boot/pathtrust"
	for g in linux-go.sh android-go.sh; do
		{ echo "echo \"ran $g\" >> \"\$LOG\""; echo "echo \"\$(date +%T) FAILED: stand-in $g\" >> $ST"; } > "$L/$g"
	done
}
# req WORDS: a request file, then one helper run ("now": no boot wait)
req() {
	mkdir -p "${ST%/*}"
	echo "$*" > "${ST%/*}/request.pending"
	# the helper deletes a request left from before its start, so the request appears after its start: the fake
	# sleep moves it into place
	PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R $SH "$here/linux-helper.sh" now > "$S/out" 2>&1
}
# The fake sleep runs before the first loop turn: put the request in place there.
cat > "$B/sleep" <<'EOF'
#!/bin/sh
n=$(cat "$S/sleeps" 2>/dev/null || echo 0); n=$((n + 1)); echo $n > "$S/sleeps"
d=$(dirname "$LOG")/../accounts/1000/shared/misc/passport-linux
[ -f "$d/request.pending" ] && mv "$d/request.pending" "$d/request"
[ $n -lt 3 ]
EOF
chmod 755 "$B/sleep"

# 1. Debian launch: linux-go.sh runs, the Debian marker goes, the Android marker is not touched
new_root launch
touch "$CARD/passport-install" "$CARD/android-install"
req launch 1765000000
check "launch: linux-go.sh ran" grep -qx 'ran linux-go.sh' "$LOG"
check "launch: android-go.sh did not run" sh -c "! grep -q 'ran android-go.sh' '$LOG'"
check "launch: passport-install removed" test ! -e "$CARD/passport-install"
check "launch: android-install untouched" test -e "$CARD/android-install"
check "launch: log in go-last.log (upstream name)" test -f "$L/go-last.log"
check "launch: linux-go.sh trust-marked" grep -q "pathtrust !$L/linux-go.sh" "$LOG"
check "launch: request consumed" test ! -e "${ST%/*}/request"

# 2. Debian install with the image on the card: marker written, linux-go.sh
new_root install
touch "$CARD/passport-root.img.xz"
req install 1765000000
check "install: passport-install written" test -e "$CARD/passport-install"
check "install: linux-go.sh ran" grep -qx 'ran linux-go.sh' "$LOG"
check "install: no Android marker" test ! -e "$CARD/android-install"
new_root installnoimg
req install
check "install without image: FAILED line, nothing ran" sh -c "grep -q 'FAILED: no install image on the card' '$ST' && ! grep -q '^ran' '$LOG' && [ ! -e '$CARD/passport-install' ]"

# 3. Android launch: android-go.sh runs, the Android marker goes, Debian's is not touched
new_root alaunch
touch "$CARD/passport-install" "$CARD/android-install"
req launch-android 1765000000
check "launch-android: android-go.sh ran" grep -qx 'ran android-go.sh' "$LOG"
check "launch-android: linux-go.sh did not run" sh -c "! grep -q 'ran linux-go.sh' '$LOG'"
check "launch-android: android-install removed" test ! -e "$CARD/android-install"
check "launch-android: passport-install untouched" test -e "$CARD/passport-install"
check "launch-android: log in android-go-last.log" test -f "$L/android-go-last.log"
check "launch-android: android-go.sh trust-marked" grep -q "pathtrust !$L/android-go.sh" "$LOG"

# 4. Android install with the images on the card: the consent line, then android-go.sh
new_root ainstall
for f in android-system.img.xz android-vendor.img.xz; do touch "$CARD/$f" "$CARD/$f.sha256"; done
req install-android 1765000000
check "install-android: marker holds the consent line" test "$(cat "$CARD/android-install")" = "erase-card-and-install-android v1"
check "install-android: android-go.sh ran" grep -qx 'ran android-go.sh' "$LOG"
check "install-android: Debian marker not written" test ! -e "$CARD/passport-install"
# a missing companion, no fetcher: FAILED, no marker, nothing ran
new_root ainstallmiss
for f in android-system.img.xz android-vendor.img.xz; do touch "$CARD/$f" "$CARD/$f.sha256"; done
rm "$CARD/android-vendor.img.xz.sha256"
req install-android
check "install-android, a .sha256 missing: FAILED, no marker, nothing ran" sh -c "grep -q 'FAILED: copy the Android images to the card first' '$ST' && [ ! -e '$CARD/android-install' ] && ! grep -q '^ran' '$LOG'"
# images missing, fetcher and config present: the fetcher runs, then the marker and the launch
new_root afetch
touch "$L/android/android-fetch.py" "$L/android/images.conf"
req install-android
check "install-android, fetcher: python3.2 ran it with the config and the card" grep -qx "python3.2 $L/android/android-fetch.py $L/android/images.conf $CARD $ST" "$LOG"
check "install-android, fetcher: marker and launch" sh -c "[ -e '$CARD/android-install' ] && grep -q 'ran android-go.sh' '$LOG'"
new_root afetchfail
touch "$L/android/android-fetch.py" "$L/android/images.conf"
echo 1 > "$S/fetch-rc"
req install-android
check "install-android, fetch failed: no marker, nothing ran" sh -c "[ ! -e '$CARD/android-install' ] && ! grep -q '^ran' '$LOG'"

# 5. Android requests without Android set up: nothing changes
new_root nosetup
rm "$L/android-go.sh"
for f in android-system.img.xz android-vendor.img.xz; do touch "$CARD/$f" "$CARD/$f.sha256"; done
req install-android
check "not set up: FAILED line" grep -q 'FAILED: Android is not set up' "$ST"
check "not set up: no marker written" test ! -e "$CARD/android-install"
check "not set up: nothing ran" sh -c "! grep -q '^ran' '$LOG'"

# 6. the request is untrusted: only the first word counts, exactly
for w in "Launch-android" "launch-android;rm" "../android-go.sh" "launch-androidx" "android" "install-android-now"; do
	new_root "bad$(echo "$w" | tr -c 'a-zA-Z0-9\n' _)"
	for f in android-system.img.xz android-vendor.img.xz; do touch "$CARD/$f" "$CARD/$f.sha256"; done
	req "$w"
	check "request '$w': ignored, nothing ran, no marker" sh -c "grep -q 'FAILED: ignored an unknown request' '$ST' && ! grep -q '^ran' '$LOG' && [ ! -e '$CARD/android-install' ]"
done
new_root extra
req "launch-android" "install-android" "x"
check "extra words after launch-android: launch only, no install marker" sh -c "grep -q 'ran android-go.sh' '$LOG' && [ ! -e '$CARD/android-install' ]"

# 7. the Debian branches are upstream's: with the test prefix taken out, the launch) and install) branches, the
# leftover-request delete, the boot wait and the FAILED fallback are line for line the same
strip() { sed -e 's/\$R//g' -e 's/^R=.*//' "$1"; }
branch() { sed -n "/^  $2)\$/,/^    ;;\$/p" "$1"; }
strip "$here/linux-helper.sh" > "$T/ours"
cp "$UP/linux-helper.sh" "$T/up"
check "Debian launch) branch is upstream's" sh -c "[ -n \"\$(sed -n '/^  launch)\$/,/^    ;;\$/p' '$T/up')\" ] && [ \"\$(sed -n '/^  launch)\$/,/^    ;;\$/p' '$T/up')\" = \"\$(sed -n '/^  launch)\$/,/^    ;;\$/p' '$T/ours')\" ]"
check "Debian install) branch is upstream's" sh -c "[ -n \"\$(sed -n '/^  install)\$/,/^    ;;\$/p' '$T/up')\" ] && [ \"\$(sed -n '/^  install)\$/,/^    ;;\$/p' '$T/up')\" = \"\$(sed -n '/^  install)\$/,/^    ;;\$/p' '$T/ours')\" ]"
for line in 'rm -f $D/request' '[ "$1" = now ] || sleep 60' "  read -r word rest < \$D/request" \
	'    echo "$(date +%T) FAILED: Linux did not start" >> $D/status'; do
	check "upstream line kept: $line" sh -c 'grep -qxF -- "$1" "$2" && grep -qxF -- "$1" "$3"' sh "$line" "$T/up" "$T/ours"
done
# 8. old copies of the loader programs go once per start of BB10, and never when the setup starts the helper ("now")
boot() { mkdir -p "${ST%/*}"; PATH="$B:$PATH" PASSPORT_TEST_ROOT=$R $SH "$here/linux-helper.sh" > "$S/out" 2>&1; rm -f "$S/sleeps"; }
copies() { ls "$L" "$L/android" | grep -c '^[qzh][0-9][0-9][0-9][0-9][0-9][0-9]'; }
fill() { for d in "$L" "$L/android"; do touch "$d/q010203" "$d/z010203" "$d/h010203" "$d/q0102030"; done; }
new_root sweep
mkdir -p "$R/dev/shmem"
touch "$L/qload" "$L/hcalc" "$L/P" "$L/android/zImage" "$L/android/run.dtb"
fill; boot
check "start of BB10: old copies deleted in both folders" test "$(copies)" = 0
check "start of BB10: the kit's own files stay" test -e "$L/qload" -a -e "$L/hcalc" -a -e "$L/P" -a -e "$L/android/zImage" -a -e "$L/android/run.dtb"
fill; boot
check "a second helper start in the same BB10: copies stay" test "$(copies)" = 8
rm "$R/dev/shmem/passport-swept"; boot
check "after a restart of BB10: deleted again" test "$(copies)" = 0
new_root sweepnow
mkdir -p "$R/dev/shmem"
fill; req launch-android
check "started by the setup (now): copies stay" test "$(copies)" = 8
new_root noshmem
fill; boot
check "no /dev/shmem: the helper still gets ready" grep -q 'helper ready' "$ST"

(cd "$here/../.." && diff -u upstream/Blackberry-10-Linux-Passport/launcher/bb10-scripts/linux-helper.sh \
	parts/08-launcher/linux-helper.sh | sed 1,2d > "$T/d1"; sed 1,2d parts/08-launcher/linux-helper.patch > "$T/d2")
check "linux-helper.patch is the current diff" cmp -s "$T/d1" "$T/d2"

echo "$total checks: $((total - fails)) passed, $fails failed ($SH)"
[ "$fails" -eq 0 ]
