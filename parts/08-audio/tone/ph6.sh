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
G=0xfd511604; VC=0xfd511670; V=0xfd511674; OC=$(devmem $VC 4); OV=$(devmem $V 4)
echo "gpio103 ctl=$OC val=$OV  gpio102 ctl=$(devmem 0xfd511660 4) val=$(devmem 0xfd511664 4)"
case $OC in 0x00000200|0x00000000|0x00000001|0x00000003) ;; *) echo "ABORT: unexpected pin 103 setup"; exit 1;; esac
off() { devmem $G 4 0x0; devmem $V 4 0x0; devmem $VC 4 $OC; }; trap off EXIT; trap 'exit 1' HUP INT TERM
ALL="2c7 2cf 2d7 2df"
W 1a2 80 80
for r in 386 388 38a 38c; do W $r f 5; done
for r in 2c4 2cc 2d4 2dc; do W $r e0 60; done
W 301 3c 3c; W 301 3c 0; W 30f 3c 3c; W 3b1 6 6
gain() { for r in 1cd 1d1 1d5 1d9; do W $r 3f $1; done; }; gain 34
for r in 1cf 1d3 1d7 1db; do W $r 40 40; W $r 80 80; done
W 185 2 2; W 184 ff e6; W 181 4 4; W 181 8 0; W 183 8 0; W 183 4 0; W 181 80 80; sleep 0.002
W 194 f 5; W 194 20 20; W 192 40 0; W 192 1 1; sleep 0.002; W 185 1 1; W 185 fc 8; W 181 4 0
W 1ca f f; sleep 0.05
./afetool /dev/rpmsg0 start; c play 1; for r in $ALL; do W $r ff f6; done; sleep 0.2
m amp5v; c q 34; c r 1d0
devmem $V 4 0x0; devmem $VC 4 0x200; devmem $V 4 0x2; sleep 0.05; devmem $G 4 0x2; sleep 0.1
echo "on: 103=$(devmem $V 4) 96=$(devmem $G 4)"
echo "TONE-TEST: ph6 louder" > /dev/kmsg; sync
beep() { for n in 1 2 3; do ./afetool /dev/rpmsg0 tone $1 800 | grep -v "00010102 00000000"; sleep 1.1; done; sleep 0.5; }
gain 28; beep 4096
gain 24; beep 4096
for r in $ALL; do W $r ff fa; done; beep 4096
for r in $ALL; do W $r ff 0; done; beep 4096
echo "still: 103=$(devmem $V 4) 96=$(devmem $G 4)"; c q 34
m clicks; gain 34; for n in 1 2 3 4 5 6 7 8; do W 1cf 80 0; W 1d3 80 0; sleep 0.3; W 1cf 80 80; W 1d3 80 80; sleep 0.3; done
for r in 1ca 1cd 1cf 1d1 1d3 1d0 1d4 30f 3b1 2c7 386 38a 181 192 194 1a2 101 108 109 311 30d; do c r $r; done
off; sleep 0.1; W 1ca f 0; for r in 1cf 1d3 1d7 1db; do W $r c0 0; done; W 192 1 0; W 181 80 0; W 30f 3c 0; W 1a2 80 0
./afetool /dev/rpmsg0 stop; c play 0; sleep 0.5; echo stop > /sys/class/remoteproc/remoteproc0/state; c clk 0
echo "off: 103=$(devmem $V 4) 96=$(devmem $G 4)"; dmesg | grep "wcd:" | tail -25 | cut -d: -f2- | tr '\n' ';'; cut -d. -f1 /proc/uptime
