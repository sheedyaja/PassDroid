set -e; cd /work/linux; O=/work/build-snd; sed -i '/select SND_DYNAMIC_MINORS/d' sound/soc/Kconfig
./scripts/config --file $O/.config -d SND_DYNAMIC_MINORS; make -s ARCH=arm LLVM=1 O=$O olddefconfig; grep -E "SND_JACK|SND_DYNAMIC" $O/.config
make -s -j8 ARCH=arm LLVM=1 O=$O KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 vmlinux modules > /b/q2.log 2>&1 || { tail -20 /b/q2.log; exit 1; }
awk '$3=="vmlinux"{print $1,$2}' /work/build-m3/Module.symvers | sort -k2 > /tmp/a; awk '$3=="vmlinux"{print $1,$2}' $O/Module.symvers | sort -k2 > /tmp/b2; diff /tmp/a /tmp/b2 || true
mv /b/snd/sndload.sh /b/; bash /b/q4.sh > /tmp/l; tail -2 /tmp/l; mv /b/sndload.sh /b/snd/
