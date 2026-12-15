cd /data/local/tmp/slim; C=/sys/module/passport_wcd/parameters/cmd; c() { echo "$*" > $C || echo "FAIL $*"; }
echo "TONE-TEST: phase2" > /dev/kmsg; sync
. ./init.sh
# bandgap, then MCLK (wcd9xxx-resmgr)
W 101 80 80; W 101 4 4; W 101 1 1; sleep 0.002; W 101 80 0
W 108 8 0; W 108 c 4; W 108 1 1; sleep 0.002; W 109 2 0; W 109 4 4; W 311 1 1
# 16-bit 48 kHz on SLIM RX1 -> RX7
W 3ae 3 2; W 2e4 e0 60; W 30c 4 4; W 38e f 5
m() { echo "wcd: ==== $*" > /dev/kmsg; }
for k in 30 31 32 33; do c i $k ff; done
# consumer first
W 1e0 7c 44; W 1a2 80 80; W 301 40 40; W 301 40 0; W 30f 40 40; W 2e7 ff f6
W 1df 80 80; sleep 0.1
./afetool /dev/rpmsg0 start; c play 1; W 2e7 ff f6
m started; c q 34; c q 60; c i 38 ff; sleep 0.5; c q 34; c q 60; c r 2e7
mkdir -p dbg; mount -t debugfs d dbg
pm() { echo $1 $2 $(dd if=dbg/regmap/$1/registers bs=9 skip=$(($2)) count=$3 2>/dev/null); }
pm 0-00 0x5b08 1; pm 0-01 0xa004 5; pm 0-01 0xa040 8; pm 0-01 0x8304 5; pm 0-01 0x8346 1; pm 0-01 0x8446 1; pm 0-00 0xd446 1; umount dbg
for g in 1024 2048 4096 4096 4096 4096; do ./afetool /dev/rpmsg0 tone $g 1000; sleep 0.5; c r 1ec; sleep 1; done; c q 34; c q 60
W 1df 80 0; W 30f 40 0; W 1a2 80 0; ./afetool /dev/rpmsg0 stop; c play 0; sleep 0.5; echo stop > /sys/class/remoteproc/remoteproc0/state; c clk 0
dmesg | grep "wcd:" | tail -20 | cut -d: -f2- ; cut -d. -f1 /proc/uptime
