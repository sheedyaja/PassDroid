#!/bin/sh
# Builds libq20-ril.so (bb2droid q20-ril.c + qmi.c, Apache-2.0) and rild for the Passport phone (armeabi-v7a bionic,
# no NDK: headers in ~/passport-root/modem/inc, libraries pulled from the phone into phone/).
set -e
export PATH=/opt/homebrew/bin:/usr/local/bin:$PATH
command docker run --rm -v "$HOME/passport-root/ril":/r -v "$HOME/passport-root/modem":/mm:ro passport-kbuild:trixie bash -c '
set -e; cd /mm
F="--target=armv7a-linux-androideabi32 -march=armv7-a -mthumb -O2 -fPIC -nostdinc -isystem $(clang -print-resource-dir)/include -Iinc/bionic -isystem inc/uapi -isystem inc/uapi/asm-arm -isystem inc/auapi -Iinc -I/r/inc -I/r -Wall -Wextra -Wno-unused-parameter -Wno-macro-redefined -D__ANDROID_API__=31"
L="--target=armv7a-linux-androideabi32 -fuse-ld=lld -nostdlib -Wl,--hash-style=both -Wl,--allow-shlib-undefined"
clang $F -c /r/q20-ril.c -o /tmp/q20-ril.o
clang $F -c /r/qmi.c -o /tmp/qmi.o
clang $L -shared -Wl,-soname,libq20-ril.so /tmp/q20-ril.o /tmp/qmi.o /r/phone/liblog.so /r/phone/libc.so /r/phone/libdl.so -o /r/out/libq20-ril.so
clang $F -fPIE -c /r/rild.c -o /tmp/rild.o
clang $F -fPIE -c /r/start.c -o /tmp/start.o
clang $L -pie -Wl,--dynamic-linker=/system/bin/linker /tmp/rild.o /tmp/start.o /r/phone/libril.so /r/phone/liblog.so /r/phone/libdl.so /r/phone/libc.so -o /r/out/rild
cd /r/out; ls -l; sha256sum libq20-ril.so rild > SHA256SUMS
'
