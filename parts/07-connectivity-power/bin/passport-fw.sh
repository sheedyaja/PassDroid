#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# passport-fw.sh: the Wi-Fi and Bluetooth firmware that comes from the user's own BB10, after the ramdisk is gone.
# Installed as /vendor/bin/passport-fw.sh. Written for Android's mksh with toybox; also runs under any POSIX sh
# (tests/test.sh runs it with sh, dash, ksh and bash against fake trees).
#
# Where the files come from: upstream launcher/bb10-scripts/get-firmware.sh copies, on the phone under BB10,
#   /base/lib/firmware/bcm/firmware_bcm4339.bin                    -> passport-firmware/brcm/brcmfmac4339-sdio.bin
#   /base/lib/firmware/bcm/bcm_cfg_bcm4339_windermere3row_11.ini   -> passport-firmware/brcm/brcmfmac4339-sdio.txt
#   /base/lib/firmware/bluetooth/BCM_BCM4339_Windermere.hcd        -> passport-firmware/brcm/BCM4335C0.hcd
# and, optional (not in upstream's script; part 08 copies it):
#   /base/lib/firmware/bcm/bcm_blob_bcm4339_<variant>.bin           -> passport-firmware/brcm/brcmfmac4339-sdio.clm_blob
# into the card's FAT partition (BB10 path /accounts/1000/removable/sdcard/passport-firmware), and prints one
# "cksum" line per file. When the BB10 installer (part 08) saves those three lines as passport-firmware/CKSUMS,
# this script checks every file against them, so a file damaged or cut short on the FAT is never used.
#
#   import       fill the firmware tmpfs (firmware_class.path, /mnt/vendor/passport-fw, mounted by part 02's
#                init.passport.boot.rc at post-fs) from /vendor/firmware and the FAT partition. Run once by init.
#                Sets vendor.passport.fw.wifi, .nvram, .bt and .clm to ok | missing | bad (bad: a check failed).
#   check DIR    check a passport-firmware folder (DIR holds brcm/...) and print one line per file. Exit 0 only
#                if all three files pass. For the BB10 installer and for people; reads only.
#
# The files are BlackBerry's and Broadcom's: never in an image, never in the repository (AGENTS.md rule 5).
# Host test only: P7_ROOT prefixes every absolute path. init starts this with a clean environment.
R=${P7_ROOT:-}
FAT=$R/mnt/vendor/passport-fat
DST=$R/mnt/vendor/passport-fw

kmsg() { echo "passport-fw: $*" >> $R/dev/kmsg 2>/dev/null; }
size() { wc -c < "$1" 2>/dev/null | tr -d ' '; }
# One cksum line as "CRC SIZE": tabs, repeated blanks and a CR (a file edited on Windows) do not matter.
norm() { tr -d '\r' | tr '\t' ' ' | tr -s ' ' | sed 's/^ //;s/ $//'; }

# check_one NAME FILE [CKSUMS]: prints ok | missing | bad:<reason>. Sizes are loose bounds that any real file of
# that kind meets (a BCM4339 firmware is hundreds of KiB, an NVRAM text a few KiB, a patch tens of KiB; the exact
# sizes of the 10.3.3.3216 Passport files are not recorded here). Their job is to catch an empty, truncated or
# swapped file, not to identify one.
check_one() {
  n=$1 f=$2 sums=$3
  [ -e "$f" ] || { echo missing; return; }
  [ -f "$f" ] || { echo bad:not-a-file; return; }
  s=$(size "$f"); [ -n "$s" ] || { echo bad:unreadable; return; }
  case $n in
    brcmfmac4339-sdio.bin) lo=131072 hi=2097152 ;;
    brcmfmac4339-sdio.txt) lo=256 hi=65536 ;;
    BCM4335C0.hcd) lo=4096 hi=262144 ;;
    brcmfmac4339-sdio.clm_blob) lo=512 hi=262144 ;;
  esac
  [ "$s" -ge $lo ] && [ "$s" -le $hi ] || { echo "bad:size-$s"; return; }
  case $n in
    *.txt)
      # brcmfmac parses NVRAM as text "key=value" lines (brcmfmac firmware.c brcmf_nvram_handle_*). A binary file
      # here would be the firmware or patch under the wrong name.
      [ "$(LC_ALL=C tr -d '\t\n\r -~' < "$f" | wc -c | tr -d ' ')" = 0 ] || { echo bad:not-text; return; }
      grep -q '^[A-Za-z_][A-Za-z0-9_]*=' "$f" || { echo bad:no-key-value-lines; return; }
      ;;
    *)
      # The firmware and the patch are binary; a text file of that size is a mix-up.
      [ "$(head -c 4096 "$f" | LC_ALL=C tr -d '\t\n\r -~' | wc -c | tr -d ' ')" != 0 ] || { echo bad:text; return; }
      ;;
  esac
  if [ -n "$sums" ] && [ -f "$sums" ]; then
    want=$(norm < "$sums" | grep " brcm/$n\$" | head -n 1 | sed 's/ brcm\/.*//')
    if [ -n "$want" ]; then
      got=$(cksum < "$f" | norm)
      [ "$got" = "$want" ] || { echo bad:cksum; return; }
    fi
  fi
  echo ok
}

FILES="brcmfmac4339-sdio.bin:wifi brcmfmac4339-sdio.txt:nvram BCM4335C0.hcd:bt"

check_dir() {
  d=$1 all=0
  [ -d "$d/brcm" ] || { echo "no $d/brcm"; return 1; }
  [ -f "$d/CKSUMS" ] || echo "note: no $d/CKSUMS, sizes and kinds checked only"
  for e in $FILES; do
    n=${e%%:*}
    r=$(check_one $n "$d/brcm/$n" "$d/CKSUMS")
    echo "$r brcm/$n"
    [ "$r" = ok ] || all=1
  done
  return $all
}

import() {
  [ -d "$DST" ] || { kmsg "import: no $DST (part 02 mounts it at post-fs)"; return 1; }
  # Redistributable files the vendor image carries (Adreno 330 microcode, wireless-regdb): part 04 installs them.
  [ -d $R/vendor/firmware ] && cp -R $R/vendor/firmware/. "$DST"/
  src=$FAT/passport-firmware
  okn=0
  for e in $FILES; do
    n=${e%%:*} slot=${e#*:}
    r=$(check_one $n "$src/brcm/$n" "$src/CKSUMS")
    case $r in
      ok) mkdir -p "$DST/brcm" && cp "$src/brcm/$n" "$DST/brcm/$n.tmp" && mv "$DST/brcm/$n.tmp" "$DST/brcm/$n" &&
            okn=$((okn + 1)) || r=bad:copy ;;
    esac
    # A file that fails a check is never placed: the kernel then fails the request and the driver says so, which
    # is better than a half-written firmware download into the chip.
    [ "$r" = ok ] || rm -f "$DST/brcm/$n"
    setprop vendor.passport.fw.$slot "${r%%:*}"
    kmsg "import: $slot ${r}"
  done
  # btbcm asks for brcm/<chip name>.hcd and then brcm/BCM.hcd (upstream mk-initrd.sh and fwcpio.c install both).
  [ -f "$DST/brcm/BCM4335C0.hcd" ] && cp "$DST/brcm/BCM4335C0.hcd" "$DST/brcm/BCM.hcd"
  kmsg "import: $okn of 3 phone firmware files placed"
  # Optional: BB10's per-variant bcm_blob_bcm4339_<variant>.bin, saved as brcm/brcmfmac4339-sdio.clm_blob. It is the
  # country and power table (inference, WIFI-2026-12-12.md). brcmfmac loads it only if it exists, so a missing one
  # is not an error and is not counted above.
  n=brcmfmac4339-sdio.clm_blob
  r=$(check_one $n "$src/brcm/$n" "$src/CKSUMS")
  case $r in
    ok) mkdir -p "$DST/brcm" && cp "$src/brcm/$n" "$DST/brcm/$n.tmp" && mv "$DST/brcm/$n.tmp" "$DST/brcm/$n" ||
          r=bad:copy ;;
  esac
  [ "$r" = ok ] || rm -f "$DST/brcm/$n"
  setprop vendor.passport.fw.clm "${r%%:*}"
  kmsg "import: clm ${r}"
  return 0
}

case "${1:-}" in
  import) import ;;
  check) [ -n "${2:-}" ] || { echo "usage: passport-fw.sh check DIR" >&2; exit 2; }; check_dir "$2" ;;
  *) echo "usage: passport-fw.sh import | check DIR" >&2; exit 2 ;;
esac
