# SPDX-License-Identifier: GPL-3.0-or-later
# Builds passport-snd.ko and passport-aprdt.ko from this folder, out of tree, against the SND_JACK-off kernel build
# (parts/08-audio/card/build-kernel-config.sh, /work/build-snd, release 7.3.8-passport-m3-ge82b94abbad0).
# Works in its own folder /work/oot-snd-tree; never edits /work/linux or /work/build-*.
# Run on the Mac:
#   docker run --rm -v passport-kbuild:/work -v "$PWD":/s -v <out>:/out passport-kbuild:trixie sh /s/build-modules.sh
# Then put both .ko files, with the other sound modules (see ../passport-sound.sh), into the build host's
# sound-modules/ folder for build/stage-inputs.sh (it replaces part 01's modules of the same name).
set -e
O=/work/build-snd
REL=7.3.8-passport-m3-ge82b94abbad0
W=/work/oot-snd-tree
rm -rf $W; mkdir -p $W; cd $W
cp /s/passport-snd.c /s/passport-aprdt.c .
$O/scripts/dtc/dtc -q -I dts -O dtb -o apr.dtb /s/apr.dts
python3 -c "d=open('apr.dtb','rb').read(); open('aprdtb.h','w').write('static const unsigned char apr_dtb[] __aligned(8) = {'+','.join(map(str,d))+'};')"
echo 'obj-m := passport-snd.o passport-aprdt.o' > Makefile
make -s -C /work/linux O=$O M=$PWD ARCH=arm LLVM=1 KERNELRELEASE=$REL modules 2>&1 | grep -v MODULE_DESCRIPTION || true
for f in passport-snd.ko passport-aprdt.ko; do
  [ "$(modinfo -F vermagic $f | cut -d' ' -f1)" = $REL ] || { echo "$f: wrong vermagic" >&2; exit 1; }
  llvm-strip --strip-debug $f -o /out/$f
done
modinfo -F parm /out/passport-snd.ko
ls -l /out/*.ko
