#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Derived from Passport Linux launcher/bb10-scripts/linux-go.sh (upstream commit 015cc4b4; the wait for the CPUs, the
# program copies, the repeats and the counter patch before every go are from v0.4.1, 3f5dde80), GPL-3.0-or-later.
#
# android-go.sh (runs ON BB10 as root): start Android with no laptop. The same launch as linux-go.sh (staged-file
# check, dry run, watchdog patch, USB stop, go), on the second staged set in /var/rootdata/linux/android (A below):
#   zImage, initrd.xz, android.dtb (template with the kx.tzc/kx.tzp placeholders), sums.txt.
# The tools and the watchdog value are shared with Debian and stay in /var/rootdata/linux (L below):
#   qload, tzpatch, hcalc, P (bide's process hash, root-only: the same every boot). They are read from there, never
#   copied out of L except as the one-boot trusted copies this script makes in A.
# Started by linux-helper.sh when the "Linux" app asks with the request word launch-android or install-android.
# The launch is over for the app when a status line carries the one failure marker "FAILED:"
# (see FAILED_MARK in launcher.c); fail() writes it, and a dry run stops with it.
# Test runs from ssh: sh /var/rootdata/linux/android-go.sh [--dry]   (--dry stops after the qload dry run)
#
# Changed from linux-go.sh, and why (parts/08-launcher/DESIGN.md has the whole list):
#   - Staged set in A, tools and P from L (one copy of each tool, one P).
#   - The recovery is always armed and never needs a button: this phone's power and volume keys are dead. QOPTS is
#     fixed here (never from the environment) and checked to hold --fail-reset and --deadman (qload's park deadman:
#     a stalled hand-off resets into BB10 by itself). The staged dtb must be the Android one (androidboot.hardware=
#     passport), whose initrd (part 02, init-wrapper) arms the hand-off driver's deadman in every boot; a dtb that
#     carries a flag able to switch that off is refused. No status line ever asks for a key press.
#   - The card must be in and hold Android (the installer's stamp android-installed on the FAT), unless this run
#     installs it (the consent marker android-install, written by linux-helper.sh).
#   - Heat gate at 45.0 C, not 40.0 C (owner's decision, 2026-12-15).
#   - Status texts say Android. A line about a refusal that is tried again never holds the word FAIL: the Mac's launch
#     script stops at it.
#
# Host test only: PASSPORT_TEST_ROOT prefixes every absolute path (test-android-go.sh). linux-helper.sh starts this
# with btool's environment, where it is not set, so the phone uses the real paths.
R=${PASSPORT_TEST_ROOT:-}
L=$R/var/rootdata/linux
A=$L/android
ST=$R/accounts/1000/shared/misc/passport-linux/status
CARD=$R/accounts/1000/removable/sdcard
DRY=$1	# saved before check_staged's set -- reuses $1
QOPTS="--fail-reset --safe-park --deadman --tight-park"	# qload options; see the check below
ARGS="$QOPTS zImage initrd.xz run.dtb"
say() { echo "$(date +%T) $*" >> $ST; echo "android-go: $*"; }
fail() { say "FAILED: $*"; exit 1; }
# Staged-file check: sums.txt holds the `cksum` lines of the staged files; any change fails the run.
check_staged() {
  [ -f sums.txt ] || fail "staged file changed: sums.txt"
  # Compare fields, not raw lines: cksum right-aligns the sum (leading spaces) and read strips them.
  while read -r sum size name; do
    set -- $(cksum "$name" 2>/dev/null)
    [ "$1 $2" = "$sum $size" ] || fail "staged file changed: $name"
  done < sums.txt
}
# Battery Temperature, digits only, in 0.01 C; empty if the field is absent. Shell builtins only.
temp_units() {
  BM=$(cat $R/pps/system/BattMgr/status 2>/dev/null)
  case "$BM" in *'"Temperature":'*) ;; *) return;; esac
  T=${BM#*'"Temperature":'}
  T=${T%%[!0-9]*}
  echo "$T"
}
# Heat gate: wait while at or above 45.0 C (4500), up to 30 re-reads a minute apart, then fail.
heat_gate() {
  n=0
  while :; do
    T=$(temp_units); T=${T:-9999}
    [ "$T" -lt 4500 ] && return 0
    [ $n -ge 30 ] && fail "too warm"
    whole=$((T / 100)); tenth=$(((T / 10) % 10))
    say "Phone too warm ($whole.$tenth C), waiting"
    sleep 60; n=$((n + 1))
  done
}
# Wait until BB10 has CPUs 1-3 on, at most $1 seconds. The park needs all four. BB10 switches CPUs 1 and 2 off while the
# chip is hot (cpu_controller in its windermerena_control.spf), so nothing here may make load: busy loops heat the chip
# by 30 C in 20 s and bring the refusal about. A program put on a CPU that is off waits until the CPU is on again.
cpus_on() {
  rm -f cpu[123].on
  for c in 1 2 3; do ( on -C $c cat /dev/null > /dev/null 2>&1 && : > cpu$c.on ) & done
  n=0
  while [ $n -lt $1 ]; do
    sleep 1; n=$((n + 1))
    [ -f cpu1.on ] && [ -f cpu2.on ] && [ -f cpu3.on ] && return 0
    [ $n = 3 ] && say "Phone too warm to start Android yet, waiting for it to cool down"
  done
  return 1
}
# fresh PREFIX PROGRAM: a new trusted copy (in A) of a tool in L, named PREFIX and the time; prints the name. A path can
# stay exec-EPERM after an abnormal reset even when trusted; a copy under a new name runs.
# Never delete such a copy here. BB10 gives the inode number of a deleted file to the next new file, but can keep the
# pages of the program that ran under that number, until it is restarted: the new program then gets the old one's pages
# and crashes (exit 139, "Memory fault"), every time. The helper deletes the copies after a start of BB10 (sweep_copies).
fresh() {
  f=$1$(date +%H%M%S)
  while [ -e $f ]; do f=${f}0; done
  cp $L/$2 $f && chmod 755 $f || return 1
  $R/proc/boot/pathtrust !$A/$f > /dev/null 2>&1
  echo $f
}
# The first line of the loader's output ($1) that says why it stopped. BB10 has no head: read takes the line.
why() { grep -e FAIL -e rc "$1" | { IFS= read -r l; echo "$l"; }; }
# The same without the loader's own "FAIL: ", for a refusal that is tried again.
refusal() { w=$(why "$1"); echo "${w#*FAIL: }"; }
# The loader's check run, which touches nothing: up to 5 tries, each with a new copy (a false "content mismatch" came in
# 2 of 12 runs while other programs were busy, in 0 of 60 without). Sets Q (the copy that passed) and rc.
dry_run() {
  for t in 1 2 3 4 5; do
    Q=$(fresh q qload) || fail "copy loader"
    ./$Q --dry-run $ARGS > dry.txt 2>&1; rc=$?
    [ $rc = 0 ] && return 0
    say "loader check, try $t: rc=$rc $(refusal dry.txt)"
    sleep 3	# also gives the next copy a new name
  done
  return 1
}
# The chip's temperature in 0.1 C, for the log.
chip() { dd if=$R/dev/thermal/tsens5 bs=64 count=1 2>/dev/null; }
# May a refused go be repeated? $1 = the loader's output. Only the two refusals that come before anything is parked and
# leave BB10 as it was: the uncached re-read differed ("content mismatch"), or BB10 had a CPU switched off ("workers
# not ready").
may_repeat() { grep -q -e 'content mismatch' -e 'workers not ready' "$1"; }
# Put the counter of bide's watchdog kicks and the key into run.dtb. bide adds one every 8 minutes and Android counts on
# from this number. With an old number TrustZone refuses the first kick and resets the phone minutes later. So this
# runs right before every go, after all waiting. $Z is the copy of tzpatch that runs; sets rc.
# tzpatch.c header: exit 0 ok, 2 kick in flight and 3 counter moved (again after 3 s); 139 = misread program (see fresh).
patch_dtb() {
  for k in 1 2 3 4 5; do
    ./$Z $PID $B $L/P android.dtb run.dtb > /dev/null; rc=$?
    case $rc in
    0) sync; return 0;;
    2|3) sleep 3;;
    139) say "watchdog tool misread, try $k"; sleep 3; Z=$(fresh z tzpatch);;
    *) return 1;;
    esac
  done
  return 1
}
# Wake the screen if BB10 blanked it: a software event written to BB10's button service (PPS), not a key the user presses.
wake_screen() {
  case "$(cat $R/pps/services/backlight/display0/state)" in *CurrentBrightness:n:0.000*)
    echo bid_power::b_down >> $R/pps/system/buttons/status; sleep 1; echo bid_power::b_up >> $R/pps/system/buttons/status; sleep 2;; esac
}
# The go, up to 5 tries. A go that works never comes back; go.txt says why Android did not start.
start_android() {
  for t in 1 2 3 4 5; do
    cpus_on 60 || say "a CPU stayed off for 60 s"
    wake_screen
    patch_dtb || fail "watchdog patch rc=$rc"
    say "Starting Android (about 2 minutes), try $t, chip $(chip)"
    ./$Q --go $ARGS > go.txt 2>&1
    may_repeat go.txt || break
    say "start refused, try $t: $(refusal go.txt), chip $(chip)"; sleep 4
  done
  grep -q 'workers not ready' go.txt && fail "too warm to start Android, let the phone cool down: $(why go.txt)"
  fail "loader returned: $(why go.txt)"
}
# Recovery check (Android only). qload's park deadman needs --fail-reset; both must be in the go. A future edit
# that drops either fails every launch here instead of booting without the self-reset.
QBAD=
case " $QOPTS " in *" --fail-reset "*) ;; *) QBAD=1;; esac
case " $QOPTS " in *" --deadman "*) ;; *) QBAD=1;; esac
# The staged dtb: Android's (its initrd arms the driver's deadman in every boot, init-wrapper; kx.deadman= outside
# 60..3600 is ignored there), and without androidboot.passport.boot_budget=0, the development setting that lets
# Android ping the deadman forever while its boot never completes (passport-boot.sh alive-loop): with no power key
# such a boot loop would last until the battery is empty. The boot arguments are one plain string in the binary dtb.
# BB10's grep finds nothing in a binary file and BB10 has no tr or strings (both found on the phone, 2026-12-11), so
# BB10's Python looks, from a file: its python3.2 refuses -c as root. Any error refuses the launch.
if [ -n "$R" ]; then PY=python3; else PY="PYTHONHOME=/base/usr python3.2"; fi
dtb_ok() {
  DC=$L/android/dtb-check.py
  cat > $DC <<'PYEOF' || { echo "cannot write dtb-check.py"; return 1; }
import re, sys
d = open(sys.argv[1], "rb").read()
if b"androidboot.hardware=passport" not in d:
    sys.exit(3)
if re.search(b"androidboot[.]passport[.]boot_budget=0*[^0-9]", d):
    sys.exit(4)
sys.stdout.write("dtb-ok")
PYEOF
  $R/proc/boot/pathtrust !$DC > /dev/null 2>&1
  DO=$(eval "$PY" '"$DC" "$1"' 2>/dev/null); DR=$?
  rm -f $DC
  [ $DR -eq 0 ] && [ "$DO" = dtb-ok ] && return 0
  if [ $DR -eq 4 ]; then echo "device tree has the development flag boot_budget=0"; else echo "not the Android device tree"; fi
  return 1
}
# The status dir is normally made by linux-helper.sh; an ssh run must make it too, because a failed redirect on
# the special builtin ':' exits the whole script.
mkdir -p ${ST%/*} && chmod 777 ${ST%/*}
: > $ST; chmod 666 $ST
[ -z "$QBAD" ] || fail "loader options lack the self-reset"
cd $A || fail "Android is not set up: no $A"
# A restage during a long heat wait cancels this run: the launcher, still waiting, would otherwise boot the
# newly staged files unverified; the staged set is therefore re-checked after the wait.
S0=$(cksum < sums.txt 2>/dev/null)
heat_gate
[ "$(cksum < sums.txt 2>/dev/null)" = "$S0" ] || fail "restaged during heat wait"
check_staged
M=$(dtb_ok android.dtb) || fail "$M"
# The card: without it the initrd can only return to BB10. android-installed is written by the card installer
# after a good install; android-install is the consent marker for this run's install.
[ -d $CARD ] || fail "no memory card"
[ -f $CARD/android-installed ] || [ -f $CARD/android-install ] ||
  fail "Android is not on this card: tap Install Android"
say "Preparing"
cp android.dtb run.dtb || fail "copy dtb"
dry_run || fail "loader dry run rc=$rc"
say "Loader ready"
[ "$DRY" = --dry ] && { say "FAILED: dry run only, stopped"; exit 0; }
# Pre-go settle: an earlier guess (~60%, never A/B-tested) was that freshly staged blobs need time before the go's
# uncached verify. Here the blobs were staged long before, and run.dtb is written after this point anyway. A failed
# verify stops before the hand-off. Default 0; SETTLE=45 restores the old wait.
SETTLE=${SETTLE:-0}
[ "$SETTLE" -gt 0 ] && { say "Settling $SETTLE s"; sleep $SETTLE; }
# bide's pid and load address -> the watch address of its counter word: base + 0x18e74 + 0x100
# (shell builtins only: awk/printf on BB10 unchecked)
# As functions: BB10's sh misparses a case pattern's ')' inside $( ).
bide_pid() { pidin -P bide-msm8x60 -F "%a" | while read x; do case "$x" in ""|*[!0-9]*) ;; *) echo $x; break;; esac; done; }
bide_base() { pidin -P bide-msm8x60 mem | while read a b rest; do [ "$a" = bide-msm8x60 ] && case "$b" in @*) echo ${b#@}; break;; esac; done; }
PID=$(bide_pid)
BASE=$(bide_base)
[ -n "$PID" ] && [ -n "$BASE" ] || fail "bide not found"
# No P yet (first launch): hcalc computes it from bide's live pages in about a second, and it is kept for later
# launches (in L, shared with Debian). If hcalc fails, bb10-scripts/get-p.sh is the manual path (it falls back to
# the ~20 min capture).
if [ ! -s $L/P ]; then
  say "Computing the watchdog key"
  H=h$(date +%H%M%S)
  cp $L/hcalc $H && chmod 755 $H && $R/proc/boot/pathtrust !$A/$H > /dev/null 2>&1
  ./$H $PID $L/P.new > /dev/null && chmod 600 $L/P.new && mv $L/P.new $L/P
  rm -f $L/P.new	# not $H: see fresh
  [ -s $L/P ] || fail "watchdog key: hcalc failed (run get-p.sh by hand)"
fi
B=$((0x$BASE + 0x18e74 + 0x100))	# decimal; tzpatch reads it with strtoull base 0
Z=$(fresh z tzpatch) || fail "copy tzpatch"
patch_dtb || fail "watchdog patch rc=$rc"	# here to find a fault before USB is stopped; start_android does it again
say "Watchdog handover ready"
# BB10's USB device controller keeps DMA-ing into its old buffers after the hand-off, over the kernel: stop it.
slay -f usbmgr > /dev/null 2>&1; slay -f io-usb-dcd > /dev/null 2>&1
# Count survivors (grep's own line excluded by the [u] trick); if any, slay once more.
sleep 1
n=$(pidin | grep -c -e '[u]sbmgr' -e '[i]o-usb-dcd')
say "usb-left: ${n:-0}"
[ "${n:-0}" -gt 0 ] && { slay -f usbmgr > /dev/null 2>&1; slay -f io-usb-dcd > /dev/null 2>&1; sleep 1; }
start_android
