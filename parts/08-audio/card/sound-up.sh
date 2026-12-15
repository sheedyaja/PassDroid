# One-shot sound start for a fresh Android boot. Never reloads: run once per boot.
S=/data/local/tmp/slim; N=/data/local/tmp/snd; R=/sys/class/remoteproc/remoteproc0; Q=/sys/module/passport_snd/parameters
[ -e /proc/asound/card0 ] && { echo ALREADY; exit 0; }
sh /data/local/tmp/nopanic.sh | tail -1
for p in /sys/devices/system/cpu/cpufreq/policy*; do echo 1497600 > $p/scaling_max_freq; done
i() { [ -d /sys/module/$(basename $1 .ko | tr - _) ] || { echo "SND: insmod $1" > /dev/kmsg; insmod $1 || { echo "FAIL $1"; exit 1; }; }; }
i $S/passport-adspon.ko; sleep 2
mount -o remount,rw /mnt/vendor/passport-fw; cp $S/dsp2.mbn /mnt/vendor/passport-fw/adsp.mdt
for m in /vendor/lib/modules/qrtr-smd.ko /vendor/lib/modules/pdr_interface.ko $S/slimbus.ko; do i $m; done
for m in snd-timer snd-pcm snd-compress snd-soc-core apr snd-q6dsp-common q6core q6afe q6afe-dai q6adm q6routing q6asm q6asm-dai passport-snd; do i $N/$m.ko; done
i $S/passport-slimdt.ko; i $S/slim-qcom-ngd-ctrl.ko
# first ADSP start clears BB10's stale channel states, the second one is the real one
echo start > $R/state; sleep 12; echo stop > $R/state; sleep 2
i $N/passport-aprdt.ko
devmem 0xfd5113f4 4 0x0; sleep 0.05; devmem 0xfd5113f4 4 0x2; sleep 0.05
echo "clk 1" > $Q/cmd; echo start > $R/state; sleep 6
echo 1 > $Q/card; sleep 2; cat /proc/asound/cards; cat $R/state; dmesg | grep -vE "avc|audit|healthd|logd:|init:|of_node" | tail -14; cut -d. -f1 /proc/uptime
