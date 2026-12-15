# Next Android start (boot 27): what runs, in order

Needs from the user: battery >= 50 %, cover on, cable in, yes to stage the new kernel and to restart into Android.

| # | Step | Where | Proves | Stop if |
|---|---|---|---|---|
| 0 | Stage zImage-5 (v0.3 fixes) with safe.dtb, keep zImage-3 to roll back | BB10 (stage-k.sh) | | |
| 1 | Start Android, wait for boot_completed; nopanic; live kmsg to the Mac | Android | v0.3 kernel boots | no Android in 5 min -> roll back |
| 2 | install.sh (charger v0.3, sound at boot, modem files) | Android | | |
| 3 | Unplug/replug cable: kmsg "charge on" or ctrl already 0x80; battery % rises | Android | charging under Android | |
| 4 | Reboot into Android once more (BB10 -> Android): sound comes up by itself, ringtone audible | Android | autostart | resets -> setprop persist.vendor.passport.sound 0 |
| 5 | modem-test.sh (read-only): SMD channels and QMI service list | Android | modem reachable; VOICE / IMSA present? | reset -> note, stay on BB10 |
| 6 | Only if 5 lists WDS and nothing broke: modem-test.sh dmux | Android | data channel (rmnet) appears | |
| 7 | 2 h normal use on zImage-5, then fastsd.dtb as a separate start | Android | stability, card speed | |
Rollback: rollback.sh in Android; zImage-3 + safe.dtb in BB10.
| 8 | sensors/sensors-test.sh (copy folder to /data/local/tmp/sensors) | Android | motion and light sensors seen as IIO devices | |
