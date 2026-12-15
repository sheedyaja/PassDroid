cd /data/local/tmp/snd; R=/sys/class/remoteproc/remoteproc0
i() { [ -d /sys/module/$(basename $1 .ko | tr - _) ] && return; echo "SND: insmod $1" > /dev/kmsg; insmod $1 || echo "FAIL $1"; }
[ "$(cat $R/state)" = offline ] || { echo stop > $R/state; sleep 2; }
rmmod passport_wcd 2>/dev/null
for m in snd-timer snd-pcm snd-compress snd-soc-core apr snd-q6dsp-common q6core q6afe q6afe-dai q6adm q6routing q6asm q6asm-dai passport-snd passport-aprdt; do i $m.ko; done
devmem 0xfd5113f4 4 0x0; sleep 0.05; devmem 0xfd5113f4 4 0x2; sleep 0.05
echo "clk 1" > /sys/module/passport_snd/parameters/cmd
echo start > $R/state; sleep 5
echo 1 > /sys/module/passport_snd/parameters/card || echo CARDFAIL
sleep 2; cat /proc/asound/cards /proc/asound/pcm; ls /dev/snd; cat $R/state
