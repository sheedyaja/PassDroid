#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# passport-boot.sh: Android-side boot glue for the BlackBerry Passport. Installed as /vendor/bin/passport-boot.sh
# and run by init.passport.boot.rc. Written for Android's mksh with toybox; also runs under any POSIX sh
# (test.sh runs it with dash and /bin/sh against a fake root).
#
#   alive-loop   keep the hand-off driver's deadman fed while Android is healthy (service passport-alive)
#   fat-mount    mount the card's FAT partition 1 at /mnt/vendor/passport-fat (logs readable from BB10)
#   mark NAME    append a boot milestone to the kernel log and to this boot's folder on the FAT partition
#   fw-import    fill the firmware tmpfs /mnt/vendor/passport-fw (firmware_class.path) from /vendor/firmware
#                and from the card's FAT partition (the files that come from the user's own BB10)
#
# Host test only: PB_ROOT prefixes every absolute path; PB_ITERS bounds alive-loop. init starts this with a
# clean environment, so on the phone neither is set.
R=${PB_ROOT:-}
P=$R/sys/module/passport_handoff/parameters
FAT=$R/mnt/vendor/passport-fat
# Card layout (part 03 owns it), the same as the initrd's init-wrapper: the card is mmcblk0 (dtb alias
# mmc0 = &sdhc_2, checked by the wrapper before Android started), partition 1 is BB10's FAT.
CARD=mmcblk0 P_FAT=1

kmsg() { echo "passport-boot: $*" >> $R/dev/kmsg 2>/dev/null; }
up() { cut -d. -f1 $R/proc/uptime; }
# This boot's log folder on the FAT partition, made by the initrd (android-logs/boot-N); empty if none.
boot_dir() { n=$(cat $FAT/android-logs/count 2>/dev/null); [ -n "$n" ] && [ -d $FAT/android-logs/boot-$n ] && echo $FAT/android-logs/boot-$n; }

# Deadman feeding. The initrd armed the driver's deadman (180 s by default) and pinged last just before the
# hand-over. Rules, every 15 s:
#   - sys.powerctl set (a reboot or power-off is under way): no ping. mb-end-android latches the deadman anyway.
#   - sys.boot_completed=1: ping. Before that, ping only until the boot budget runs out
#     (androidboot.passport.boot_budget seconds of uptime, default 1200; 0 = no budget, development only), so a
#     boot that never completes returns to BB10 by itself. If boot_completed is seen and later cleared, a fresh
#     budget starts from that moment.
#   - every ping first sets a property through init's property service (setprop), so a wedged init stops the
#     pings too. A wedged kernel stops the driver's own pets.
alive_loop() {
  iv=15
  budget=$(getprop ro.boot.passport.boot_budget)
  case "$budget" in ''|*[!0-9]*) budget=1200;; esac
  deadline=$budget completed=0 told= i=0
  kmsg "alive-loop: start at $(up) s, boot budget $budget s"
  while [ -z "$PB_ITERS" ] || [ $i -lt $PB_ITERS ]; do
    i=$((i + 1))
    now=$(up)
    ok=0
    if [ -n "$(getprop sys.powerctl)" ]; then
      [ "$told" = powerctl ] || { kmsg "alive-loop: shutdown under way, pings stop"; told=powerctl; }
    elif [ "$(getprop sys.boot_completed)" = 1 ]; then
      completed=1 ok=1 told=
    else
      if [ $completed = 1 ]; then
        completed=0 deadline=$((now + budget))
        kmsg "alive-loop: boot_completed cleared at $now s, new budget until $deadline s"
      fi
      if [ $budget -eq 0 ] || [ $now -lt $deadline ]; then
        ok=1
      elif [ "$told" != budget ]; then
        kmsg "alive-loop: boot not completed within $budget s, pings stop: deadman returns the phone to BB10"
        mark_line "boot budget exceeded at $now s, returning to BB10 by deadman"
        told=budget
      fi
    fi
    if [ $ok = 1 ] && setprop vendor.passport.alive $now; then
      echo 1 > $P/alive
    fi
    sleep $iv
  done
}

fat_mount() {
  # Same rule as the initrd: only ever the SD card, never the eMMC.
  [ "$(cat $R/sys/block/$CARD/device/type 2>/dev/null)" = SD ] || { kmsg "fat-mount: $CARD is not the SD card"; return 1; }
  # uid/gid root:system 0770 files 0660: readable by system services for bug reports, not by apps.
  mount -t vfat -o rw,nosuid,nodev,noexec,uid=0,gid=1000,fmask=0117,dmask=0007 $R/dev/block/${CARD}p$P_FAT $FAT ||
    { kmsg "fat-mount: FAT partition does not mount, no card log"; return 1; }
  [ -f $FAT/ANDROID-BOOT-LOG.txt ] || : > $FAT/ANDROID-BOOT-LOG.txt
  kmsg "fat-mount: mounted"
}

# One line into this boot's android.txt and the kernel log, synced, so a reset right after leaves it on the card.
mark_line() {
  kmsg "mark: $*"
  d=$(boot_dir) || return 0
  [ -n "$d" ] || return 0
  echo "$(up) $*" >> $d/android.txt && sync
}

fw_import() {
  dst=$R/mnt/vendor/passport-fw
  # Redistributable files shipped in the vendor image (Adreno microcode, wireless-regdb): part 04 installs them.
  [ -d $R/vendor/firmware ] && cp -R $R/vendor/firmware/. $dst/
  # The files that come from the user's own BB10 (Wi-Fi firmware and NVRAM, Bluetooth patch): never in any image.
  # The BB10-side installer (part 08) copies them to the FAT partition, folder passport-firmware.
  src=$FAT/passport-firmware
  n=0
  for f in brcm/brcmfmac4339-sdio.bin brcm/brcmfmac4339-sdio.txt brcm/BCM4335C0.hcd; do
    if [ -s $src/$f ]; then
      mkdir -p $dst/brcm && cp $src/$f $dst/$f && n=$((n + 1))
    fi
  done
  # hci_bcm asks for the chip-name file first and BCM.hcd second (upstream mk-initrd.sh).
  [ -s $dst/brcm/BCM4335C0.hcd ] && cp $dst/brcm/BCM4335C0.hcd $dst/brcm/BCM.hcd
  # Optional, not counted: the CLM (country and power table) that part 08 copies when CLM= is given.
  f=brcm/brcmfmac4339-sdio.clm_blob
  [ -s $src/$f ] && mkdir -p $dst/brcm && cp $src/$f $dst/$f && kmsg "fw-import: CLM from the card"
  kmsg "fw-import: $n of 3 phone firmware files from the card"
  setprop vendor.passport.fw.phone $n
}

case "$1" in
  alive-loop) alive_loop ;;
  fat-mount) fat_mount ;;
  mark) shift; mark_line "$*" ;;
  fw-import) fw_import ;;
  *) echo "usage: passport-boot.sh alive-loop|fat-mount|mark NAME|fw-import" >&2; exit 2 ;;
esac
