set -e; mkdir -p /work/oot-snd; cd /work/oot-snd; cp /s/passport-snd.c /s/passport-aprdt.c /s/passport-adspon.c .
O=/work/build-snd; $O/scripts/dtc/dtc -q -I dts -O dtb -o apr.dtb /s/apr.dts
python3 -c "d=open('apr.dtb','rb').read(); open('aprdtb.h','w').write('static const unsigned char apr_dtb[] __aligned(8) = {'+','.join(map(str,d))+'};')"
echo 'obj-m := passport-snd.o passport-aprdt.o passport-adspon.o' > Makefile
cp /work/oot-slim/Module.symvers . 2>/dev/null || true
make -s -C /work/linux O=$O M=$PWD ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 KBUILD_EXTRA_SYMBOLS= modules 2>&1 | grep -vE "MODULE_DESCRIPTION" | tail -30
rm -rf /b/snd; mkdir -p /b/snd
for f in *.ko $O/sound/core/snd-timer.ko $O/sound/core/snd-pcm.ko $O/sound/core/snd-compress.ko $O/sound/soc/snd-soc-core.ko $O/drivers/soc/qcom/apr.ko $O/sound/soc/qcom/qdsp6/{snd-q6dsp-common,q6core,q6afe,q6afe-dai,q6adm,q6routing,q6asm,q6asm-dai}.ko; do llvm-strip --strip-debug $f -o /b/snd/$(basename $f); modinfo -F depends $f | sed "s|^|$(basename $f): |"; done
modinfo -F vermagic /b/snd/snd-pcm.ko; nm /b/snd/snd-soc-core.ko | grep -c "U snd_jack" || true; ls -la /b/snd | awk '{s+=$5} END{print s}'
