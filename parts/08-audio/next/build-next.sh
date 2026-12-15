# Compile check of the draft card (next/) in its own folder /work/oot-snd-next. Never touches /work/linux or /work/build-*.
# Run: docker run --rm -v passport-kbuild:/work -v <repo>/parts/08-audio/next:/s passport-kbuild:trixie sh /s/build-next.sh
set -e; rm -rf /work/oot-snd-next; mkdir -p /work/oot-snd-next; cd /work/oot-snd-next
cp /s/passport-snd.c .; cp /work/oot-snd/passport-aprdt.c .
O=/work/build-snd; $O/scripts/dtc/dtc -q -I dts -O dtb -o apr.dtb /s/apr.dts
python3 -c "d=open('apr.dtb','rb').read(); open('aprdtb.h','w').write('static const unsigned char apr_dtb[] __aligned(8) = {'+','.join(map(str,d))+'};')"
echo 'obj-m := passport-snd.o passport-aprdt.o' > Makefile
make -s -C /work/linux O=$O M=$PWD ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 KBUILD_EXTRA_SYMBOLS= modules 2>&1 | grep -vE "MODULE_DESCRIPTION" | tail -30
modinfo -F vermagic passport-snd.ko; modinfo -F parm passport-snd.ko; ls -l *.ko
