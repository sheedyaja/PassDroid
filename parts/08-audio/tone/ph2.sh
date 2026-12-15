cd /data/local/tmp/slim; C=/sys/module/passport_wcd/parameters/cmd; c() { echo "$*" > $C || echo "FAIL $*"; }
echo "TONE-TEST: phase2" > /dev/kmsg; sync
. ./init.sh
# bandgap, then MCLK (wcd9xxx-resmgr)
W 101 80 80; W 101 4 4; W 101 1 1; sleep 0.002; W 101 80 0
W 108 8 0; W 108 c 4; W 108 1 1; sleep 0.002; W 109 2 0; W 109 4 4; W 311 1 1
# 16-bit 48 kHz on SLIM RX1 -> RX7
W 3ae 3 2; W 2e4 e0 60; W 30c 4 4; W 38e f 5
chmod 755 afetool; ./afetool /dev/rpmsg0 start; c play 1
sleep 1; ./afetool /dev/rpmsg0 tone 256 500; sleep 1
for r in 80 101 108 109 311 38e 2e4 3ae; do c r $r; done
for q in 40 180 48 8 10 11 12 13 14 15 60 61 62 63; do c q $q; done
dmesg | grep -E "wcd|slim|clk|TONE" | grep -vE "avc|audit" | tail -28; cut -d. -f1 /proc/uptime
