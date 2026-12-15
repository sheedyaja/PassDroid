#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# passport-bringup.sh: headless bring-up logs for the BlackBerry Passport (part 04). Installed as
# /vendor/bin/passport-bringup.sh and run by init.passport.rc.
#
#   logcat        logcat of all buffers into this boot's folder on the card's FAT partition, synced every 5 s
#   dmesg NAME    one snapshot of the kernel log into the same folder (dmesg-NAME.txt)
#   ime-default   Settings.Secure.SHOW_IME_WITH_HARD_KEYBOARD = 1 if it was never set (part 06 request)
#   no-freezer    turn off Android's freezing of cached apps (see init.passport.rc)
#   double-tap-sleep  LineageSettings.System.DOUBLE_TAP_SLEEP_GESTURE = 1, once per /data
#                 (persist.vendor.passport.dtsleep_done marks it done; a later change in Settings is kept)
#
# The folder is the one part 02's initrd made for this boot (android-logs/boot-N, N in android-logs/count) on the
# FAT partition that part 02's passport-boot.sh mounts at /mnt/vendor/passport-fat at post-fs. Nothing is
# written when the FAT is not mounted, when that folder is missing, or with androidboot.passport.fatlog=0.
# The logs can hold personal data (network names, app names); the FAT is readable from BB10 and from any
# computer. Only userdebug/eng builds exist for this device, and the switch above turns it off.
#
# Never touches the hand-off driver (part 02 owns it). Never waits for a key.
# Host test: PB_ROOT prefixes every absolute path; PB_ITERS bounds the sync loop. tools/check-tree.py selftest
# runs it on the host with fake getprop, logcat, dmesg, settings, sync and sleep.
R=${PB_ROOT:-}
FAT=$R/mnt/vendor/passport-fat

kmsg() { echo "passport-bringup: $*" >> $R/dev/kmsg 2>/dev/null; }
boot_dir() {
  n=$(cat $FAT/android-logs/count 2>/dev/null)
  [ -n "$n" ] && [ -d $FAT/android-logs/boot-$n ] && echo $FAT/android-logs/boot-$n
}
enabled() {
  [ "$(getprop ro.boot.passport.fatlog)" != 0 ] || { kmsg "FAT logs off (androidboot.passport.fatlog=0)"; return 1; }
  d=$(boot_dir)
  [ -n "$d" ] || { kmsg "no boot folder on the FAT partition, nothing written"; return 1; }
}

case "$1" in
  logcat)
    enabled || exit 0
    kmsg "logcat to $d/logcat.txt"
    # -r: rotate after 4096 KiB, -n: keep 3 old files. At most 16 MiB per boot; part 02 keeps five boot folders.
    logcat -b all -v threadtime -f $d/logcat.txt -r 4096 -n 3 &
    pid=$!
    i=0
    while kill -0 $pid 2>/dev/null; do
      sleep 5
      sync
      i=$((i + 1))
      # Once Android is up, full logs and a sync every 5 s only cost speed and heat: keep errors, let Linux write them.
      if [ "$(getprop sys.boot_completed)" = 1 ] && [ "$(getprop persist.vendor.passport.fulllog)" != 1 ]; then
        kill $pid; wait $pid 2>/dev/null
        kmsg "boot log closed, errors only from here"
        exec logcat -b main,system,crash -v threadtime -f $d/logcat-errors.txt -r 2048 -n 1 '*:E'
      fi
      [ -z "$PB_ITERS" ] || [ $i -lt $PB_ITERS ] || break
    done
    ;;
  dmesg)
    enabled || exit 0
    name=$(echo "$2" | tr -cd 'A-Za-z0-9_-')
    [ -n "$name" ] || name=snapshot
    dmesg > $d/dmesg-$name.txt 2>&1
    sync
    kmsg "kernel log saved as dmesg-$name.txt"
    ;;
  ime-default)
    # "settings get" prints "null" for a setting that was never written; anything else is someone's choice.
    if [ "$(settings get secure show_ime_with_hard_keyboard 2>/dev/null)" = null ]; then
      settings put secure show_ime_with_hard_keyboard 1 && kmsg "on-screen keyboard shown with the hardware keyboard"
    fi
    ;;
  no-freezer)
    settings put global cached_apps_freezer disabled && kmsg "cached app freezer off"
    ;;
  double-tap-sleep)
    # LineageSettingsProvider (authority lineagesettings, table system) has no "settings" verb; "content" reaches it.
    # Delete then insert, so the result is 1 whether or not the provider wrote its own default row at first start.
    [ "$(getprop persist.vendor.passport.dtsleep_done)" = 1 ] && exit 0
    U=content://lineagesettings/system
    content delete --uri $U --where "name='double_tap_sleep_gesture'" > /dev/null 2>&1
    if content insert --uri $U --bind name:s:double_tap_sleep_gesture --bind value:s:1 > /dev/null 2>&1; then
      setprop persist.vendor.passport.dtsleep_done 1
      kmsg "double-tap on the status bar to sleep: on"
    else
      kmsg "double-tap to sleep: lineagesettings not reachable, try again next boot"
    fi
    ;;
  *)
    echo "usage: passport-bringup.sh logcat|dmesg NAME|ime-default|no-freezer|double-tap-sleep" >&2
    exit 2
    ;;
esac
