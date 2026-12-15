cd /data/local/tmp/slim; C=/sys/module/passport_wcd/parameters/cmd; c() { echo "$*" > $C || echo "FAIL $*"; }; W() { c w $*; }
echo "TONE-TEST: phase3" > /dev/kmsg; sync
W 1e0 7c 44; W 2e7 ff ec
W 1a2 80 80; W 301 40 40; W 301 40 0; W 30f 40 40; W 2e7 ff ec
W 1df 80 80; sleep 0.1
for g in 512 1024 2048 4096; do ./afetool /dev/rpmsg0 tone $g 700; sleep 0.2; c r 1ec; c r 1eb; sleep 1.2; done
W 1df 80 0; W 30f 40 0; W 1a2 80 0
for r in 1df 1e0 2e7 30f 1a2; do c r $r; done; c q 60
dmesg | grep -E "wcd|slim|TONE|regul" | grep -vE "avc|audit" | tail -18; cat /sys/class/remoteproc/remoteproc0/state; cut -d. -f1 /proc/uptime
