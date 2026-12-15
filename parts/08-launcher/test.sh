#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs every host test of part 08. The phone-side scripts are run under each shell in SHELLS (default: sh dash,
# where present). ksh93 (macOS /bin/ksh) is not used: its builtin sleep bypasses the fake sleep on PATH, so the heat
# gate really waits 30 minutes and the helper loop never ends; BB10's sh is a pdksh-family shell, not ksh93.
# Exits 1 if any test fails. Nothing here touches a phone or a device.
here=$(cd "$(dirname "$0")" && pwd)
SHELLS=${SHELLS:-"sh dash"}
bad=0
for s in $SHELLS; do
	command -v $s > /dev/null || { echo "== $s not installed, skipped"; continue; }
	for f in android-go.sh linux-helper.sh android-install.sh mk-android-kit.sh; do
		$s -n "$here/$f" || { echo "FAIL syntax $f ($s)"; bad=1; }
	done
	for t in test-android-go.sh test-helper.sh test-android-install.sh; do
		echo "== $t ($s)"
		sh "$here/$t" $s > "${TMPDIR:-/tmp}/p08-test.out" 2>&1 || { bad=1; grep '^FAIL' "${TMPDIR:-/tmp}/p08-test.out"; }
		tail -1 "${TMPDIR:-/tmp}/p08-test.out"
	done
done
echo "== test-mk-android-kit.sh"
sh "$here/test-mk-android-kit.sh" > "${TMPDIR:-/tmp}/p08-test.out" 2>&1 || { bad=1; grep '^FAIL' "${TMPDIR:-/tmp}/p08-test.out"; }
tail -1 "${TMPDIR:-/tmp}/p08-test.out"
rm -f "${TMPDIR:-/tmp}/p08-test.out"
[ $bad = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
exit $bad
