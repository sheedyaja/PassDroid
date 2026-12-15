# Run once in Android as root, files pushed to /data/local/tmp/b27. Installs: charger module v0.3, sound at boot, modem test files.
set -e; B=/data/local/tmp/b27
echo "== charger module"; mkdir -p /data/local/tmp/v03; cp $B/passport-usbin.ko /data/local/tmp/v03/; sh $B/usbin-install.sh || echo "usbin step failed"
echo "== sound at boot"; cp $B/sound-boot.sh /data/local/tmp/snd/
mount -o remount,rw /vendor; cp $B/passport-extra.rc /vendor/etc/init/passport-extra.rc; chmod 644 /vendor/etc/init/passport-extra.rc; sync
mount -o remount,ro /vendor || echo "vendor stays rw until restart"
setprop persist.vendor.passport.sound 1
echo "== modem files"; mkdir -p /data/local/tmp/modem; cp $B/passport-modemlink.ko $B/qrtrls $B/modem-test.sh $B/wwan.ko $B/qcom_bam_dmux.ko /data/local/tmp/modem/; chmod 755 /data/local/tmp/modem/qrtrls
echo DONE
