set -e; rm -rf /work/build-m3w; mkdir /work/build-m3w; cp /work/build-m3/.config /work/build-m3w/
cd /work/build-m3w; /work/linux/scripts/config --file .config -m WWAN -m QCOM_BAM_DMUX
make -C /work/linux O=/work/build-m3w ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 olddefconfig >/dev/null
diff <(grep -v "^#" /work/build-m3/.config | sort) <(grep -v "^#" .config | sort) || true
make -C /work/linux O=/work/build-m3w ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 -j8 modules_prepare >/dev/null 2>&1
cp /work/build-m3/Module.symvers .
make -C /work/linux O=/work/build-m3w ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 -j8 M=drivers/net/wwan modules 2>&1 | grep -E "error|warning|LD" 
mkdir -p /m/wwan; cp drivers/net/wwan/wwan.ko drivers/net/wwan/qcom_bam_dmux.ko /m/wwan/ 2>/dev/null || find . -name "*.ko" -path "*wwan*" -exec cp {} /m/wwan/ \;
for k in /m/wwan/*.ko; do modinfo $k | grep -E "^vermagic|^depends"; done
