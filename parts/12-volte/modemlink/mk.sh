set -e; cd /m
F="--target=armv7a-linux-androideabi32 -march=armv7-a -mthumb -O2 -fPIE -nostdinc -isystem $(clang -print-resource-dir)/include -Iinc/bionic -isystem inc/uapi -isystem inc/uapi/asm-arm -isystem inc/auapi -Iinc -Wall -Wno-macro-redefined"
clang $F -c qrtrls.c -o qrtrls.o
clang --target=armv7a-linux-androideabi32 -fuse-ld=lld -nostdlib -pie -Wl,--dynamic-linker=/system/bin/linker -Wl,--hash-style=both qrtrls.o lib/libc.so -o qrtrls -Wl,--allow-shlib-undefined
cp -r /m /tmp/k; make -C /work/linux O=/work/build-m3 M=/tmp/k ARCH=arm LLVM=1 modules 2>&1 | grep -E "error|warning|LD"; cp /tmp/k/passport-modemlink.ko /m/
ls -l qrtrls passport-modemlink.ko
