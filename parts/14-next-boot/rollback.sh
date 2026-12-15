# Undo install.sh (run as root in Android)
setprop persist.vendor.passport.sound 0
mount -o remount,rw /vendor; rm -f /vendor/etc/init/passport-extra.rc
M=/vendor/lib/modules/passport-usbin.ko; [ -e $M.v02 ] && cp $M.v02 $M; sync; mount -o remount,ro /vendor; echo ROLLED-BACK
