# Run in Android as root (adb push to /data/local/tmp/v03 first). Replaces the read-only charger module.
set -e; M=/vendor/lib/modules/passport-usbin.ko
mount -o remount,rw /vendor
[ -e $M.v02 ] || cp $M $M.v02
cp /data/local/tmp/v03/passport-usbin.ko $M; chmod 644 $M; sync
mount -o remount,ro /vendor || echo "vendor stays rw until restart"
rmmod passport_usbin 2>/dev/null || true; insmod $M
sleep 3; dmesg | grep -iE "usbin|charge on" | tail -4
cat /sys/class/power_supply/passport-usbin/online /sys/module/passport_usbin/parameters/usb_sts
