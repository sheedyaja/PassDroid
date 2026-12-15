cd /data/local/tmp/slim; R=/sys/class/remoteproc/remoteproc0; C=/sys/module/passport_wcd/parameters/cmd
c() { echo "$*" > $C || echo "FAIL $*"; }
echo "TONE-TEST: phase1" > /dev/kmsg; sync
[ "$(cat $R/state)" = offline ] || { echo stop > $R/state; sleep 2; }
rmmod passport_wcd; insmod passport-wcd.ko; echo insmod $?
devmem 0xfd5113f4 4 0x0; sleep 0.05; devmem 0xfd5113f4 4 0x2; sleep 0.05; devmem 0xfd5113f4 4
c clk 1
echo start > $R/state; sleep 5; c la
for r in 0 1 4 5 80 88 101 108 109 1df 1e0 1ec 311 30f; do c r $r; done
mkdir -p dbg; mount -t debugfs d dbg; ls dbg/regmap 2>/dev/null; grep -E "^(5b4[0-9a-f]|ce4[0-9a-f]):" /dev/null
grep -iE "div_clk1|l1 |s2 " dbg/clk/clk_summary 2>/dev/null | head; umount dbg
d=/sys/bus/rpmsg/devices/remoteproc0:smd-edge.apr_audio_svc.-1.-1; echo rpmsg_chrdev > $d/driver_override; echo ${d##*/} > /sys/bus/rpmsg/drivers/rpmsg_chrdev/bind; sleep 1; ls $d/rpmsg
dmesg | grep -E "wcd|slim|clk" | grep -vE "avc|audit" | tail -28; cat $R/state; cut -d. -f1 /proc/uptime
