cd ~/passport-root/audio/slim && command docker run --rm -v passport-kbuild:/work -v "$PWD:/h" passport-kbuild:trixie sh -c 'set -e
mkdir -p /work/oot-slim; cd /work/oot-slim; cp /work/linux/drivers/slimbus/*.[ch] .; cp /h/*.c /h/Makefile .
python3 - <<"P"
p="qcom-ngd-ctrl.c"; s=open(p).read()
def r(a,b):
    global s
    assert s.count(a)==1,(a,s.count(a)); s=s.replace(a,b)
r("	laddr = readl_relaxed(ngd->base + NGD_STATUS);\n","	laddr = readl_relaxed(ngd->base + NGD_STATUS);\n	dev_info(ctrl->dev, \"ver %x status %x cfg %x rxmsgq %x\\n\", ctrl->ver, laddr, readl_relaxed(ngd->base), readl_relaxed(ngd->base + NGD_RX_MSGQ_CFG));\n")
r("msecs_to_jiffies(MSEC_PER_SEC))) {","msecs_to_jiffies(10 * MSEC_PER_SEC))) {")
open(p,"w").write(s)
P
/work/build-m3/scripts/dtc/dtc -I dts -O dtb -o slim.dtb /h/slim.dts
python3 -c "d=open(\"slim.dtb\",\"rb\").read(); open(\"slimdtb.h\",\"w\").write(\"static const unsigned char slim_dtb[] __aligned(8) = {\"+\",\".join(map(str,d))+\"};\")"
make -s -j8 -C /work/linux O=/work/build-m3 M=$PWD ARCH=arm LLVM=1 LOCALVERSION=-m3 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 modules 2>&1 | tail -30
for f in *.ko; do llvm-strip --strip-debug $f -o /h/$f; modinfo /h/$f | grep -E "vermagic|depends"; done; ls -la /h/*.ko'
