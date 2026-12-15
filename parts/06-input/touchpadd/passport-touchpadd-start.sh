#!/vendor/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Starts passport-touchpadd on the keyboard touch surface for Android. Adapted from upstream
# image/files/usr/local/bin/passport-touchpadd-start (Blackberry-10-Linux-Passport, GPL-3.0-or-later):
# toybox has no awk, so devices are found through sysfs names instead of /proc/bus/input/devices.
#   touch surface: the Synaptics RMI4 device on I2C bus f9965000. Its name carries the firmware's product id, which
#                  differs between phones ("Synaptics 60384" upstream, "Synaptics 57782-013" on the user's); the bus
#                  does not (the display's touch panel is the one on f9924000).
#   typing guard:  "passport-keys", the virtual keyboard of passport-keysd
# Android options: drag scrolling (a finger on a virtual touchscreen gives Android's own fling),
# no key bar command, state file under /data/vendor, and no undo swipe: upstream main.c never declares KEY_Z
# on its uinput keyboard (setup_uinput), so the kernel drops the Z and the swipe would send a bare Ctrl.
SYS=${P6_SYS:-/sys/class/input}   # P6_SYS: host test only
TOUCH_BUS=f9965000.i2c
KEYS_NAME="passport-keys"

find_touch() {
  for d in $SYS/event*; do
    case "$(cat "$d/device/name" 2>/dev/null)" in "Synaptics "*) ;; *) continue ;; esac
    case "$(readlink -f "$d/device")" in */"$TOUCH_BUS"/*) echo "/dev/input/${d##*/}"; return 0 ;; esac
  done
  return 1
}
find_ev() {
  for d in $SYS/event*; do
    [ "$(cat "$d/device/name" 2>/dev/null)" = "$1" ] && { echo "/dev/input/${d##*/}"; return 0; }
  done
  return 1
}

i=0
while [ $i -lt 60 ]; do
  T=$(find_touch); K=$(find_ev "$KEYS_NAME")
  [ -n "$T" ] && [ -n "$K" ] && break
  i=$((i + 1)); sleep 1
done
[ -n "$T" ] || { log -t passport-touchpadd "no Synaptics touch surface on $TOUCH_BUS"; exit 1; }
[ -n "$K" ] || log -t passport-touchpadd "no $KEYS_NAME keyboard: typing guard off"

[ -z "$P6_SYS" ] || { echo "touch=$T keys=$K"; exit 0; }

exec /vendor/bin/passport-touchpadd --touch "$T" ${K:+--keys "$K"} \
  --scroll-mode drag --bar-cmd "" --swipe-undo 0 \
  --state-file /data/vendor/passport/touchpadd.mode "$@"
