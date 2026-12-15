#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host tests for part 02 (boot glue). No root, no phone, no busybox needed; nothing outside a temporary folder is
# written. In the style of upstream launcher/initrd/install-card-test.sh: fake commands on PATH and a fake root.
#
# init-wrapper runs with PW_ROOT=<fake root> (it honours PW_ROOT only when it is not PID 1), under every POSIX
# shell given in SHELLS (default: /bin/sh, and dash if installed). Fake commands stand in for mount, umount,
# modprobe, sleep (advances a fake /proc/uptime and records the hand-off driver's parameters at each call), sync,
# dmesg, /sbin/mb-end and /android-init. mb-end-android and passport-boot.sh run the same way (MB_ROOT, PB_ROOT).
# mk-android-initrd.sh runs with a made-up Android ramdisk and stand-ins for busybox and depmod.
# mk-dtb-android.sh: its arguments are checked against upstream's template bootargs, and its /aliases addition
# is compiled with dtc (if installed) against a stand-in board file.
#
# Usage: sh test.sh            A passing run says nothing about the phone.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
UP="$HERE"/../../upstream/Blackberry-10-Linux-Passport
T=$(mktemp -d "${TMPDIR:-/tmp}/p02test.XXXXXX")
trap 'rm -rf "$T"' EXIT
PASS=0 FAIL=0
SHELLS=${SHELLS:-/bin/sh $(command -v dash || true)}

check() { l=$1; shift; if "$@" > /dev/null 2>&1; then echo "PASS  $l"; PASS=$((PASS + 1)); else echo "FAIL  $l"; FAIL=$((FAIL + 1)); fi; }
check_not() { l=$1; shift; if "$@" > /dev/null 2>&1; then echo "FAIL  $l"; FAIL=$((FAIL + 1)); else echo "PASS  $l"; PASS=$((PASS + 1)); fi; }

# --- fake commands --------------------------------------------------------------------------------------------
# All of them append to $TRACE. Parameters: FAKE_FAT_OK, FAIL_MODS, STALL_MODS, WLAN_AT, UMOUNT_FAIL.
FB=$T/fakebin
mkdir -p $FB
cat > $FB/mount <<'EOF'
#!/bin/sh
echo "mount $*" >> $TRACE
case "$*" in *vfat*) [ "${FAKE_FAT_OK:-1}" = 1 ] || exit 1;; esac
exit 0
EOF
cat > $FB/umount <<'EOF'
#!/bin/sh
echo "umount $*" >> $TRACE
for f in ${UMOUNT_FAIL:-}; do case "$*" in *"$f") exit 1;; esac; done
exit 0
EOF
cat > $FB/modprobe <<'EOF'
#!/bin/sh
P=$PW_ROOT/sys/module/passport_handoff/parameters
echo "modprobe $1 up=$(cut -d. -f1 $PW_ROOT/proc/uptime) deadman=$(cat $P/deadman)" >> $TRACE
for m in ${STALL_MODS:-}; do [ "$m" = "$1" ] && { echo "STALL $1" >> $TRACE; exec /bin/sleep 60; }; done
for m in ${FAIL_MODS:-}; do [ "$m" = "$1" ] && exit 1; done
exit 0
EOF
cat > $FB/sleep <<'EOF'
#!/bin/sh
# Advance the fake uptime, record what the hand-off driver would see, then clear alive so the next ping shows.
P=$PW_ROOT/sys/module/passport_handoff/parameters
u=$(cut -d. -f1 $PW_ROOT/proc/uptime); u=$((u + $1)); echo "$u.00 0.00" > $PW_ROOT/proc/uptime
echo "sleep $1 up=$u alive=$(cat $P/alive 2>/dev/null) deadman=$(cat $P/deadman) maxrun=$(cat $P/maxrun)" >> $TRACE
rm -f $P/alive
[ -n "${WLAN_AT:-}" ] && [ $u -ge $WLAN_AT ] && mkdir -p $PW_ROOT/sys/class/net/wlan0
# die() waits for the reset forever: end the run here.
[ "$1" = 600 ] && { echo "HALT" >> $TRACE; kill -9 $PPID; }
exit 0
EOF
printf '#!/bin/sh\nexit 0\n' > $FB/sync
printf '#!/bin/sh\ncat $PW_ROOT/dev/kmsg\n' > $FB/dmesg
chmod +x $FB/*

# --- fake root ---------------------------------------------------------------------------------------------------
# make_root [emmc0|sd-on-emmc-host|nocard] : the default is the SD card as mmcblk0 on f98a4900.mmc, p1-p5.
make_root() {
  R=$T/root; TRACE=$T/trace; rm -rf $R $TRACE; : > $TRACE
  # Some shells keep a "VAR=x function" assignment after the call: start each case from the defaults.
  FAKE_FAT_OK=1 FAIL_MODS= STALL_MODS= WLAN_AT=20 UMOUNT_FAIL=
  mkdir -p $R/bin $R/sbin $R/proc/sys/kernel $R/dev $R/tmp $R/system/etc $R/sys/block $R/sys/class/net \
    $R/sys/fs/pstore $R/proc/device-tree $R/sys/module/passport_handoff/parameters \
    $R/sys/bus/platform/drivers/passport-handoff
  cp $FB/* $R/bin/
  echo "3.10 1.00" > $R/proc/uptime
  echo "maxcpus=4 rdinit=/init kx.vadc=1 androidboot.hardware=passport ${CMDLINE:-}" > $R/proc/cmdline
  echo 600 > $R/sys/module/passport_handoff/parameters/deadman
  echo 0 > $R/sys/module/passport_handoff/parameters/maxrun
  : > $R/dev/kmsg
  echo "/dev/block/mmcblk0p2 /system ext4 ro wait,first_stage_mount" > $R/fstab.passport
  echo "previous boot console" > $R/sys/fs/pstore/console-ramoops-0
  # Android's first-stage init, renamed by mk-android-initrd.sh: record what it sees when exec'ed.
  printf '#!/bin/sh\nP=$PW_ROOT/sys/module/passport_handoff/parameters\necho "EXEC alive=$(cat $P/alive 2>/dev/null) deadman=$(cat $P/deadman)" >> $TRACE\n' > $R/android-init
  printf '#!/bin/sh\necho "MBEND $*" >> $TRACE\n' > $R/sbin/mb-end
  chmod +x $R/android-init $R/sbin/mb-end
  host=f98a4900.mmc type=SD
  case "${1:-}" in
    emmc0) host=f9824900.mmc type=MMC;;
    sd-on-emmc-host) host=f9824900.mmc;;
    nocard) return 0;;
  esac
  d=$R/sys/devices/platform/soc/$host/mmc_host/mmc0/mmc0:0001/block/mmcblk0
  mkdir -p $d/device $d/mmcblk0p1 $d/mmcblk0p2 $d/mmcblk0p3 $d/mmcblk0p4 $d/mmcblk0p5
  echo $type > $d/device/type
  ln -s ../devices/platform/soc/$host/mmc_host/mmc0/mmc0:0001/block/mmcblk0 $R/sys/block/mmcblk0
  CARDDIR=$d
}

# run_wrapper SHELL: run init-wrapper to completion (exec or HALT). Output to $T/out.
run_wrapper() {
  # The subshell keeps the shell's "Killed" notice (the fake sleep ends a halted run) out of the output.
  ( env -i PATH=/usr/bin:/bin PW_ROOT=$R TRACE=$TRACE FAKE_FAT_OK=${FAKE_FAT_OK:-1} FAIL_MODS="${FAIL_MODS:-}" \
    STALL_MODS="${STALL_MODS:-}" WLAN_AT=${WLAN_AT:-20} UMOUNT_FAIL="${UMOUNT_FAIL:-}" \
    $1 "$HERE"/init-wrapper > $T/out 2>&1; true ) 2>/dev/null
}

param() { cat $R/sys/module/passport_handoff/parameters/$1; }
traced() { grep -q "$1" $TRACE; }
kmsg_has() { grep -q "$1" $R/dev/kmsg; }
exec_ok() { traced '^EXEC' && ! traced '^MBEND'; }
ended_in_mbend() { traced '^MBEND' && ! traced '^EXEC'; }
never_disarmed() { ! grep -q 'deadman=0' $TRACE && [ "$(param deadman)" != 0 ]; }
# Line number of the first trace line matching $1.
ln_of() { grep -n "$1" $TRACE | head -1 | cut -d: -f1; }
before() { a=$(ln_of "$1"); b=$(ln_of "$2"); [ -n "$a" ] && [ -n "$b" ] && [ "$a" -lt "$b" ]; }
first_modprobe_is() { [ "$(grep '^modprobe' $TRACE | head -1 | cut -d' ' -f2)" = "$1" ]; }
up_of_modprobe() { grep "^modprobe $1 " $TRACE | sed 's/.*up=\([0-9]*\).*/\1/'; }
sd_after_15() { [ "$(up_of_modprobe sdhci-msm)" -ge 15 ]; }
wifi_5s_after_sd() { [ "$(up_of_modprobe brcmfmac)" -ge $(($(up_of_modprobe sdhci-msm) + 5)) ]; }
pings_in_wait() { [ "$(grep -c '^sleep 1 up=.* alive=1 ' $TRACE)" -ge 10 ]; }
every_sleep_pinged() { ! grep '^sleep' $TRACE | grep -q 'alive= '; }

for SH in $SHELLS; do
  echo "== init-wrapper under $SH"

  echo "-- normal path"
  CMDLINE= make_root; run_wrapper $SH
  check "normal: Android's init exec'ed, no mb-end" exec_ok
  check "normal: deadman armed at 180 s" [ "$(param deadman)" = 180 ]
  check "normal: deadman never written 0" never_disarmed
  check "normal: maxrun 0" [ "$(param maxrun)" = 0 ]
  check "normal: alive pinged during the 15 s wait" pings_in_wait
  check "normal: every sleep preceded by a ping" every_sleep_pinged
  check "normal: last ping after the last sleep, before exec" traced '^EXEC alive=1 deadman=180'
  check "normal: bb10_spf2 is the first module" first_modprobe_is bb10_spf2
  check "normal: sdhci-msm not before uptime 15" sd_after_15
  check "normal: brcmfmac at least 5 s after sdhci-msm" wifi_5s_after_sd
  check "normal: qcom-spmi-vadc loaded (kx.vadc=1)" traced '^modprobe qcom-spmi-vadc'
  check "normal: kernel modprobe path set" [ "$(cat $R/proc/sys/kernel/modprobe)" = /bin/modprobe ]
  check "normal: /tmp unmounted before exec" before "^umount $R/tmp" '^EXEC'
  check "normal: /dev unmounted before exec" before "^umount $R/dev" '^EXEC'
  check "normal: /proc unmounted before exec" before "^umount $R/proc" '^EXEC'
  check "normal: /sys unmounted last, after the last ping" before "^umount $R/proc" "^umount $R/sys\$"
  check "normal: FAT unmounted before exec" before "^umount $R/fat" '^EXEC'
  check "normal: hand-over line in the kernel log" kmsg_has 'hand-over to Android'
  check "normal: card line in the kernel log" kmsg_has 'card: mmcblk0 on f98a4900.mmc'
  check "normal: boot counter on FAT" [ "$(cat $R/fat/android-logs/count)" = 1 ]
  check "normal: previous boot's pstore copied to FAT" [ -s $R/fat/android-logs/boot-1/pstore-of-previous-boot/console-ramoops-0 ]
  check "normal: initrd log on FAT" grep -q 'hand-over' $R/fat/android-logs/boot-1/initrd.txt
  check "normal: wlan0 waited for" kmsg_has 'wifi: wlan0 after'

  echo "-- development boot kx.test=1"
  CMDLINE=kx.test=1 make_root; run_wrapper $SH
  check "kx.test=1: maxrun 2400" [ "$(param maxrun)" = 2400 ]
  check "kx.test=1: deadman still armed at 180" [ "$(param deadman)" = 180 ]
  check "kx.test=1: boots" exec_ok

  echo "-- kx.deadman"
  CMDLINE=kx.deadman=300 make_root; run_wrapper $SH
  check "kx.deadman=300 applied" [ "$(param deadman)" = 300 ]
  CMDLINE=kx.deadman=5 make_root; run_wrapper $SH
  check "kx.deadman=5 (below 60) ignored: 180" [ "$(param deadman)" = 180 ]
  CMDLINE=kx.deadman=0 make_root; run_wrapper $SH
  check "kx.deadman=0 cannot disarm: 180" [ "$(param deadman)" = 180 ]

  echo "-- no card"
  CMDLINE= make_root nocard; run_wrapper $SH
  check "no card: ends in mb-end, no exec" ended_in_mbend
  check "no card: reason in the kernel log" kmsg_has 'FAIL no mmcblk0'
  check "no card: deadman still armed" never_disarmed

  echo "-- eMMC as mmcblk0"
  make_root emmc0; run_wrapper $SH
  check "eMMC: ends in mb-end, no exec" ended_in_mbend
  check "eMMC: refused as not SD" kmsg_has 'FAIL mmcblk0 is not an SD card'
  check_not "eMMC: nothing mounted from it (no FAT log write)" traced 'vfat'

  echo "-- SD type but on the eMMC host"
  make_root sd-on-emmc-host; run_wrapper $SH
  check "eMMC host: ends in mb-end, no exec" ended_in_mbend
  check "eMMC host: refused" kmsg_has 'eMMC host f9824900'
  check_not "eMMC host: nothing mounted from it (no FAT log write)" traced 'vfat'

  echo "-- missing system partition"
  make_root; rm -r $CARDDIR/mmcblk0p2; run_wrapper $SH
  check "no system: ends in mb-end, no exec" ended_in_mbend
  check "no system: reason names the partition" kmsg_has 'no system partition mmcblk0p2'
  check "no system: reason on the card's FAT" grep -q 'FAIL Android is not installed' $R/fat/ANDROID-BOOT-LOG.txt
  check "no system: waited up to 10 s for partitions with pings" [ "$(grep -c '^sleep 1 up=.* alive=1 ' $TRACE)" -ge 20 ]
  check "no system: deadman still armed" never_disarmed

  echo "-- missing userdata (p5; p4 is the extended partition)"
  make_root; rm -r $CARDDIR/mmcblk0p5; run_wrapper $SH
  check "no userdata: ends in mb-end" ended_in_mbend
  check "no userdata: reason" kmsg_has 'no userdata partition mmcblk0p5'

  echo "-- FAT does not mount on a failure"
  make_root; rm -r $CARDDIR/mmcblk0p3; FAKE_FAT_OK=0 run_wrapper $SH
  check "no FAT: still ends in mb-end" ended_in_mbend

  echo "-- module load failures"
  make_root; FAIL_MODS=sdhci-msm run_wrapper $SH
  check "sdhci-msm fails: ends in mb-end" ended_in_mbend
  check "sdhci-msm fails: reason" kmsg_has 'FAIL modprobe sdhci-msm'
  check "sdhci-msm fails: deadman still armed" never_disarmed
  make_root; FAIL_MODS=brcmfmac run_wrapper $SH
  check "brcmfmac fails: ends in mb-end" ended_in_mbend
  make_root; FAIL_MODS=bb10_spf2 run_wrapper $SH
  check "bb10_spf2 fails: not fatal (dtb trips), boot goes on" exec_ok
  check "bb10_spf2 fails: logged" kmsg_has 'bb10_spf2 FAILED'

  echo "-- a stalled wrapper (sdhci-msm never returns)"
  make_root
  env -i PATH=/usr/bin:/bin PW_ROOT=$R TRACE=$TRACE STALL_MODS=sdhci-msm WLAN_AT=20 $SH "$HERE"/init-wrapper > $T/out 2>&1 &
  WP=$!
  n=0; while ! grep -q '^STALL' $TRACE && [ $n -lt 50 ]; do /bin/sleep 0.1; n=$((n + 1)); done
  check "stall: reached the stalled modprobe" traced '^STALL sdhci-msm'
  check "stall: deadman armed (180) while stalled" [ "$(param deadman)" = 180 ]
  check "stall: deadman never written 0" never_disarmed
  check "stall: no ping after the stall began" [ "$(sed -n '/^STALL/,$p' $TRACE | grep -c alive=1)" = 0 ]
  check_not "stall: no exec" traced '^EXEC'
  kill $WP 2>/dev/null; pkill -f "sleep 60" 2>/dev/null; wait $WP 2>/dev/null

  echo "-- no wlan0 ever"
  make_root; WLAN_AT=99999 run_wrapper $SH
  check "no wlan0: boot goes on after 30 s" exec_ok
  check "no wlan0: logged" kmsg_has 'wifi: no wlan0 after 30 s'

  echo "-- no /android-init in the initrd"
  make_root; rm $R/android-init; run_wrapper $SH
  check "no android-init: ends in mb-end" traced '^MBEND'

  echo "-- /tmp cannot be unmounted"
  make_root; UMOUNT_FAIL="$R/tmp" run_wrapper $SH
  check "/tmp busy: ends in mb-end, no exec" ended_in_mbend

  echo "-- not PID 1 and no PW_ROOT: refuses"
  env -i PATH=/usr/bin:/bin $SH "$HERE"/init-wrapper > $T/out 2>&1; rc=$?
  check "refuses without PW_ROOT" [ $rc -ne 0 ]
  check "refusal says why" grep -q 'PW_ROOT' $T/out
done

# --- mb-end-android ---------------------------------------------------------------------------------------------
echo "== mb-end-android"
M=$T/mb; rm -rf $M
mkdir -p $M/dev $M/proc $M/bin $M/sys/module/passport_handoff/parameters \
  $M/sys/bus/platform/drivers/passport-handoff/passport-handoff $M/mnt/vendor/passport-fat
echo "100.00 1.00" > $M/proc/uptime; : > $M/dev/kmsg; : > $M/mnt/vendor/passport-fat/ANDROID-BOOT-LOG.txt
echo 180 > $M/sys/module/passport_handoff/parameters/deadman
printf '#!/bin/sh\necho "sleep $*" >> %s/calls\n' $M > $M/bin/sleep
printf '#!/bin/sh\necho sync >> %s/calls\n' $M > $M/bin/sync
chmod +x $M/bin/*
env -i PATH=$M/bin:/usr/bin:/bin MB_ROOT=$M MB_HOLD=1 /bin/sh "$HERE"/mb-end-android "android reboot,userrequested" > $T/out 2>&1
check "mb-end-android: kernel log line" grep -q 'mb-end: android reboot,userrequested, unbinding' $M/dev/kmsg
check "mb-end-android: reason on the FAT log" grep -q 'mb-end: android reboot' $M/mnt/vendor/passport-fat/ANDROID-BOOT-LOG.txt
check "mb-end-android: emergency remount read-only asked" [ "$(cat $M/proc/sysrq-trigger)" = u ]
check "mb-end-android: deadman latched to 1" [ "$(cat $M/sys/module/passport_handoff/parameters/deadman)" = 1 ]
check "mb-end-android: driver unbound" [ "$(cat $M/sys/bus/platform/drivers/passport-handoff/unbind)" = passport-handoff ]
check "mb-end-android: sync before and after the remount" [ "$(grep -c sync $M/calls)" -ge 2 ]
check "mb-end-android: holds at the end" [ "$(tail -1 $M/calls)" = "sleep 1" ]

# --- passport-boot.sh alive-loop ----------------------------------------------------------------------------------
echo "== passport-boot.sh alive-loop"
# run_alive ITERS: fake getprop reads $B/props/NAME; setprop fails when $B/init-wedged exists; sleep advances
# uptime, runs $B/at-<uptime> if present, logs whether alive was written, and clears it.
run_alive() {
  env -i PATH=$B/bin:/usr/bin:/bin PB_ROOT=$B PB_ITERS=$1 /bin/sh "$HERE"/passport-boot.sh alive-loop > $T/out 2>&1
}
new_b() {
  B=$T/pb; rm -rf $B
  mkdir -p $B/bin $B/props $B/dev $B/proc $B/sys/module/passport_handoff/parameters
  echo "30.00 1.00" > $B/proc/uptime; : > $B/dev/kmsg; : > $B/log
  printf '#!/bin/sh\ncat %s/props/$1 2>/dev/null\n' $B > $B/bin/getprop
  printf '#!/bin/sh\n[ -e %s/init-wedged ] && exit 1\necho "$2" > %s/props/$1\n' $B $B > $B/bin/setprop
  cat > $B/bin/sleep <<EOF
#!/bin/sh
P=$B/sys/module/passport_handoff/parameters
u=\$(cut -d. -f1 $B/proc/uptime); u=\$((u + \$1)); echo "\$u.00 0.00" > $B/proc/uptime
[ -e $B/at-\$u ] && sh $B/at-\$u
if [ -e \$P/alive ]; then echo ping >> $B/log; else echo none >> $B/log; fi
rm -f \$P/alive
EOF
  chmod +x $B/bin/*
}
pings() { grep -c ping $B/log; }
nones() { grep -c none $B/log; }

new_b; echo 60 > $B/props/ro.boot.passport.boot_budget; echo "echo 1 > $B/props/sys.boot_completed" > $B/at-45
run_alive 10
check "alive: boot completes in budget: every round pinged" [ "$(pings)" = 10 ]

new_b; echo 60 > $B/props/ro.boot.passport.boot_budget
run_alive 10
check "alive: budget 60 s, no boot_completed: pings until 60 s only" [ "$(pings)" = 2 ]
check "alive: then stops for good" [ "$(nones)" = 8 ]
check "alive: says why in the kernel log" grep -q 'boot not completed within 60 s' $B/dev/kmsg

new_b; echo 0 > $B/props/ro.boot.passport.boot_budget
run_alive 10
check "alive: budget 0 (development): pings throughout" [ "$(pings)" = 10 ]

new_b; echo 1 > $B/props/sys.boot_completed; echo "echo reboot,userrequested > $B/props/sys.powerctl" > $B/at-60
run_alive 6
check "alive: sys.powerctl set: pings stop" [ "$(pings)" = 2 ]

new_b; echo 1 > $B/props/sys.boot_completed; echo "touch $B/init-wedged" > $B/at-60
run_alive 6
check "alive: init's property service wedged: pings stop" [ "$(pings)" = 2 ]

new_b; echo 30 > $B/props/ro.boot.passport.boot_budget; echo 1 > $B/props/sys.boot_completed
echo "rm $B/props/sys.boot_completed" > $B/at-60
run_alive 8
check "alive: boot_completed cleared: a fresh 30 s budget, then stop" [ "$(pings)" = 4 ]

new_b; run_alive 3
check "alive: no budget property: default 1200 s, pings" [ "$(pings)" = 3 ]

# --- mk-dtb-android.sh ------------------------------------------------------------------------------------------------
echo "== mk-dtb-android.sh"
ARGS=$(sh "$HERE"/mk-dtb-android.sh --print-args | head -1)
for a in androidboot.hardware=passport androidboot.init_fatal_panic=true firmware_class.path=/mnt/vendor/passport-fw \
         printk.devkmsg=on panic=0 androidboot.passport.boot_budget=1200; do
  check "dtb args: $a" sh -c "echo ' $ARGS ' | grep -q ' $a '"
done
check_not "dtb args: refuses a kx.tzp override" env BOOTARGS_EXTRA=kx.tzp=00 sh "$HERE"/mk-dtb-android.sh --print-args
check_not "dtb args: refuses a double quote" env BOOTARGS_EXTRA='a="b"' sh "$HERE"/mk-dtb-android.sh --print-args
# What mk-dtb.sh does to the template bootargs (its edits "boot flags", "extra boot flags", "thermal restart
# flag", "cpuidle flag", in that order), applied to the template line of the upstream board file.
TPL=$(sed -n 's/.*bootargs = "\([^"]*\)".*/\1/p' "$UP"/launcher/dts/qcom-msm8974pro-blackberry-passport.dts)
ESC=$(printf '%s' "$ARGS" | sed 's,/,\\/,g')
FINAL=$(printf 'bootargs = "%s";\n' "$TPL" | sed 's/bootargs = "/bootargs = "kx.user=1 kx.vadc=1 /' \
  | sed "s/bootargs = \"/bootargs = \"$ESC /" | sed 's/bootargs = "\([^"]*\)"/bootargs = "\1 hw_protection=reboot"/' \
  | sed 's/cpuidle\.off=1 \{0,1\}//' | sed -n 's/.*bootargs = "\([^"]*\)".*/\1/p')
tzc_of() { echo " $1 " | tr ' ' '\n' | grep '^kx.tz[cp]='; }
check "dtb args: firmware path survives mk-dtb.sh's sed" sh -c "echo '$FINAL' | grep -q 'firmware_class.path=/mnt/vendor/passport-fw '"
check "dtb args: kx.tzc/kx.tzp placeholders unchanged" [ "$(tzc_of "$FINAL")" = "$(tzc_of "$TPL")" ]
check "dtb args: rdinit=/init kept (the wrapper)" sh -c "echo '$FINAL' | grep -q 'rdinit=/init '"
# arch/arm/include/uapi/asm/setup.h: COMMAND_LINE_SIZE 1024 (including the terminating NUL).
check "dtb args: whole command line under 1024 bytes ($(printf '%s' "$FINAL" | wc -c | tr -d ' '))" \
  [ "$(printf '%s' "$FINAL" | wc -c)" -lt 1024 ]
if command -v dtc > /dev/null && command -v fdtget > /dev/null; then
  { echo '/dts-v1/;'
    echo '/ { soc { sdhc_1: mmc@f9824900 { status = "disabled"; }; sdhc_2: mmc@f98a4900 { }; sdhc_3: mmc@f9864900 { }; }; };'
    sh "$HERE"/mk-dtb-android.sh --print-args | sed 1d; } > $T/alias.dts
  dtc -q -I dts -O dtb -o $T/alias.dtb $T/alias.dts 2> $T/out
  check "dtb aliases: compile with dtc" [ -s $T/alias.dtb ]
  check "dtb aliases: mmc0 is the microSD host" [ "$(fdtget -t s $T/alias.dtb /aliases mmc0)" = /soc/mmc@f98a4900 ]
  check "dtb aliases: mmc1 is the Wi-Fi host" [ "$(fdtget -t s $T/alias.dtb /aliases mmc1)" = /soc/mmc@f9864900 ]
else
  echo "SKIP  dtb aliases: dtc/fdtget not installed"
fi

# --- mk-android-initrd.sh ------------------------------------------------------------------------------------------
echo "== mk-android-initrd.sh"
K=$T/kit; rm -rf $K; mkdir -p $K/bin $K/mod/lib/modules/7.3.8-passport/kernel $K/fw/brcm $K/fw/qcom
for f in brcm/brcmfmac4339-sdio.bin brcm/brcmfmac4339-sdio.txt brcm/BCM4335C0.hcd qcom/a330_pfp.fw qcom/a330_pm4.fw \
         regulatory.db regulatory.db.p7s; do echo "stand-in $f" > $K/fw/$f; done
echo "stand-in module" > $K/mod/lib/modules/7.3.8-passport/kernel/sdhci-msm.ko
echo "stand-in spf2" > $K/bb10_spf2.ko
printf '#!/bin/sh\n[ "$1" = --list ] && printf "%%s\\n" sh mount umount modprobe sed grep cut cat mkdir cp mv rm ls sleep sync dmesg readlink unshare\n' > $K/busybox
printf '#!/bin/sh\n: > "$2/lib/modules/$3/modules.dep"\n' > $K/bin/depmod
chmod +x $K/busybox $K/bin/depmod
# A made-up Android ramdisk: gzip newc with what first-stage init needs.
mk_ramdisk() { # $1 output, rest: options for the stand-in (nofstab, bin)
  python3 -I - "$@" <<'EOF'
import gzip, sys
out, opts = sys.argv[1], sys.argv[2:]
ents = [('init', 0o100750, b'\x7fELF first stage'), ('system', 0o40755, b''), ('system/etc', 0o40755, b'')]
for d in ('dev', 'proc', 'sys', 'mnt', 'debug_ramdisk', 'second_stage_resources', 'metadata'):
    ents.append((d, 0o40755, b''))
if 'nofstab' not in opts:
    ents.append(('fstab.passport', 0o100644, b'/dev/block/mmcblk0p2 /system ext4 ro wait,first_stage_mount\n'))
if 'bin' in opts:
    ents.append(('bin', 0o120777, b'/system/bin'))
b = b''
for i, (n, m, body) in enumerate(ents + [('TRAILER!!!', 0, b'')]):
    nb = n.encode() + b'\0'
    h = '070701' + ''.join('%08X' % v for v in (i + 1, m, 0, 0, 1, 0, len(body), 0, 0, 0, 0, len(nb), 0))
    b += h.encode() + nb; b += b'\0' * (-len(b) % 4); b += body; b += b'\0' * (-len(b) % 4)
open(out, 'wb').write(gzip.compress(b))
EOF
}
build() { # $1 ramdisk; output $K/initrd.xz
  rm -f $K/initrd.xz
  env PATH="$K/bin:$PATH" ANDROID_RAMDISK=$1 BUSYBOX=$K/busybox MODROOT=$K/mod FIRMWARE=$K/fw SPF2_KO=$K/bb10_spf2.ko \
    sh "$HERE"/mk-android-initrd.sh $K/initrd.xz > $T/out 2>&1
}
mk_ramdisk $K/ramdisk.img; build $K/ramdisk.img; rc=$?
check "initrd: builds" [ $rc -eq 0 ]
python3 -I "$HERE"/cpio-merge.py --list $K/initrd.xz > $K/list 2>&1
has() { grep -q " $1\$" $K/list; }
check "initrd: /init is there" has init
check "initrd: Android's first stage kept as /android-init" has android-init
check "initrd: /sbin/mb-end" has sbin/mb-end
check "initrd: /bin/busybox" has bin/busybox
check "initrd: bb10_spf2.ko added" has lib/modules/7.3.8-passport/extra/bb10_spf2.ko
check "initrd: modules.dep from depmod" has lib/modules/7.3.8-passport/modules.dep
check "initrd: Bluetooth patch also as BCM.hcd" has lib/firmware/brcm/BCM.hcd
check "initrd: Android's fstab.passport kept" has fstab.passport
check "initrd: xz with CRC32 check (kernel decoder)" sh -c "xz -lvv $K/initrd.xz | grep -q 'CRC32'"
python3 -I - $K/initrd.xz "$HERE"/init-wrapper > $T/cmp 2>&1 <<'EOF'
import lzma, sys
d = lzma.decompress(open(sys.argv[1], 'rb').read())
w = open(sys.argv[2], 'rb').read()
print('wrapper' if w in d else 'missing')
print('first-stage' if b'\x7fELF first stage' in d else 'missing')
EOF
check "initrd: /init holds init-wrapper's bytes" grep -qx wrapper $T/cmp
check "initrd: the original first stage is inside" grep -qx first-stage $T/cmp
mk_ramdisk $K/nofstab.img nofstab; build $K/nofstab.img
check_not "initrd: refuses a ramdisk without fstab.passport" [ -s $K/initrd.xz ]
mk_ramdisk $K/bin.img bin; build $K/bin.img
check_not "initrd: refuses to replace Android's /bin" [ -s $K/initrd.xz ]
check "initrd: says why" grep -q 'refusing to replace' $T/out
mk_ramdisk $K/ramdisk.img
touch $K/mod/lib/modules/7.3.8-passport/modules.load; build $K/ramdisk.img
check_not "initrd: refuses a modules.load (first stage would load modules itself)" [ -s $K/initrd.xz ]
rm -f $K/mod/lib/modules/7.3.8-passport/modules.load
PHONE_FW=1; export PHONE_FW; rm -f $K/fw/brcm/*; build $K/ramdisk.img; rc=$?; unset PHONE_FW
check "initrd: PHONE_FW=1 builds without the phone's own files" [ $rc -eq 0 ]

echo
echo "PASS $PASS   FAIL $FAIL"
[ "$FAIL" -eq 0 ]
