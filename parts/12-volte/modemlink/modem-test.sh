# Read-only modem test, run once in Android as root after boot (files in /data/local/tmp/modem).
# Attaches to the modem's channel table, lists open channels and the QMI services. Never starts/stops/resets the modem.
M=/data/local/tmp/modem; echo "MODEM: test start" > /dev/kmsg
grep -q "^passport_modemlink" /proc/modules || insmod $M/passport-modemlink.ko || { echo "FAIL insmod"; exit 1; }
sleep 3; echo "== channels"; ls /sys/bus/rpmsg/devices/ 2>/dev/null
grep -q "^qrtr_smd" /proc/modules || insmod /vendor/lib/modules/qrtr-smd.ko 2>/dev/null || insmod /data/local/tmp/slim/qrtr-smd.ko 2>/dev/null
sleep 3; echo "== services"; $M/qrtrls
echo "== kernel"; dmesg | grep -iE "modemlink|smd|qrtr|rpmsg|modem" | tail -20
# Step 2 (only if step 1 showed WDS and nothing broke): mobile data channel
if [ "$1" = dmux ]; then
  rmmod passport_modemlink; insmod $M/wwan.ko 2>/dev/null; insmod $M/qcom_bam_dmux.ko
  insmod $M/passport-modemlink.ko dmux=1; sleep 5
  ip link | grep -iE "rmnet|wwan|bam" ; dmesg | grep -iE "bam|dmux|rmnet" | tail -10
fi
