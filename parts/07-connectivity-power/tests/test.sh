#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Host tests for part 07 (connectivity and power). No root, no phone, no network, no real firmware, no real
# network name or passphrase; nothing outside a temporary folder is written. In the style of upstream
# launcher/initrd/install-card-test.sh and part 02's test.sh: fake commands on PATH and a fake root (P7_ROOT).
#
# Every script of bin/ runs under each shell in SHELLS (default: /bin/sh, dash, ksh, bash where installed).
# Stand-ins: getprop/setprop (a file), ip (records, keeps a list of rules), cmd (records; answers "wifi help" and
# "wifi status"), timeout, sleep (counts, can make wlan0 appear), chown, log, sha256sum, modprobe,
# /vendor/bin/hw/wpa_supplicant, /vendor/bin/busybox-passport (udhcpc that calls the script back with a lease),
# /vendor/bin/passport-boot.sh (part 02's "mark"). Firmware files are made-up bytes.
#
# Usage: sh tests/test.sh        A passing run says nothing about the phone.
set -u
SRC=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/p07test.XXXXXX")
trap 'rm -rf "$T"' EXIT
case $T in *[!A-Za-z0-9/._-]*) echo "temporary folder $T has unusual characters: set TMPDIR"; exit 1 ;; esac
# The part is copied first: its real path may contain spaces, and the scripts are run from the copy.
cp -R "$SRC" $T/part
HERE=$T/part
BIN=$HERE/bin
PASS=0 FAIL=0
if [ -z "${SHELLS:-}" ]; then
  SHELLS=/bin/sh
  # mksh is Android's shell; ksh93 is left out because its built-in sleep bypasses the stand-in on PATH.
  for s in dash bash mksh; do p=$(command -v $s) && SHELLS="$SHELLS $p"; done
fi

ok() { echo "PASS  $1"; PASS=$((PASS + 1)); }
bad() { echo "FAIL  $1"; FAIL=$((FAIL + 1)); }
check() { l=$1; shift; if "$@" > /dev/null 2>&1; then ok "$l"; else bad "$l"; fi; }
check_not() { l=$1; shift; if "$@" > /dev/null 2>&1; then bad "$l"; else ok "$l"; fi; }

# --- fake commands -------------------------------------------------------------------------------------------
FB=$T/fakebin
mkdir -p $FB
cat > $FB/getprop <<'EOF'
#!/bin/sh
[ -f "$PROPS" ] && sed -n "s/^$1=//p" "$PROPS" | tail -n 1
exit 0
EOF
cat > $FB/setprop <<'EOF'
#!/bin/sh
echo "$1=$2" >> "$PROPS"
EOF
cat > $FB/ip <<'EOF'
#!/bin/sh
echo "ip $*" >> "$TRACE"
if [ "$1 $2" = "rule add" ]; then echo "$4" >> "$RULES"; fi
if [ "$1 $2" = "rule del" ]; then
  grep -qx "$4" "$RULES" 2>/dev/null || exit 2
  awk -v p="$4" 'BEGIN{d=0} $0==p && !d {d=1; next} {print}' "$RULES" > "$RULES.t"; mv "$RULES.t" "$RULES"
fi
exit 0
EOF
cat > $FB/cmd <<'EOF'
#!/bin/sh
s=; for a in "$@"; do s="$s|$a"; done
echo "cmd$s" >> "$TRACE"
case "$1 $2" in
  "wifi help") echo "set-wifi-enabled enabled|disabled"; [ -n "${CMD_NO_ADD:-}" ] || echo "add-network <ssid> ..."; echo "connect-network <ssid> ..." ;;
  "wifi status") echo "Wifi is enabled"; [ -z "${CMD_CONNECTED:-}" ] || echo 'Wifi is connected to "X"' ;;
esac
[ "$1 $2" = "wifi ${CMD_FAIL:-none}" ] && exit 1
exit 0
EOF
cat > $FB/timeout <<'EOF'
#!/bin/sh
shift; exec "$@"
EOF
cat > $FB/sleep <<'EOF'
#!/bin/sh
n=$(cat "$T7/sleeps" 2>/dev/null || echo 0); n=$((n + 1)); echo $n > "$T7/sleeps"
[ -n "${WLAN_AFTER:-}" ] && [ $n -ge $WLAN_AFTER ] && mkdir -p "$P7_ROOT/sys/class/net/wlan0"
[ -n "${PSY_AFTER:-}" ] && [ $n -ge $PSY_AFTER ] && mkdir -p "$P7_ROOT/sys/class/power_supply/late"
exit 0
EOF
cat > $FB/chown <<'EOF'
#!/bin/sh
echo "chown $*" >> "$TRACE"
EOF
printf '#!/bin/sh\nexit 0\n' > $FB/log
printf '#!/bin/sh\nexit 0\n' > $FB/sync
cat > $FB/sha256sum <<'EOF'
#!/bin/sh
if command -v shasum > /dev/null; then exec shasum -a 256 "$@"; fi
exec /usr/bin/sha256sum "$@"
EOF
cat > $FB/modprobe <<'EOF'
#!/bin/sh
echo "modprobe $*" >> "$TRACE"
for m in ${FAIL_MODS:-}; do [ "$m" = "$1" ] && exit 1; done
case $1 in
  max17042_battery) mkdir -p "$P7_ROOT/sys/class/power_supply/max170xx_battery" ;;
  passport-usbin) mkdir -p "$P7_ROOT/sys/class/power_supply/passport-usbin" ;;
esac
exit 0
EOF
chmod +x $FB/*

# --- fake root -------------------------------------------------------------------------------------------------
# new_root: everything a test needs, empty. Sets R, PROPS, TRACE, RULES; exports them for the stand-ins.
new_root() {
  R=$T/root; rm -rf $R $T/props $T/trace $T/rules $T/sleeps $T/dhcp-done
  mkdir -p $R/dev $R/mnt/vendor/passport-fat $R/mnt/vendor/passport-fw $R/data/vendor/wifi/passport \
    $R/data/vendor/bluetooth $R/data/misc/adb $R/vendor/bin/hw $R/sys/class/net $R/sys/block/mmcblk0/device \
    $R/sys/class/power_supply $R/sys/class/rfkill
  : > $R/dev/kmsg; : > $T/props; : > $T/trace; : > $T/rules
  echo 1b534d3030303030100123456789abcd > $R/sys/block/mmcblk0/device/cid
  PROPS=$T/props TRACE=$T/trace RULES=$T/rules T7=$T P7_ROOT=$R
  WLAN_AFTER= PSY_AFTER= CMD_NO_ADD= CMD_FAIL= FAIL_MODS= WPA_HOLD= CMD_CONNECTED=
  export PROPS TRACE RULES T7 P7_ROOT WLAN_AFTER PSY_AFTER CMD_NO_ADD CMD_FAIL FAIL_MODS WPA_HOLD CMD_CONNECTED
  # part 02's mark, the supplicant, and busybox udhcpc stand-ins
  printf '#!/bin/sh\nshift; echo "$*" >> "$P7_ROOT/marks"\n' > $R/vendor/bin/passport-boot.sh
  # The supplicant stand-in returns at once, or (WPA_HOLD) after the udhcpc stand-in has finished, at most ~5 s.
  cat > $R/vendor/bin/hw/wpa_supplicant <<'EOF2'
#!/bin/sh
echo "wpa_supplicant $*" >> "$TRACE"
if [ -n "${WPA_HOLD:-}" ]; then n=0; while [ ! -e "$T7/dhcp-done" ] && [ $n -lt 50 ]; do /bin/sleep 0.1; n=$((n + 1)); done; fi
exit 0
EOF2
  cp $BIN/passport-net.sh $R/vendor/bin/passport-net.sh
  chmod +x $R/vendor/bin/passport-boot.sh $R/vendor/bin/hw/wpa_supplicant
  : > $R/marks
}
with_busybox() {
  cat > $R/vendor/bin/busybox-passport <<EOF
#!/bin/sh
echo "busybox \$*" >> "\$TRACE"
s=; while [ \$# -gt 0 ]; do [ "\$1" = -s ] && s=\$2; shift; done
ip=192.0.2.30 mask=24 subnet=255.255.255.0 router="192.0.2.1 192.0.2.2" $SH "\$s" bound
touch "\$T7/dhcp-done"
EOF
  chmod +x $R/vendor/bin/busybox-passport
}
prop() { sed -n "s/^$1=//p" $T/props | tail -n 1; }
P() { [ "$(prop $1)" = "$2" ]; }
has() { grep -qF -- "$2" "$1"; }
netfile() { mkdir -p $R/mnt/vendor/passport-fat/passport-network; cat > $R/mnt/vendor/passport-fat/passport-network/wifi.txt; }
NF() { echo $R/mnt/vendor/passport-fat/passport-network/wifi.txt; }
# Made-up bytes: N bytes of a repeating 0..255 pattern (binary), or text lines.
mkbin() { python3 -I -c "import sys; n=int(sys.argv[2]); open(sys.argv[1],'wb').write((bytes(range(256))*(n//256+1))[:n])" "$1" "$2"; }
mktext() { python3 -I -c "import sys; n=int(sys.argv[2]); l=b'boardtype=0x0000\nsromrev=11\n'; open(sys.argv[1],'wb').write((l*(n//len(l)+1))[:n])" "$1" "$2"; }
fwdir() {  # fwdir DIR: a passport-firmware folder that passes
  mkdir -p $1/brcm
  mkbin $1/brcm/brcmfmac4339-sdio.bin 400000
  mktext $1/brcm/brcmfmac4339-sdio.txt 2000
  mkbin $1/brcm/BCM4335C0.hcd 40000
}
cksums() {  # in get-firmware.sh's format: "$(cksum < f) brcm/f"
  for f in brcmfmac4339-sdio.bin brcmfmac4339-sdio.txt BCM4335C0.hcd; do echo "$(cksum < $1/brcm/$f) brcm/$f"; done > $1/CKSUMS
}

PATH=$FB:$PATH
export PATH

# The passphrases used here are made up for the test and are not anyone's.
PSK='made up #1 "quoted" pass'
for SH in $SHELLS; do
  S="[$(basename $SH)]"

  # ===== passport-fw.sh =====
  new_root
  D=$T/fw; rm -rf $D; fwdir $D
  out=$($SH $BIN/passport-fw.sh check $D); rc=$?
  check "$S fw check: three good files pass" [ $rc = 0 ]
  check "$S fw check: one ok line per file" [ "$(echo "$out" | grep -c '^ok brcm/')" = 3 ]
  check "$S fw check: notes the missing CKSUMS" sh -c "echo \"\$1\" | grep -q 'no .*CKSUMS'" x "$out"
  cksums $D
  check "$S fw check: CKSUMS in get-firmware.sh format match" $SH $BIN/passport-fw.sh check $D
  # tabs and CRLF in CKSUMS (an editor on another system) do not matter
  sed 's/ /	/; s/$/\r/' $D/CKSUMS > $D/C2 && mv $D/C2 $D/CKSUMS
  check "$S fw check: CKSUMS with tabs and CRLF still match" $SH $BIN/passport-fw.sh check $D
  cksums $D; mkbin $D/brcm/BCM4335C0.hcd 40001
  out=$($SH $BIN/passport-fw.sh check $D); rc=$?
  check "$S fw check: a file changed after CKSUMS is bad:cksum" sh -c "[ $rc = 1 ] && echo \"\$1\" | grep -q '^bad:cksum brcm/BCM4335C0.hcd'" x "$out"
  rm -f $D/CKSUMS; mkbin $D/brcm/BCM4335C0.hcd 40000
  rm $D/brcm/brcmfmac4339-sdio.txt
  out=$($SH $BIN/passport-fw.sh check $D)
  check "$S fw check: missing NVRAM reported" sh -c "echo \"\$1\" | grep -q '^missing brcm/brcmfmac4339-sdio.txt'" x "$out"
  check_not "$S fw check: missing file fails" $SH $BIN/passport-fw.sh check $D
  mkbin $D/brcm/brcmfmac4339-sdio.txt 2000
  out=$($SH $BIN/passport-fw.sh check $D)
  check "$S fw check: binary NVRAM is bad:not-text" sh -c "echo \"\$1\" | grep -q '^bad:not-text brcm/brcmfmac4339-sdio.txt'" x "$out"
  mktext $D/brcm/brcmfmac4339-sdio.txt 2000; mktext $D/brcm/brcmfmac4339-sdio.bin 400000
  out=$($SH $BIN/passport-fw.sh check $D)
  check "$S fw check: text firmware is bad:text" sh -c "echo \"\$1\" | grep -q '^bad:text brcm/brcmfmac4339-sdio.bin'" x "$out"
  mkbin $D/brcm/brcmfmac4339-sdio.bin 1000
  out=$($SH $BIN/passport-fw.sh check $D)
  check "$S fw check: truncated firmware is bad:size" sh -c "echo \"\$1\" | grep -q '^bad:size-1000 brcm/brcmfmac4339-sdio.bin'" x "$out"
  check_not "$S fw check: no folder fails" $SH $BIN/passport-fw.sh check $T/nowhere

  new_root
  fwdir $R/mnt/vendor/passport-fat/passport-firmware; cksums $R/mnt/vendor/passport-fat/passport-firmware
  mkdir -p $R/vendor/firmware/qcom; echo microcode > $R/vendor/firmware/qcom/a330_pm4.fw
  before=$(cd $R/mnt/vendor/passport-fat && find . -type f | sort | xargs cksum)
  $SH $BIN/passport-fw.sh import
  F=$R/mnt/vendor/passport-fw
  check "$S fw import: Wi-Fi firmware placed" cmp $F/brcm/brcmfmac4339-sdio.bin $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.bin
  check "$S fw import: NVRAM placed" cmp $F/brcm/brcmfmac4339-sdio.txt $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.txt
  check "$S fw import: patch placed under both names" sh -c "cmp $F/brcm/BCM4335C0.hcd $F/brcm/BCM.hcd"
  check "$S fw import: vendor firmware copied" [ -f $F/qcom/a330_pm4.fw ]
  check "$S fw import: properties ok" sh -c "grep -qx vendor.passport.fw.wifi=ok $T/props && grep -qx vendor.passport.fw.nvram=ok $T/props && grep -qx vendor.passport.fw.bt=ok $T/props"
  check "$S fw import: no temporary files left" [ -z "$(find $F -name '*.tmp')" ]
  check "$S fw import: no CLM on the card -> clm missing, not placed" sh -c "grep -qx vendor.passport.fw.clm=missing $T/props && [ ! -e $F/brcm/brcmfmac4339-sdio.clm_blob ]"
  check "$S fw import: FAT partition unchanged" [ "$before" = "$(cd $R/mnt/vendor/passport-fat && find . -type f | sort | xargs cksum)" ]
  # a bad file is not placed and a stale copy of it is removed
  mkbin $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.bin 500000
  : > $T/props
  $SH $BIN/passport-fw.sh import
  check "$S fw import: file failing its cksum is not placed" [ ! -e $F/brcm/brcmfmac4339-sdio.bin ]
  check "$S fw import: property says bad" P vendor.passport.fw.wifi bad
  check "$S fw import: others still ok" P vendor.passport.fw.bt ok
  # the optional CLM blob: placed when good, refused when too small, and never counted in the three
  mkbin $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.clm_blob 9000; : > $T/props
  $SH $BIN/passport-fw.sh import
  check "$S fw import: CLM placed" cmp $F/brcm/brcmfmac4339-sdio.clm_blob $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.clm_blob
  check "$S fw import: CLM property ok" P vendor.passport.fw.clm ok
  mkbin $R/mnt/vendor/passport-fat/passport-firmware/brcm/brcmfmac4339-sdio.clm_blob 100; : > $T/props
  $SH $BIN/passport-fw.sh import
  check "$S fw import: short CLM not placed" [ ! -e $F/brcm/brcmfmac4339-sdio.clm_blob ]
  check "$S fw import: short CLM property bad" P vendor.passport.fw.clm bad
  D2=$T/fw2; rm -rf $D2; fwdir $D2; mkbin $D2/brcm/brcmfmac4339-sdio.clm_blob 100
  check "$S fw check: CLM is not one of the three checked files" $SH $BIN/passport-fw.sh check $D2
  rm -rf $R/mnt/vendor/passport-fat/passport-firmware; : > $T/props
  $SH $BIN/passport-fw.sh import
  check "$S fw import: nothing on the card -> missing" P vendor.passport.fw.nvram missing
  rmdir $R/mnt/vendor/passport-fw 2>/dev/null || rm -rf $R/mnt/vendor/passport-fw
  check_not "$S fw import: no tmpfs mount point fails" $SH $BIN/passport-fw.sh import

  # ===== passport-net.sh: prepare =====
  new_root
  $SH $BIN/passport-net.sh prepare
  check "$S net prepare: no file -> state none" P vendor.passport.net.state none
  check "$S net prepare: no file -> no supplicant file" [ ! -e $R/data/vendor/wifi/passport/wpa.conf ]

  new_root
  printf 'ssid=Test Net 1\nsecurity=wpa2\npsk=%s\ncountry=CA\nip=dhcp\n' "$PSK" | netfile
  $SH $BIN/passport-net.sh prepare
  C=$R/data/vendor/wifi/passport/wpa.conf
  check "$S net prepare: wpa2 -> ready" P vendor.passport.net.state ready
  check "$S net prepare: handover default framework" P vendor.passport.net.handover framework
  check "$S net prepare: supplicant file is 0640 (wpa_supplicant runs as wifi)" sh -c "ls -l $C | grep -q '^-rw-r-----'"
  check "$S net prepare: ssid written as hex" has $C "ssid=54657374204e65742031"
  check "$S net prepare: passphrase kept byte for byte" grep -qxF "	psk=\"$PSK\"" $C
  check "$S net prepare: WPA-PSK" has $C "key_mgmt=WPA-PSK"
  check "$S net prepare: country" grep -qx 'country=CA' $C
  check_not "$S net prepare: passphrase not in kernel log, marks or properties" sh -c "cat $R/dev/kmsg $R/marks $T/props | grep -qF \"\$1\"" x "$PSK"
  check_not "$S net prepare: network name not logged" sh -c "cat $R/dev/kmsg $R/marks $T/props | grep -qF 'Test Net 1'"

  new_root
  printf 'ssid=Net\r\npsk=abcdefgh\r\n# comment\r\n\r\nhidden=yes\r\nsecurity = wpa3 \r\n' | netfile
  $SH $BIN/passport-net.sh prepare
  C=$R/data/vendor/wifi/passport/wpa.conf
  check "$S net prepare: CRLF file accepted" P vendor.passport.net.state ready
  check "$S net prepare: CR not kept in the passphrase" grep -qxF '	sae_password="abcdefgh"' $C
  check "$S net prepare: wpa3 -> SAE with PMF required" sh -c "grep -qx '	key_mgmt=SAE' $C && grep -qx '	ieee80211w=2' $C"
  check "$S net prepare: hidden -> scan_ssid=1" grep -qx '	scan_ssid=1' $C

  new_root
  printf 'ssid=Open\nsecurity=open\n' | netfile; $SH $BIN/passport-net.sh prepare
  check "$S net prepare: open -> key_mgmt=NONE" grep -qx '	key_mgmt=NONE' $R/data/vendor/wifi/passport/wpa.conf
  new_root
  printf 'ssid=Hex\npsk_hex=%s\n' 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff | netfile
  $SH $BIN/passport-net.sh prepare
  check "$S net prepare: psk_hex unquoted" grep -qx '	psk=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff' $R/data/vendor/wifi/passport/wpa.conf

  # Every refusal: state bad, no supplicant file, a reason in the boot log without the passphrase.
  i=0
  for f in 'ssid=A\npsk=abcdefgh\nssid=B' 'ssid=A\npsk=abcdefgh\nfoo=1' 'ssid=A\npsk=short' \
           "ssid=A\npsk=$(printf '%064d' 0)" 'ssid=A\npsk=abc\001defgh' 'ssid=A\nsecurity=wep\npsk=abcdefgh' \
           'ssid=A\nsecurity=open\npsk=abcdefgh' 'ssid=A\npsk=abcdefgh\nip=192.0.2.300/24' 'ssid=A\npsk=abcdefgh\nip=192.0.2.3' \
           'ssid=A\npsk=abcdefgh\ngateway=192.0.2.1' 'ssid=A\npsk=abcdefgh\nadb_port=80' 'ssid=A\npsk_hex=0011' \
           'ssid=A\nsecurity=wpa3\npsk_hex=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff' \
           'psk=abcdefgh' 'ssid=123456789012345678901234567890123\npsk=abcdefgh' 'ssid=A\npsk=abcdefgh\ncountry=ca' \
           'ssid=A\npsk=abcdefgh\nhandover=later' 'ssid=A\npsk=abcdefgh\nno equals sign' \
           'ssid=A\npsk=abcdefgh\npsk_hex=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff'; do
    i=$((i + 1))
    new_root; printf "$f\n" | netfile; $SH $BIN/passport-net.sh prepare
    if P vendor.passport.net.state bad && [ ! -e $R/data/vendor/wifi/passport/wpa.conf ] && grep -q refused $R/marks &&
       ! grep -q abcdefgh $R/marks $R/dev/kmsg; then ok "$S net prepare: bad file $i refused"; else bad "$S net prepare: bad file $i refused"; fi
  done

  new_root
  cp $HERE/wifi/wifi.txt.example $(NF) 2>/dev/null || { mkdir -p $(dirname $(NF)); cp $HERE/wifi/wifi.txt.example $(NF); }
  $SH $BIN/passport-net.sh prepare
  check "$S net prepare: the shipped example parses" P vendor.passport.net.state ready

  new_root
  printf 'ssid=A\npsk=abcdefgh\n' | netfile
  K=$(printf 'QUFB%.0s' 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20)
  printf '%s user@host\r\nnot a key line\n%s other@host\n' "$K" "${K}AA" > $R/mnt/vendor/passport-fat/passport-network/adb_keys
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh prepare
  A=$R/data/misc/adb/adb_keys
  check "$S net prepare: adb keys installed once each" [ "$(wc -l < $A | tr -d ' ')" = 2 ]
  check "$S net prepare: adb key line without CR" grep -qxF "$K user@host" $A
  check_not "$S net prepare: junk line not installed" grep -q 'not a key' $A
  check "$S net prepare: adb_keys 0640" sh -c "ls -l $A | grep -q '^-rw-r-----'"
  new_root
  printf 'ssid=A\npsk=abcdefgh\nadb=off\n' | netfile
  printf '%s user@host\n' "$K" > $R/mnt/vendor/passport-fat/passport-network/adb_keys
  $SH $BIN/passport-net.sh prepare
  check "$S net prepare: adb=off installs no key" [ ! -s $R/data/misc/adb/adb_keys ]

  # ===== passport-net.sh: nudge (the SIGHUP that makes Android's wpa_supplicant scan) =====
  new_root
  mkdir -p $R/sys/class/net/wlan0; echo 1 > $R/sys/class/net/wlan0/link_mode; echo dormant > $R/sys/class/net/wlan0/operstate
  rm -f $T/hup; sh -c "trap 'echo hup > $T/hup; exit 0' HUP; : > $T/ready; while :; do /bin/sleep 0.1; done" & np=$!
  while [ ! -e $T/ready ]; do :; done; rm -f $T/ready
  timeout 20 $SH $BIN/passport-net.sh nudge $np; wait $np 2>/dev/null
  check "$S net nudge: reload signal when not connected, ends with the process" grep -q hup $T/hup

  # ===== passport-net.sh: run =====
  new_root
  printf 'ssid=A\npsk=abcdefgh\nip=192.0.2.20/24\ngateway=192.0.2.1\n' | netfile
  $SH $BIN/passport-net.sh prepare; WLAN_AFTER=3; export WLAN_AFTER
  P7_NO_NUDGE=1; export P7_NO_NUDGE   # its sleeps would be counted too; tested on its own below
  $SH $BIN/passport-net.sh run
  check "$S net run: waits for wlan0" [ "$(cat $T/sleeps)" = 3 ]
  check "$S net run: link down before the address change" sh -c "grep -n 'ip link set wlan0' $T/trace | head -1 | grep -q 'down'"
  mac=$(sed -n 's/^ip link set wlan0 address //p' $T/trace)
  check "$S net run: stable MAC set" [ -n "$mac" ]
  b0=$(printf '%d' 0x$(echo "$mac" | cut -c1-2))
  check "$S net run: MAC locally administered, not group" [ $((b0 & 3)) = 2 ]
  check_not "$S net run: MAC not logged" grep -qF "$mac" $R/dev/kmsg $R/marks
  check "$S net run: supplicant on wlan0, nl80211, our file" has $T/trace "wpa_supplicant -i wlan0 -D nl80211 -c $R/data/vendor/wifi/passport/wpa.conf"
  check "$S net run: static address" has $T/trace "ip addr add 192.0.2.20/24 dev wlan0"
  check "$S net run: default route in main" has $T/trace "ip route replace default via 192.0.2.1 dev wlan0 table main"
  check "$S net run: rule from our address before netd's rules" has $T/trace "ip rule add pref 9000 from 192.0.2.20 lookup main"
  check "$S net run: adb port property" P service.adb.tcp.port 5555
  check "$S net run: adbd restarted" P ctl.restart adbd
  check "$S net run: rule removed when the supplicant ends" [ ! -s $T/rules ]
  mac1=$mac
  new_root; printf 'ssid=A\npsk=abcdefgh\nip=192.0.2.20/24\n' | netfile; mkdir -p $R/sys/class/net/wlan0
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check "$S net run: same card, same MAC" [ "$(sed -n 's/^ip link set wlan0 address //p' $T/trace)" = "$mac1" ]
  check_not "$S net run: no gateway, no default route" has $T/trace "route replace default"
  new_root; echo 1b534d30303030301001234567890000 > $R/sys/block/mmcblk0/device/cid
  printf 'ssid=A\npsk=abcdefgh\nip=192.0.2.20/24\n' | netfile; mkdir -p $R/sys/class/net/wlan0
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check "$S net run: other card, other MAC" [ "$(sed -n 's/^ip link set wlan0 address //p' $T/trace)" != "$mac1" ]
  new_root; printf 'ssid=A\npsk=abcdefgh\nip=192.0.2.20/24\nmac=keep\nadb=off\n' | netfile; mkdir -p $R/sys/class/net/wlan0
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check_not "$S net run: mac=keep sets no address" has $T/trace "ip link set wlan0 address"
  check "$S net run: adb=off leaves adbd alone" [ -z "$(prop ctl.restart)" ]
  new_root; printf 'ssid=A\npsk=abcdefgh\n' | netfile
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check "$S net run: no wlan0 -> reason in the boot log" grep -q 'no wlan0 after 30 s' $R/marks
  check_not "$S net run: no wlan0 -> no supplicant" has $T/trace wpa_supplicant
  new_root; printf 'ssid=A\npsk=abcdefgh\n' | netfile; mkdir -p $R/sys/class/net/wlan0
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check "$S net run: dhcp without busybox -> reason" grep -q 'needs /vendor/bin/busybox-passport' $R/marks
  new_root; with_busybox; WPA_HOLD=1; export WPA_HOLD; printf 'ssid=A\npsk=abcdefgh\n' | netfile; mkdir -p $R/sys/class/net/wlan0
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh run
  check "$S net run: udhcpc calls back this script" has $T/trace "-s $R/vendor/bin/passport-net.sh"
  check "$S net dhcp: lease address" has $T/trace "ip addr add 192.0.2.30/24 dev wlan0"
  check "$S net dhcp: first router is the default route" has $T/trace "ip route replace default via 192.0.2.1 dev wlan0 table main"
  check "$S net dhcp: rule for the lease" has $T/trace "ip rule add pref 9000 from 192.0.2.30 lookup main"
  new_root
  P7_ROOT=$R ip=192.0.2.40 mask= subnet=255.255.240.0 router= $SH $BIN/passport-net.sh bound
  check "$S net dhcp: prefix from subnet when mask is absent" has $T/trace "ip addr add 192.0.2.40/20 dev wlan0"
  $SH $BIN/passport-net.sh deconfig
  check "$S net dhcp: deconfig removes the rule" [ ! -s $T/rules ]

  # ===== passport-net.sh: handover =====
  new_root; printf 'ssid=My Net\npsk=%s\n' "$PSK" | netfile
  $SH $BIN/passport-net.sh prepare; echo 9000 > $T/rules
  $SH $BIN/passport-net.sh handover
  check "$S handover: headless rule removed" [ ! -s $T/rules ]
  check "$S handover: supplicant file removed" [ ! -e $R/data/vendor/wifi/passport/wpa.conf ]
  check "$S handover: framework Wi-Fi turned on" has $T/trace "cmd|wifi|set-wifi-enabled|enabled"
  check "$S handover: network added with exact arguments" grep -qxF "cmd|wifi|add-network|My Net|wpa2|$PSK" $T/trace
  check "$S handover: state handed-over" P vendor.passport.net.state handed-over
  : > $T/trace; echo vendor.passport.net.state=ready >> $T/props
  $SH $BIN/passport-net.sh handover
  check_not "$S handover: same file is given only once" has $T/trace "add-network"
  check "$S handover: later boot, not joined in 20 s -> connect-network" grep -qxF "cmd|wifi|connect-network|My Net|wpa2|$PSK" $T/trace
  : > $T/trace; echo vendor.passport.net.state=ready >> $T/props; CMD_CONNECTED=1; export CMD_CONNECTED
  $SH $BIN/passport-net.sh handover
  check_not "$S handover: later boot, already joined -> no connect-network" has $T/trace "connect-network"
  CMD_CONNECTED=; export CMD_CONNECTED
  check "$S handover: Wi-Fi still turned on on later boots" has $T/trace "cmd|wifi|set-wifi-enabled|enabled"
  check "$S handover: file kept by default" [ -f $(NF) ]
  new_root; printf 'ssid=H\npsk=abcdefgh\nhidden=yes\nremove_after_import=yes\ncountry=DE\n' | netfile
  $SH $BIN/passport-net.sh prepare; CMD_NO_ADD=1; export CMD_NO_ADD
  $SH $BIN/passport-net.sh handover
  check "$S handover: connect-network when add-network is absent, -h for hidden" grep -qxF "cmd|wifi|connect-network|H|wpa2|abcdefgh|-h" $T/trace
  check "$S handover: country forced" has $T/trace "cmd|wifi|force-country-code|enabled|DE"
  check "$S handover: remove_after_import deletes the file" [ ! -e $(NF) ]
  : > $T/trace; echo vendor.passport.net.state=ready >> $T/props; printf 'ssid=H\npsk=abcdefgh\ncountry=DE\n' | netfile
  $SH $BIN/passport-net.sh handover; : > $T/trace; echo vendor.passport.net.state=ready >> $T/props
  $SH $BIN/passport-net.sh handover
  check "$S handover: country forced again on a later boot" has $T/trace "cmd|wifi|force-country-code|enabled|DE"
  new_root; printf 'ssid=O\nsecurity=open\nhandover=headless\n' | netfile
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh handover
  check_not "$S handover: headless touches nothing" has $T/trace "cmd|"
  new_root; printf 'ssid=X\npsk_hex=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\n' | netfile
  $SH $BIN/passport-net.sh prepare; $SH $BIN/passport-net.sh handover
  check "$S handover: psk_hex is not given to the framework" sh -c "! grep -q 'add-network' $T/trace && grep -q 'psk_hex cannot' $R/marks"
  new_root; printf 'ssid=X\npsk=abcdefgh\n' | netfile; $SH $BIN/passport-net.sh handover
  check "$S handover: nothing when prepare never ran" [ ! -s $T/trace ]
  new_root; printf 'ssid=X\npsk=abcdefgh\n' | netfile; $SH $BIN/passport-net.sh prepare
  CMD_FAIL=add-network; export CMD_FAIL; $SH $BIN/passport-net.sh handover
  check "$S handover: failed add leaves no marker (retried next boot)" [ ! -e $R/data/vendor/wifi/passport/imported ]
  check_not "$S handover: passphrase never in the boot log" grep -qF "$PSK" $R/marks $R/dev/kmsg

  # ===== passport-bt-addr.sh =====
  new_root; mkbin $R/dev/urandom 64
  $SH $BIN/passport-bt-addr.sh; rc=$?
  E=$R/data/vendor/bluetooth/bdaddr
  check "$S bt-addr: local address made" [ $rc = 0 ]
  a=$(cat $E)
  check "$S bt-addr: well-formed" sh -c "echo '$a' | grep -qx '[0-9a-f][0-9a-f]\(:[0-9a-f][0-9a-f]\)\{5\}'"
  check "$S bt-addr: from urandom bytes 00 01 02.., LA bit set" [ "$a" = 02:01:02:03:04:05 ]
  check "$S bt-addr: same as bdaddr.local" [ "$a" = "$(cat $R/data/vendor/bluetooth/bdaddr.local)" ]
  check "$S bt-addr: 0440" sh -c "ls -l $E | grep -q '^-r--r-----'"
  python3 -I -c "import sys; open(sys.argv[1],'wb').write(bytes([0xff]*64))" $R/dev/urandom
  $SH $BIN/passport-bt-addr.sh
  check "$S bt-addr: kept on the next boot" [ "$(cat $E)" = "$a" ]
  new_root; python3 -I -c "import sys; open(sys.argv[1],'wb').write(bytes([0xff]*64))" $R/dev/urandom
  $SH $BIN/passport-bt-addr.sh
  check "$S bt-addr: group bit cleared" [ "$(cat $E)" = fe:ff:ff:ff:ff:ff ]
  new_root; python3 -I -c "import sys; open(sys.argv[1],'wb').write(bytes([2,0,0,0x9e,0x8b,0x10]*8))" $R/dev/urandom
  check_not "$S bt-addr: reserved LAP never used" $SH $BIN/passport-bt-addr.sh
  check "$S bt-addr: ... and no file written" [ ! -e $E ]
  new_root; mkbin $R/dev/urandom 64; echo ro.boot.btmacaddr=0A:1B:2C:3D:4E:5F >> $T/props
  $SH $BIN/passport-bt-addr.sh
  check "$S bt-addr: androidboot.btmacaddr used, lower case" [ "$(cat $E)" = 0a:1b:2c:3d:4e:5f ]
  new_root; mkbin $R/dev/urandom 64; echo ro.boot.btmacaddr=01:00:00:00:00:00 >> $T/props
  $SH $BIN/passport-bt-addr.sh
  check "$S bt-addr: group address on the command line ignored" [ "$(cat $E)" = 02:01:02:03:04:05 ]
  new_root; rm -rf $R/data/vendor/bluetooth
  check_not "$S bt-addr: no folder fails" $SH $BIN/passport-bt-addr.sh

  # ===== passport-hw.sh =====
  new_root
  P7_MODPROBE=modprobe $SH $BIN/passport-hw.sh power-modules
  check "$S hw: gauge ok" P vendor.passport.power.gauge ok
  check "$S hw: usbin ok" P vendor.passport.power.usbin ok
  check "$S hw: gauge loaded before usbin" [ "$(grep modprobe $T/trace | tr '\n' ' ')" = "modprobe max17042_battery modprobe passport-usbin " ]
  : > $T/trace; P7_MODPROBE=modprobe $SH $BIN/passport-hw.sh power-modules
  check "$S hw: nothing reloaded when present" [ ! -s $T/trace ]
  new_root; FAIL_MODS="max17042_battery passport-usbin"; export FAIL_MODS
  P7_MODPROBE=modprobe $SH $BIN/passport-hw.sh power-modules
  check "$S hw: missing gauge reported" sh -c "grep -qx vendor.passport.power.gauge=missing $T/props && grep -q 'no fuel gauge' $R/marks"
  check "$S hw: missing usbin reported" P vendor.passport.power.usbin missing
  for c in 250:ok -50:ok 900:suspect -400:suspect x:missing :missing; do
    new_root; mkdir -p $R/sys/class/power_supply/max170xx_battery
    [ "${c%%:*}" = "" ] || echo "${c%%:*}" > $R/sys/class/power_supply/max170xx_battery/temp
    $SH $BIN/passport-hw.sh battery-check
    check "$S hw: battery temp '${c%%:*}' -> ${c#*:}" P vendor.passport.power.temp ${c#*:}
  done
  new_root
  mkdir -p $R/sys/class/rfkill/rfkill0 $R/sys/class/rfkill/rfkill1
  echo wlan > $R/sys/class/rfkill/rfkill0/type; echo 1 > $R/sys/class/rfkill/rfkill0/state
  echo bluetooth > $R/sys/class/rfkill/rfkill1/type; echo 1 > $R/sys/class/rfkill/rfkill1/state; chmod 644 $R/sys/class/rfkill/rfkill1/state
  $SH $BIN/passport-hw.sh bt-rfkill
  check "$S hw: bluetooth rfkill given to group bluetooth" has $T/trace "chown bluetooth:bluetooth $R/sys/class/rfkill/rfkill1/state"
  check "$S hw: ... mode 0660" sh -c "ls -l $R/sys/class/rfkill/rfkill1/state | grep -q '^-rw-rw----'"
  check_not "$S hw: wlan rfkill untouched" has $T/trace rfkill0
  new_root; $SH $BIN/passport-hw.sh bt-rfkill
  check "$S hw: no bluetooth rfkill reported" grep -q 'no rfkill of type bluetooth' $R/marks
  check_not "$S usage: unknown action exits non-zero" $SH $BIN/passport-net.sh frobnicate
done

# ===== static checks (once) =====
for f in $BIN/*.sh $HERE/init/*.rc $HERE/*.mk $HERE/wifi/*.conf $HERE/*.xml $HERE/tests/test.sh; do
  check "header: SPDX in ${f#$HERE/}" grep -q 'SPDX-License-Identifier' $f
done
for f in $BIN/passport-bt-addr.sh $HERE/wifi/wpa_supplicant_overlay.conf $HERE/wifi/p2p_supplicant_overlay.conf; do
  check "header: bb2droid notice kept in ${f#$HERE/}" sh -c "grep -q 'Apache-2.0' $f && grep -q 'Copyright The bb2droid Authors' $f"
done
check_not "rule: no script or rc writes the hand-off driver" grep -nE '^[[:space:]]*[^#[:space:]].*passport_handoff' $BIN/*.sh $HERE/init/*.rc
check_not "rule: nothing writes a power_supply node" grep -nE '>[ ]*[^ ]*power_supply' $BIN/*.sh
check_not "rule: no dd, adb, ssh or diskutil run by the scripts" grep -nE '(^|[;&|(]|then|do|else)[[:space:]]*(dd|adb|ssh|diskutil)[[:space:]]' $BIN/*.sh
check_not "rule: no firmware or blob in the folder" sh -c "find '$HERE' -type f \( -name '*.bin' -o -name '*.hcd' -o -name '*.fw' -o -name '*.ini' -o -name '*.ko' \) | grep -q ."
check "example: placeholders only" sh -c "grep -q '^ssid=EXAMPLE-' '$HERE/wifi/wifi.txt.example' && grep -q '^psk=EXAMPLE-' '$HERE/wifi/wifi.txt.example'"
# Every script the rc runs exists in bin/, and every rc exec/service runs through /system/bin/sh.
for s in $(grep -o '/vendor/bin/passport-[a-z-]*\.sh' $HERE/init/init.passport.connectivity.rc | sort -u); do
  check "rc: $s exists in bin/" [ -f $BIN/${s##*/} ]
done
check_not "rc: no shell variables (init would expand \$)" grep -nE '\$[A-Za-z(]' $HERE/init/init.passport.connectivity.rc
for x in $HERE/*.xml $HERE/overlay/frameworks/base/packages/SettingsProvider/res/values/*.xml $HERE/rro/*/*.xml $HERE/rro/*/res/values/*.xml; do
  check "xml: ${x#$HERE/} well-formed" python3 -I -c "import sys, xml.dom.minidom as m; m.parse(sys.argv[1])" $x
done
for m in $(sed -n 's/.*\$(P7)\/\([^:]*\):.*/\1/p' $HERE/device-connectivity.mk) $(sed -n 's/.*\$(P7)\/\(manifest[^ ]*\.xml\).*/\1/p' $HERE/device-connectivity.mk); do
  check "mk: $m exists" [ -f $HERE/$m ]
done

echo "$PASS passed, $FAIL failed (shells: $SHELLS)"
[ $FAIL = 0 ]
