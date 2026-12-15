#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# passport-net.sh: Wi-Fi and adb over TCP before any screen, from a network file the user puts on the card's FAT
# partition. Installed as /vendor/bin/passport-net.sh; started by init.passport.connectivity.rc. Written for
# Android's mksh with toybox; also runs under any POSIX sh (tests/test.sh runs it under sh, dash, ksh, bash).
#
# The file: passport-network/wifi.txt on the FAT partition (BB10 sees it as
# /accounts/1000/removable/sdcard/passport-network/wifi.txt). Format: wifi.txt.example. Optional:
# passport-network/adb_keys, the user's adb public key(s) (~/.android/adbkey.pub), so adb is authorised without a
# screen to tap "Allow" on.
#
#   prepare     (init exec, post-fs-data) read and check the file, write the supplicant configuration, install
#               adb_keys, set vendor.passport.net.state = none | bad | ready. "ready" starts the service.
#   run         (service passport-wifi) stable MAC, wlan0 up, wpa_supplicant, DHCP or a static address, adb on TCP.
#               Stays in the foreground as long as wpa_supplicant runs.
#   handover    (init, sys.boot_completed=1, after "stop passport-wifi") handover=framework: clean up, turn the
#               framework's Wi-Fi on and give it the network once. handover=headless: leave everything as it is.
#   deconfig | bound | renew | leasefail | nak     called by busybox udhcpc (-s this script) with its variables.
#
# Secrets: the passphrase is never logged, never put in a property, and kept on the phone only in the supplicant
# file (0640, root:wifi, /data/vendor/wifi/passport/wpa.conf; removed at a framework hand-over). The network name is not
# logged either. The Wi-Fi MAC is not logged.
# Host test only: P7_ROOT prefixes every absolute path. init starts this with a clean environment.
R=${P7_ROOT:-}
FAT=$R/mnt/vendor/passport-fat
NETF=$FAT/passport-network/wifi.txt
KEYF=$FAT/passport-network/adb_keys
W=$R/data/vendor/wifi/passport
WPA=$R/vendor/bin/hw/wpa_supplicant
BB=$R/vendor/bin/busybox-passport
SELF=$R/vendor/bin/passport-net.sh
ADBK=$R/data/misc/adb/adb_keys
IF=wlan0
# ip rule priority for the headless routes: below every rule netd installs (DESIGN.md, "Routing before the
# framework"), so replies from this address and the local subnet use the main table while netd owns routing.
PREF=9000

kmsg() { echo "passport-net: $*" >> $R/dev/kmsg 2>/dev/null; }
mark() { [ -x $R/vendor/bin/passport-boot.sh ] && $R/vendor/bin/passport-boot.sh mark "wifi: $*" > /dev/null 2>&1; kmsg "$*"; }
bytes() { printf %s "$1" | wc -c | tr -d ' '; }
# Printable ASCII only (no control characters, nothing above 0x7e).
printable() { [ "$(printf %s "$1" | LC_ALL=C tr -d ' -~' | wc -c | tr -d ' ')" = 0 ]; }
trim() { printf %s "$1" | sed 's/^[ 	]*//;s/[ 	]*$//'; }

# parse FILE: sets c_* or fails with ERR (a reason without any value from the file).
parse() {
  c_ssid= c_security=wpa2 c_psk= c_psk_hex= c_country= c_ip=dhcp c_gateway= c_adb=tcp c_adb_port=5555
  c_handover=framework c_hidden=no c_mac=card c_remove=no
  seen=' ' ERR= ln=0
  [ -f "$1" ] || { ERR="no file"; return 1; }
  [ "$(wc -c < "$1" | tr -d ' ')" -le 4096 ] || { ERR="file larger than 4096 bytes"; return 1; }
  while IFS= read -r line || [ -n "$line" ]; do
    ln=$((ln + 1))
    line=$(printf %s "$line" | tr -d '\r')
    case $line in ''|'#'*) continue ;; esac
    case $line in *=*) ;; *) ERR="line $ln: no '='"; return 1 ;; esac
    k=$(trim "${line%%=*}") v=${line#*=}
    case "$seen" in *" $k "*) ERR="line $ln: $k given twice"; return 1 ;; esac
    seen="$seen$k "
    # ssid and psk are taken byte for byte; every other value is trimmed.
    case $k in
      ssid) c_ssid=$v ;;
      psk) c_psk=$v ;;
      psk_hex) c_psk_hex=$(trim "$v") ;;
      security) c_security=$(trim "$v") ;;
      country) c_country=$(trim "$v") ;;
      ip) c_ip=$(trim "$v") ;;
      gateway) c_gateway=$(trim "$v") ;;
      adb) c_adb=$(trim "$v") ;;
      adb_port) c_adb_port=$(trim "$v") ;;
      handover) c_handover=$(trim "$v") ;;
      hidden) c_hidden=$(trim "$v") ;;
      mac) c_mac=$(trim "$v") ;;
      remove_after_import) c_remove=$(trim "$v") ;;
      *) ERR="line $ln: unknown key"; return 1 ;;
    esac
  done < "$1"
  n=$(bytes "$c_ssid")
  [ "$n" -ge 1 ] && [ "$n" -le 32 ] || { ERR="ssid must be 1 to 32 bytes"; return 1; }
  case $c_security in
    open) [ -z "$c_psk$c_psk_hex" ] || { ERR="security=open takes no psk"; return 1; } ;;
    wpa2|wpa3)
      if [ -n "$c_psk_hex" ]; then
        [ $c_security = wpa2 ] || { ERR="psk_hex is for wpa2 only"; return 1; }
        [ -z "$c_psk" ] || { ERR="give psk or psk_hex, not both"; return 1; }
        case $c_psk_hex in *[!0-9a-fA-F]*) ERR="psk_hex must be 64 hex digits"; return 1 ;; esac
        [ ${#c_psk_hex} = 64 ] || { ERR="psk_hex must be 64 hex digits"; return 1; }
      else
        n=$(bytes "$c_psk")
        [ "$n" -ge 8 ] && [ "$n" -le 63 ] || { ERR="psk must be 8 to 63 characters"; return 1; }
        printable "$c_psk" || { ERR="psk must be printable ASCII"; return 1; }
      fi ;;
    *) ERR="security must be wpa2, wpa3 or open"; return 1 ;;
  esac
  case $c_country in ''|[A-Z][A-Z]) ;; *) ERR="country must be two capital letters"; return 1 ;; esac
  case $c_ip in
    dhcp) ;;
    *.*.*.*/*)
      a=${c_ip%/*} p=${c_ip#*/}
      ipv4 "$a" || { ERR="ip is not an IPv4 address"; return 1; }
      case $p in ''|*[!0-9]*) ERR="ip needs /PREFIX"; return 1 ;; esac
      [ "$p" -ge 1 ] && [ "$p" -le 32 ] || { ERR="ip prefix must be 1 to 32"; return 1; } ;;
    *) ERR="ip must be dhcp or ADDRESS/PREFIX"; return 1 ;;
  esac
  [ -z "$c_gateway" ] || ipv4 "$c_gateway" || { ERR="gateway is not an IPv4 address"; return 1; }
  [ -z "$c_gateway" ] || [ "$c_ip" != dhcp ] || { ERR="gateway is for a static ip only"; return 1; }
  case $c_adb in tcp|off) ;; *) ERR="adb must be tcp or off"; return 1 ;; esac
  case $c_adb_port in ''|*[!0-9]*) ERR="adb_port must be a number"; return 1 ;; esac
  [ "$c_adb_port" -ge 1024 ] && [ "$c_adb_port" -le 65535 ] || { ERR="adb_port must be 1024 to 65535"; return 1; }
  case $c_handover in framework|headless) ;; *) ERR="handover must be framework or headless"; return 1 ;; esac
  case $c_hidden in yes|no) ;; *) ERR="hidden must be yes or no"; return 1 ;; esac
  case $c_mac in card|keep) ;; *) ERR="mac must be card or keep"; return 1 ;; esac
  case $c_remove in yes|no) ;; *) ERR="remove_after_import must be yes or no"; return 1 ;; esac
  return 0
}

ipv4() {
  case $1 in *[!0-9.]*|*..*|.*|*.) return 1 ;; esac
  o=$(printf %s "$1" | tr '.' ' ')
  set -- $o
  [ $# = 4 ] || return 1
  for x; do [ ${#x} -le 3 ] && [ "$x" -le 255 ] || return 1; done
}

# The supplicant file. The SSID is written as hex, so no byte of it needs quoting. The passphrase goes between
# double quotes: wpa_supplicant takes a quoted value up to its LAST double quote (config.c), so a '"' inside the
# passphrase is kept.
write_conf() {
  umask 077
  mkdir -p $W
  {
    echo "# Written by passport-net.sh prepare from passport-network/wifi.txt. Do not edit."
    echo "update_config=0"
    echo "p2p_disabled=1"
    [ -z "$c_country" ] || echo "country=$c_country"
    echo "network={"
    echo "	ssid=$(printf %s "$c_ssid" | od -An -v -tx1 | tr -d ' \n')"
    [ $c_hidden = no ] || echo "	scan_ssid=1"
    case $c_security in
      open) echo "	key_mgmt=NONE" ;;
      wpa2) echo "	key_mgmt=WPA-PSK"
            if [ -n "$c_psk_hex" ]; then echo "	psk=$c_psk_hex"; else printf '\tpsk="%s"\n' "$c_psk"; fi ;;
      wpa3) echo "	key_mgmt=SAE"; echo "	ieee80211w=2"; printf '\tsae_password="%s"\n' "$c_psk" ;;
    esac
    echo "}"
  } > $W/wpa.conf.tmp || return 1
  # Android's wpa_supplicant drops to user wifi before it reads this file, so group wifi must reach it (emulator,
  # 2026-12-11: "Permission denied").
  chown root:wifi $W $W/wpa.conf.tmp 2>/dev/null; chmod 0750 $W; chmod 0640 $W/wpa.conf.tmp
  mv -f $W/wpa.conf.tmp $W/wpa.conf
}

# adb public keys: one per line, "<base64> <comment>". Only lines of that shape are taken; each is added once.
install_adb_keys() {
  [ -f "$KEYF" ] || return 0
  mkdir -p ${ADBK%/*}
  [ -f $ADBK ] || : > $ADBK
  added=0
  while IFS= read -r k || [ -n "$k" ]; do
    k=$(printf %s "$k" | tr -d '\r')
    b=${k%% *}
    case $b in ''|*[!A-Za-z0-9+/=]*) continue ;; esac
    [ ${#b} -ge 64 ] || continue
    grep -qxF "$k" $ADBK || { printf '%s\n' "$k" >> $ADBK; added=$((added + 1)); }
  done < "$KEYF"
  # adbd reads /data/misc/adb/adb_keys as user system, group shell (AOSP init.rc makes /data/misc/adb 02750
  # system shell).
  chown system:shell $ADBK 2>/dev/null; chmod 0640 $ADBK
  kmsg "adb: $added new public key(s) installed"
}

prepare() {
  [ -f "$NETF" ] || { setprop vendor.passport.net.state none; kmsg "no passport-network/wifi.txt, headless Wi-Fi off"; return 0; }
  if ! parse "$NETF"; then
    setprop vendor.passport.net.state bad
    mark "passport-network/wifi.txt refused: $ERR"
    return 0
  fi
  write_conf || { setprop vendor.passport.net.state bad; mark "cannot write $W/wpa.conf"; return 0; }
  [ $c_adb = off ] || install_adb_keys
  setprop vendor.passport.net.handover $c_handover
  setprop vendor.passport.net.state ready
  mark "headless Wi-Fi ready ($c_security, ip $( [ "$c_ip" = dhcp ] && echo dhcp || echo static ), adb $c_adb, handover $c_handover)"
}

# A locally administered address that is the same on every boot with the same card (brcmfmac picks a new random
# one at each load when the NVRAM carries the shared placeholder, so DHCP would hand out a new address each boot).
# Derived as bb2droid's "q20-boot.sh wifi-mac" does for tmpfs /data: SHA-256 of a tag and the card's CID.
stable_mac() {
  cid=$R/sys/block/mmcblk0/device/cid
  [ -r $cid ] || return 1
  h=$( (echo passport-wifi-mac-v1; cat $cid) | sha256sum | cut -c1-12)
  case $h in *[!0-9a-f]*|'') return 1 ;; esac
  [ ${#h} = 12 ] || return 1
  b0=$(printf '%d' "0x$(echo $h | cut -c1-2)")
  b0=$(( (b0 & 252) | 2 ))
  printf '%02x:%s:%s:%s:%s:%s' $b0 $(echo $h | cut -c3-4) $(echo $h | cut -c5-6) $(echo $h | cut -c7-8) \
    $(echo $h | cut -c9-10) $(echo $h | cut -c11-12)
}

route_up() {  # ADDRESS/PREFIX [GATEWAY]
  ip addr flush dev $IF
  ip addr add $1 dev $IF
  [ -z "${2:-}" ] || ip route replace default via $2 dev $IF table main
  # netd's own rules send everything that no network claims to "unreachable" (DESIGN.md): this rule lets replies
  # from our address (adb) and our subnet use the main table until the framework takes over.
  while ip rule del pref $PREF 2>/dev/null; do :; done
  ip rule add pref $PREF from ${1%/*} lookup main
  echo $1 > $W/addr
}

route_down() {
  while ip rule del pref $PREF 2>/dev/null; do :; done
  ip addr flush dev $IF 2>/dev/null
  rm -f $W/addr
}

# Android's wpa_supplicant never scans by itself at start (wpa_supplicant.c, "#ifndef ANDROID" around the first
# scan): the framework is expected to ask. SIGHUP makes it reload its file, and that does scan (emulator,
# 2026-12-11). It sets link_mode to 1 while it adds the interface, and only after that can it take the signal
# (an earlier one would end it), so wait for that first. Then again every 45 s while there is no connection.
nudge() {  # PID
  n=0; while [ "$(cat $R/sys/class/net/$IF/link_mode 2>/dev/null)" != 1 ] && [ $n -lt 30 ]; do sleep 1; n=$((n + 1)); done
  sleep 5
  while kill -0 $1 2>/dev/null; do
    [ "$(cat $R/sys/class/net/$IF/operstate 2>/dev/null)" = up ] || kill -HUP $1 2>/dev/null
    sleep 45
  done
}

run() {
  parse "$NETF" || { kmsg "run: file refused: $ERR"; return 1; }
  [ -f $W/wpa.conf ] || { kmsg "run: no $W/wpa.conf"; return 1; }
  n=0; while [ ! -e $R/sys/class/net/$IF ] && [ $n -lt 30 ]; do sleep 1; n=$((n + 1)); done
  [ -e $R/sys/class/net/$IF ] || { mark "no $IF after 30 s (brcmfmac or its firmware)"; return 1; }
  ip link set $IF down
  if [ $c_mac = card ]; then
    m=$(stable_mac) && ip link set $IF address $m && kmsg "stable MAC set" || kmsg "stable MAC not set, driver's kept"
  fi
  ip link set $IF up || { mark "cannot bring $IF up"; return 1; }
  # -d (bring-up): scan results and association reasons go to logcat; keys are not logged without -K.
  $WPA -i $IF -D nl80211 -c $W/wpa.conf -d &
  wpid=$!
  [ -n "${P7_NO_NUDGE:-}" ] || nudge $wpid &
  if [ "$c_ip" = dhcp ]; then
    [ -x $BB ] || { mark "ip=dhcp needs /vendor/bin/busybox-passport (udhcpc)"; kill $wpid; return 1; }
    # -f foreground, -t 0 retry for ever, -T 3 s between discovers, -A 5 s pause after a failed round.
    $BB udhcpc -i $IF -f -t 0 -T 3 -A 5 -s $SELF &
  else
    route_up $c_ip $c_gateway
  fi
  if [ $c_adb = tcp ]; then
    setprop service.adb.tcp.port $c_adb_port
    # ctl.restart starts adbd if it is not running, and restarts it so it listens on the port.
    setprop ctl.restart adbd
  fi
  mark "headless Wi-Fi started"
  wait $wpid
  mark "wpa_supplicant ended ($?)"
  route_down
}

# busybox udhcpc's script interface: $1 is the event; ip, mask (prefix length), subnet, router are variables.
dhcp_event() {
  case $1 in
    deconfig) route_down; ip link set $IF up ;;
    bound|renew)
      p=${mask:-}
      [ -n "$p" ] || p=$(prefix_of "${subnet:-255.255.255.0}")
      route_up "$ip/$p" "$(echo ${router:-} | cut -d' ' -f1)"
      mark "dhcp $1" ;;
    leasefail|nak) : ;;
  esac
  return 0
}

prefix_of() {
  b=0
  for o in $(printf %s "$1" | tr '.' ' '); do
    case $o in 255) b=$((b + 8));; 254) b=$((b + 7));; 252) b=$((b + 6));; 248) b=$((b + 5));;
      240) b=$((b + 4));; 224) b=$((b + 3));; 192) b=$((b + 2));; 128) b=$((b + 1));; esac
  done
  echo $b
}

# cmd wifi add-network | connect-network with the parsed file. WifiShellCommand (12L):
# "<ssid> open|owe|wpa2|wpa3 [<passphrase>] ... [-h]"; -h marks the network hidden.
give() {  # SUBCOMMAND
  h=; [ $c_hidden = no ] || h=-h
  if [ $c_security = open ]; then
    $T cmd wifi $1 "$c_ssid" open $h > /dev/null 2>&1
  else
    $T cmd wifi $1 "$c_ssid" $c_security "$c_psk" $h > /dev/null 2>&1
  fi
}

# Framework hand-over. init has already stopped passport-wifi (its whole process group: supplicant and udhcpc).
handover() {
  [ "$(getprop vendor.passport.net.state)" = ready ] || return 0
  if [ "$(getprop vendor.passport.net.handover)" = headless ]; then
    mark "handover=headless: headless Wi-Fi stays, the framework's Wi-Fi must stay off"
    return 0
  fi
  route_down
  rm -f $W/wpa.conf
  T="timeout 30"
  $T cmd wifi set-wifi-enabled enabled > /dev/null 2>&1 || { mark "handover: cmd wifi set-wifi-enabled failed"; return 0; }
  setprop vendor.passport.net.state handed-over
  parse "$NETF" || { mark "handover: file gone or refused, nothing given to the framework"; return 0; }
  n=0
  while [ $n -lt 30 ]; do
    $T cmd wifi status 2>/dev/null | grep -q 'Wifi is enabled' && break
    sleep 1; n=$((n + 1))
  done
  # The phone has no modem to tell the framework the country, so it is forced on every boot the file is there.
  [ -z "$c_country" ] || $T cmd wifi force-country-code enabled $c_country > /dev/null 2>&1 ||
    kmsg "handover: force-country-code not accepted"
  sum=$(cksum < "$NETF" | tr -s ' \t' '  ')
  [ -z "$c_psk_hex" ] || { mark "handover: psk_hex cannot be given to the framework, add the network in Settings"; return 0; }
  if [ "$(cat $W/imported 2>/dev/null)" = "$sum" ]; then
    # Later boots. Stopping passport-wifi dropped the link, and the framework's auto-join skips a saved network below
    # its entry RSSI (-77 dBm at 5 GHz, -80 dBm at 2.4 GHz; WifiNetworkSelector "filtered out due to low signal
    # strength"). This phone often reads -80 to -85 dBm (WIFI-2026-12-12.md). Give auto-join 20 s, then connect as a
    # user would: a user-selected connect is not filtered by RSSI. The network keeps auto-join on.
    n=0
    while [ $n -lt 20 ]; do
      $T cmd wifi status 2>/dev/null | grep -q 'Wifi is connected' &&
        { mark "handover: network already given; the framework joined it"; return 0; }
      sleep 1; n=$((n + 1))
    done
    give connect-network || { mark "handover: cmd wifi connect-network failed"; return 0; }
    mark "handover: network already given; connect-network sent (auto-join did not join in 20 s)"
    return 0
  fi
  sub=connect-network
  $T cmd wifi help 2>/dev/null | grep -q 'add-network' && sub=add-network
  give $sub || { mark "handover: cmd wifi $sub failed"; return 0; }
  echo "$sum" > $W/imported
  mark "handover: network given to the framework ($sub)"
  if [ $c_remove = yes ]; then
    rm -f "$NETF" && sync && mark "handover: passport-network/wifi.txt removed (remove_after_import=yes)"
  fi
}

case "${1:-}" in
  prepare) prepare ;;
  run) run ;;
  nudge) nudge "$2" ;;
  handover) handover ;;
  deconfig|bound|renew|leasefail|nak) dhcp_event "$1" ;;
  *) echo "usage: passport-net.sh prepare | run | handover" >&2; exit 2 ;;
esac
