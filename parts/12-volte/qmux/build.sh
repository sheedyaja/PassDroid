#!/bin/sh
# Builds passport-qmux.ko (out of tree against /work/build-m3) and the bionic executables smdsnap
# and qmuxq (no NDK: headers and libc.so from ~/passport-root/modem, custom _start), in Docker.
# Usage (on the Mac): sh ~/passport-root/qmux/build.sh
set -e
export PATH=/opt/homebrew/bin:/usr/local/bin:$PATH
Q=$HOME/passport-root/qmux; M=$HOME/passport-root/modem
command docker run --rm -v passport-kbuild:/work -v "$Q":/m -v "$M":/mm:ro passport-kbuild:trixie bash -c '
set -e
rm -rf /tmp/k && mkdir /tmp/k && cp /m/passport-qmux.c /m/Kbuild /tmp/k/
make -C /work/linux O=/work/build-m3 M=/tmp/k ARCH=arm LLVM=1 W=1 modules 2>&1 | grep -E "error|warning|LD" || true
cp /tmp/k/passport-qmux.ko /m/
cd /mm
F="--target=armv7a-linux-androideabi32 -march=armv7-a -mthumb -O2 -fPIE -nostdinc -isystem $(clang -print-resource-dir)/include -Iinc/bionic -isystem inc/uapi -isystem inc/uapi/asm-arm -isystem inc/auapi -Iinc -Wall -Wextra -Wno-macro-redefined -Wno-unused-parameter"
for p in smdsnap qmuxq radio; do
  clang $F -c /m/$p.c -o /tmp/$p.o
  clang --target=armv7a-linux-androideabi32 -fuse-ld=lld -nostdlib -pie -Wl,--dynamic-linker=/system/bin/linker -Wl,--hash-style=both /tmp/$p.o lib/libc.so -o /m/$p -Wl,--allow-shlib-undefined
done
cd /m; ls -l passport-qmux.ko smdsnap qmuxq radio; sha256sum passport-qmux.ko smdsnap qmuxq radio > SHA256SUMS
'
