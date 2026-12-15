# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport sound start (part 08), run once per boot by init.passport.sound.rc after boot completed,
# only when persist.vendor.passport.sound=1. The same steps as the boot-35 loader (/data/local/tmp/snd/sound-boot.sh +
# sndload.sh), with the modules from /vendor/lib/modules. NEVER run it twice in one boot: reloading the sound modules
# hung the phone (boot 25) and left the codec's SLIMbus port closed and silent.
#
# Needs (all staged as out-of-tree modules into vendor/passport-kernel/modules, parts/08-audio/BUILD-MODULES.md):
#   passport-adspon slimbus slim-qcom-ngd-ctrl passport-slimdt passport-aprdt passport-snd
#   snd-timer snd-pcm snd-compress snd-soc-core apr snd-q6dsp-common q6core q6afe q6afe-dai q6adm q6routing q6asm
#   q6asm-dai (from the SND_JACK-off build, same release), and qrtr-smd pdr_interface (part 01's build).
# And the ADSP firmware dsp2.mbn from the user's own BB10 (never in an image, AGENTS.md rule 5), from the first of:
#   /mnt/vendor/passport-fat/passport-firmware/dsp2.mbn   (card FAT, the BB10-side installer's folder)
#   /data/vendor/passport-audio/dsp2.mbn
#   /data/local/tmp/slim/dsp2.mbn                         (where the bring-up kept it)
# Level caps are in passport-snd.ko (line-out gain never above BB10's 0x24, earpiece at most -20 dB); nothing here
# raises a level. The only hardware write outside the modules is the codec reset pulse on TLMM GPIO 63, which BB10's
# own library uses for the codec (parts/08-audio/PLAN.md, stage 2).
L=/vendor/lib/modules
R=/sys/class/remoteproc/remoteproc0
Q=/sys/module/passport_snd/parameters
FW=/mnt/vendor/passport-fw
log() { echo "passport-sound: $*" > /dev/kmsg; }

[ -e /proc/asound/card0 ] && { log "card already up, nothing done"; exit 0; }
[ -e /sys/module/passport_snd ] && { log "modules already loaded without a card: not reloading"; exit 1; }
for f in /mnt/vendor/passport-fat/passport-firmware/dsp2.mbn /data/vendor/passport-audio/dsp2.mbn /data/local/tmp/slim/dsp2.mbn; do
  [ -s "$f" ] && { DSP=$f; break; }
done
[ -n "$DSP" ] || { log "no dsp2.mbn (ADSP firmware from BB10): sound stays off"; exit 1; }
for m in passport-adspon slimbus slim-qcom-ngd-ctrl passport-slimdt passport-aprdt passport-snd snd-soc-core q6asm-dai; do
  [ -f $L/$m.ko ] || { log "module $m.ko missing: sound stays off"; exit 1; }
done

i() { [ -d /sys/module/$(echo $1 | tr - _) ] && return 0; log "insmod $1"; insmod $L/$1.ko || { log "FAIL $1"; exit 1; }; }

# The ADSP node is added at run time, so the boot dtb stays safe.dtb (resets on 2026-12-11 began with it in the dtb).
i passport-adspon; sleep 2
mount -o remount,rw $FW && cp "$DSP" $FW/adsp.mdt; mount -o remount,ro $FW
[ -s $FW/adsp.mdt ] || { log "could not place adsp.mdt in $FW"; exit 1; }
for m in qrtr-smd pdr_interface slimbus snd-timer snd-pcm snd-compress snd-soc-core apr snd-q6dsp-common q6core q6afe \
         q6afe-dai q6adm q6routing q6asm q6asm-dai passport-snd passport-slimdt slim-qcom-ngd-ctrl; do
  i $m
done
# The first ADSP start clears the channel states BB10 left behind; the second one is the real one.
echo start > $R/state; sleep 12; echo stop > $R/state; sleep 2
i passport-aprdt
# Codec reset pulse, TLMM GPIO 63 (low, then high).
devmem 0xfd5113f4 4 0x0; sleep 0.05; devmem 0xfd5113f4 4 0x2; sleep 0.05
echo "clk 1" > $Q/cmd
echo start > $R/state; sleep 6
echo 1 > $Q/card || { log "card registration failed"; exit 1; }
sleep 2
# Handset mic gain: 14 of 19 (boot 35: speech near the mic at -19 dBFS peak, no clipping; 19 clipped).
echo 14 > $Q/adc4_gain
# The audio HAL (group audio) may switch the output route and set the call volume; the driver keeps the caps.
# ear_ok stays root-only: the earpiece is off until someone enables it by hand.
for p in route ear_dvol_db; do chown root:audio $Q/$p; chmod 0664 $Q/$p; done
log "card up: $(cat /proc/asound/cards | head -1)"
