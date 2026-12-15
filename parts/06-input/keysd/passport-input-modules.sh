#!/vendor/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport: load the keyboard and touch drivers late, as upstream Debian does, then start the input
# daemons. Installed as /vendor/bin/passport-input-modules.sh; run once by init.passport.input.rc after boot.
#
# Hardware duty kept from upstream (image/files/etc/systemd/system/passport-late-input.service, GPL-3.0-or-later):
# "a boot-time load reset the phone", so upstream waits 30 s after reaching multi-user, loads qcom-spmi-keypad,
# waits 10 s more, then loads rmi_i2c (both blacklisted for coldplug in etc/modprobe.d). Here the clock starts at
# sys.boot_completed, which is later than upstream's start, never earlier. rmi_i2c brings up BOTH rmi4 devices,
# the display touch and the keyboard surface, so the touch screen works only from then on (about 40 s after boot).
# kpwr-poll: upstream loads it at boot (etc/modules-load.d); here last, later rather than earlier.
# Module directory and helper: part 02 (passport-modprobe, /vendor/lib/modules).
M="/system/bin/modprobe -d /vendor/lib/modules"

# sys.boot_completed is set again when the Android framework restarts; the drivers are loaded by then.
[ "$(getprop vendor.passport.input.ready)" != 1 ] || exit 0

sleep 30
$M qcom-spmi-keypad || log -t passport-input "modprobe qcom-spmi-keypad failed"
sleep 10
$M rmi_i2c || log -t passport-input "modprobe rmi_i2c failed"
$M kpwr-poll || log -t passport-input "modprobe kpwr-poll failed (only matters with a working power button)"
setprop vendor.passport.input.ready 1
