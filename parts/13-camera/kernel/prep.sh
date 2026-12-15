#!/bin/sh
# prep.sh (runs in passport-kbuild:trixie): snapshot of /work/linux (read only) and a module-only
# build dir for the RUNNING kernel (build-m3, zImage-5). /work/linux and /work/build-m3 are not changed.
set -eu
S=/work/linux-camk B=/work/build-camk
KR=7.3.8-passport-m3-ge82b94abbad0
if [ ! -f $S/Makefile ]; then
  mkdir -p $S
  (cd /work/linux && tar --exclude=./.git -cf - .) | (cd $S && tar -xf -)
fi
rm -rf $B; mkdir -p $B
cp /work/build-m3/.config $B/.config
cp /work/build-m3/Module.symvers $B/Module.symvers
cd $S
C="scripts/config --file $B/.config"
$C -m MEDIA_SUPPORT -e MEDIA_SUPPORT_FILTER -e MEDIA_SUBDRV_AUTOSELECT \
   -e MEDIA_CAMERA_SUPPORT -e MEDIA_PLATFORM_SUPPORT \
   -d MEDIA_ANALOG_TV_SUPPORT -d MEDIA_DIGITAL_TV_SUPPORT -d MEDIA_RADIO_SUPPORT \
   -d MEDIA_SDR_SUPPORT -d MEDIA_TEST_SUPPORT -d MEDIA_USB_SUPPORT -d MEDIA_PCI_SUPPORT \
   -e MEDIA_CONTROLLER -m VIDEO_DEV -e VIDEO_V4L2_SUBDEV_API -e V4L_PLATFORM_DRIVERS \
   -e VIDEO_CAMERA_SENSOR -m VIDEO_QCOM_CAMSS -m I2C_QCOM_CCI -m V4L2_CCI_I2C
make -s O=$B ARCH=arm LLVM=1 olddefconfig
# what changed against the running kernel's config: must be media/v4l2/vb2/cci only
diff <(grep '^CONFIG' /work/build-m3/.config | sort) <(grep '^CONFIG' $B/.config | sort) || true
make -s O=$B ARCH=arm LLVM=1 KERNELRELEASE=$KR modules_prepare
cat $B/include/config/kernel.release
