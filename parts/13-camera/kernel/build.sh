#!/bin/bash
# build.sh (runs in passport-kbuild:trixie, after prep.sh): the camera modules for the RUNNING kernel.
# Sources: copies from /work/linux-camk (a snapshot of /work/linux) + /h/src. Output: /h/out.
set -euo pipefail
S=/work/linux-camk B=/work/build-camk W=/work/camk-src
KR=7.3.8-passport-m3-ge82b94abbad0
rm -rf $W; mkdir -p $W
cp -r $S/drivers/media/mc $W/mc
cp -r $S/drivers/media/v4l2-core $W/v4l2-core
cp -r $S/drivers/media/common/videobuf2 $W/videobuf2
cp -r $S/drivers/media/platform/qcom/camss $W/camss
mkdir -p $W/cci; cp $S/drivers/i2c/busses/i2c-qcom-cci.c $W/cci/; printf 'obj-m := i2c-qcom-cci.o\n' > $W/cci/Makefile
cp -r /h/src/imx135 /h/src/camdt /h/src/camfix /h/src/Kbuild $W/
python3 -I /h/src/patch-camss.py $W/camss
cd $W/camdt
for n in core rear; do
  cpp -nostdinc -undef -x assembler-with-cpp -I. -I$S/include -I$S/scripts/dtc/include-prefixes $n.dts -o $n.pp.dts
  # The blob alone cannot see live phandles: those checks run on the merged tree below.
  $B/scripts/dtc/dtc -I dts -O dtb -W no-clocks_property -W no-gpios_property \
    -W no-interrupts_extended_property -W no-power_domains_property -W no-reg_format \
    -W no-unit_address_vs_reg -o $n.dtb $n.pp.dts 2>&1 | sed "s/^/dtc $n: /"
  python3 -I -c "import sys; d=open('$n.dtb','rb').read(); open('${n}_dtb.h','w').write('static const unsigned char camdt_dtb[] __aligned(8) = {'+','.join(map(str,d))+'};\n')"
done
# Full check: blob nodes merged into the decompiled running dtb (a.dts), all dtc warnings on;
# only warnings that a.dts alone does not give are shown.
$B/scripts/dtc/dtc -I dts -O dtb -o /dev/null /h/live/a.dts 2> base.warn || true
python3 -I mkcheck.py core.pp.dts /h/live/a.dts live-core.dts
python3 -I mkcheck.py rear.pp.dts live-core.dts live-rear.dts
$B/scripts/dtc/dtc -I dts -O dtb -o live-rear.dtb live-rear.dts 2> rear.warn || { cat rear.warn; exit 1; }
# "cell N is not a phandle reference" comes with every numeric phandle (a.dts has 276 of them);
# a phandle that does not resolve gives "Could not get phandle node", which is NOT filtered.
f() { sed 's/^[^:]*:[0-9.-]*: //' "$1" | grep -v 'is not a phandle reference' | sort -u; }
f base.warn > b.s; f rear.warn > r.s
echo "merged-tree check: $(grep -c . rear.warn) dtc lines, $(comm -13 b.s r.s | wc -l) new warnings"; comm -13 b.s r.s | sed 's/^/NEW: /'
cd $W
VB="CONFIG_VIDEOBUF2_CORE=m CONFIG_VIDEOBUF2_V4L2=m CONFIG_VIDEOBUF2_MEMOPS=m CONFIG_VIDEOBUF2_DMA_CONTIG=m CONFIG_VIDEOBUF2_DMA_SG=m"
make -C $S O=$B M=$W ARCH=arm LLVM=1 W=1 KERNELRELEASE=$KR \
  $VB CONFIG_VIDEO_QCOM_CAMSS=m CONFIG_V4L2_CCI=m \
  KCFLAGS="-DCONFIG_V4L2_CCI_I2C_MODULE=1" -j8 modules 2>&1 | tee /h/logs/build.log | grep -E "warning|error|WARNING|ERROR" || true
rm -rf /h/out/*; mkdir -p /h/out/dt
cp $W/camdt/core.pp.dts $W/camdt/rear.pp.dts $W/camdt/live-rear.dts $W/camdt/core.dtb $W/camdt/rear.dtb /h/out/dt/
for f in $(find $W -name '*.ko' | sort); do llvm-strip --strip-debug $f -o /h/out/$(basename $f); done
cd /h/out
for f in *.ko; do printf '%-28s %s | %s\n' $f "$(modinfo -F vermagic $f)" "$(modinfo -F depends $f)"; done
sha256sum *.ko dt/* > SHA256SUMS
