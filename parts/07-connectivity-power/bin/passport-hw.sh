#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# passport-hw.sh: battery, charger and Bluetooth glue for Android on the BlackBerry Passport. Installed as
# /vendor/bin/passport-hw.sh, run as root by init.passport.connectivity.rc (exec). Written for mksh with toybox;
# tests/test.sh runs it under other POSIX shells with fake trees.
#
#   power-modules  load the fuel gauge driver (max17042_battery, MAX17047 at 0x36 on blsp1_i2c3) and then the
#                  read-only charger-present module passport-usbin, which names the gauge as its supplicant
#                  (upstream launcher/modules/passport-usbin). Order matters: passport-usbin calls
#                  power_supply_changed() once at load so the already registered gauge sees its supplier.
#                  Sets vendor.passport.power.gauge and .usbin to ok | missing.
#   battery-check  read the gauge once and flag a temperature Android would act on wrongly: BatteryService shuts
#                  down above config_shutdownBatteryTemperature (68 C by default) and the health HAL passes "temp"
#                  through unchanged as tenths of a degree (healthd/BatteryMonitor.cpp). Sets
#                  vendor.passport.power.temp to ok | suspect | missing. Reports only; changes nothing.
#   bt-rfkill      the btlinux Bluetooth HAL (user bluetooth) writes /sys/class/rfkill/rfkillN/state of the rfkill
#                  whose type is "bluetooth" (system/bt vendor_libs/linux/interface/bluetooth_hci.cc). Make that one
#                  node writable by group bluetooth. hci0 registered in the initrd, so the node exists by now.
#
# Linux never writes the charger (the PMIC write gate refuses it; AGENTS.md rule 2). Nothing here writes a
# power_supply property. Host test only: P7_ROOT prefixes every absolute path.
R=${P7_ROOT:-}
PS=$R/sys/class/power_supply
GAUGE=max170xx_battery
USBIN=passport-usbin
MODPROBE=${P7_MODPROBE:-/vendor/bin/passport-modprobe}

kmsg() { echo "passport-hw: $*" >> $R/dev/kmsg 2>/dev/null; }
mark() { [ -x $R/vendor/bin/passport-boot.sh ] && $R/vendor/bin/passport-boot.sh mark "power: $*" > /dev/null 2>&1; kmsg "$*"; }

wait_for() {  # PATH SECONDS
  n=0; while [ ! -e "$1" ] && [ $n -lt $2 ]; do sleep 1; n=$((n + 1)); done
  [ -e "$1" ]
}

power_modules() {
  [ -e $PS/$GAUGE ] || $MODPROBE max17042_battery || kmsg "modprobe max17042_battery failed"
  if wait_for $PS/$GAUGE 10; then setprop vendor.passport.power.gauge ok
  else setprop vendor.passport.power.gauge missing; mark "no fuel gauge ($GAUGE): no battery level"; fi
  [ -e $PS/$USBIN ] || $MODPROBE passport-usbin || kmsg "modprobe passport-usbin failed"
  if wait_for $PS/$USBIN 5; then setprop vendor.passport.power.usbin ok
  else setprop vendor.passport.power.usbin missing; mark "no $USBIN: charging state will show as Unknown"; fi
}

battery_check() {
  t=$(cat $PS/$GAUGE/temp 2>/dev/null)
  case $t in
    ''|*[!0-9-]*|-|*?-*) setprop vendor.passport.power.temp missing; mark "battery temp unreadable"; return 0 ;;
  esac
  # A plausible pack temperature in tenths of a degree: -20.0 C to 60.0 C. Outside it the gauge's thermistor input
  # is probably not wired the way the driver assumes (not checked on this phone yet: DESIGN.md).
  if [ "$t" -ge -200 ] && [ "$t" -le 600 ]; then
    setprop vendor.passport.power.temp ok
  else
    setprop vendor.passport.power.temp suspect
    mark "battery temp $t (tenths of C) is implausible: Android may shut down on it (DESIGN.md, battery)"
  fi
  kmsg "battery: capacity $(cat $PS/$GAUGE/capacity 2>/dev/null)%, status $(cat $PS/$GAUGE/status 2>/dev/null), usbin online $(cat $PS/$USBIN/online 2>/dev/null)"
}

bt_rfkill() {
  for t in $R/sys/class/rfkill/rfkill*/type; do
    [ -f "$t" ] || continue
    [ "$(cat "$t")" = bluetooth ] || continue
    s=${t%/type}/state
    chown bluetooth:bluetooth "$s" && chmod 0660 "$s" && { kmsg "bt: ${s#$R} for group bluetooth"; return 0; }
  done
  mark "bt: no rfkill of type bluetooth (hci_uart not loaded, or no PASSPORT_BT in the dtb)"
  return 0
}

case "${1:-}" in
  power-modules) power_modules ;;
  battery-check) battery_check ;;
  bt-rfkill) bt_rfkill ;;
  *) echo "usage: passport-hw.sh power-modules | battery-check | bt-rfkill" >&2; exit 2 ;;
esac
