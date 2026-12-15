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
echo "TONE-TEST: lineout + GPIO96 amp (BB10 board file)" > /dev/kmsg; sync
G=0xfd511604; off() { devmem $G 4 0x0; }; trap off EXIT
ALL="2c7 2cf 2d7 2df"; vol() { v=$1; shift; for r in $ALL; do W $r ff ac; done; for r in $*; do W $r ff $v; done; }
W 1a2 80 80
for r in 386 388 38a 38c; do W $r f 5; done
for r in 2c4 2cc 2d4 2dc; do W $r e0 60; done
W 301 3c 3c; W 301 3c 0; W 30f 3c 3c
gain() { for r in 1cd 1d1 1d5 1d9; do W $r 3f $1; done; }
gain 34
# BB10 lineout order: DACs, buck, NCP, PAs
for r in 1cf 1d3 1d7 1db; do W $r 40 40; W $r 80 80; done
W 185 2 2; W 184 ff e6; W 181 4 4; W 181 8 0; W 183 8 0; W 183 4 0; W 181 80 80; sleep 0.002
W 194 f 5; W 194 20 20; W 192 40 0; W 192 1 1; sleep 0.002; W 185 1 1; W 185 fc 8; W 181 4 0
W 1ca f f; sleep 0.05
./afetool /dev/rpmsg0 start; c play 1; vol f6 $ALL; sleep 0.2
m lo; for r in 1ca 1cd 1cf 1d0 1d4 1d8 1dc 181 192 194 30f 2c7; do c r $r; done; c q 34; c q 60
devmem $G 4 0x2; sleep 0.1; m gpio96; echo gpio $(devmem $G 4)
beep() { n=$1; while [ $n -gt 0 ]; do ./afetool /dev/rpmsg0 tone 4096 300 >/dev/null; sleep 0.6; n=$((n-1)); done; sleep 1.5; }
for lv in 34 2a; do gain $lv
 vol f6 $ALL; beep 1
 W 3b1 6 6; beep 2; W 3b1 6 0
 vol f6 2c7; beep 3
 vol f6 2d7; beep 4
done
c q 34; c r 1d0; c r 1d4
off; sleep 0.1; W 1ca f 0; for r in 1cf 1d3 1d7 1db; do W $r c0 0; done; W 192 1 0; W 181 80 0; W 30f 3c 0; W 1a2 80 0
./afetool /dev/rpmsg0 stop; c play 0; sleep 0.5; echo stop > /sys/class/remoteproc/remoteproc0/state; c clk 0
echo gpio $(devmem $G 4); dmesg | grep "wcd:" | tail -22 | cut -d: -f2-; cut -d. -f1 /proc/uptime
