# SPDX-License-Identifier: GPL-3.0-or-later
# BlackBerry Passport rear camera start (part 13), run once per boot by init.passport.camera.rc after boot
# completed, only when persist.vendor.passport.camera=1. The same steps as the boot-42 loader
# (camera-k/step/phone-step.sh "bboot"), with the clean modules from /vendor/lib/modules.
#
# Needs (stage-inputs.sh camera-modules/, built by parts/13-camera/kernel/build.sh, same release as the kernel):
#   mc v4l2-dv-timings videodev v4l2-async v4l2-fwnode v4l2-cci videobuf2-common videobuf2-memops videobuf2-v4l2
#   videobuf2-dma-contig videobuf2-dma-sg passport-camdt-core passport-camdt-rear passport-camfix i2c-qcom-cci
#   qcom-camss imx135
# The camdt modules add the camera nodes to the live device tree at run time, so the boot dtb stays as it is.
# imx135 gets allow_power=1: only then does it drive the camera supply GPIOs 23 and 27 (power is on only while
# the sensor streams or probes). GPIO 26 is never touched. NEVER run this twice in one boot: module reloads were
# tested only by hand, with the stack idle.
L=/vendor/lib/modules
log() { echo "passport-camera: $*" > /dev/kmsg; }

[ -e /sys/bus/i2c/drivers/imx135/4-0010 ] && { log "camera already up, nothing done"; setprop vendor.passport.camera.up 1; exit 0; }
[ -e /sys/module/qcom_camss ] && { log "modules already loaded without the sensor: not reloading"; exit 1; }
for m in passport-camdt-core passport-camdt-rear passport-camfix qcom-camss imx135; do
  [ -f $L/$m.ko ] || { log "module $m.ko missing: camera stays off"; exit 1; }
done

i() { [ -d /sys/module/$(echo $1 | tr - _) ] && return 0; insmod $L/$1.ko ${2:+"$2"} || { log "FAIL $1"; exit 1; }; }

for m in mc v4l2-dv-timings videodev v4l2-async v4l2-fwnode v4l2-cci videobuf2-common videobuf2-memops \
         videobuf2-v4l2 videobuf2-dma-contig videobuf2-dma-sg passport-camdt-core passport-camdt-rear \
         passport-camfix i2c-qcom-cci qcom-camss; do
  i $m
done
i imx135 allow_power=1
# The sensor can probe before the camdt pin-state fix is seen: ask again (boot 42 needed this once in a while).
for n in 1 2 3; do
  [ -e /sys/bus/i2c/drivers/imx135/4-0010 ] && break
  echo 4-0010 > /sys/bus/i2c/drivers_probe; sleep 2
done
[ -e /sys/bus/i2c/drivers/imx135/4-0010 ] || { log "IMX135 did not probe: camera stays off"; exit 1; }
log "rear camera up: $(ls /dev/media* /dev/video* 2>/dev/null | tr '\n' ' ')"
setprop vendor.passport.camera.up 1
