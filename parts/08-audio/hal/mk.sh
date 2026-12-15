set -e; cd /h
F="--target=armv7a-linux-androideabi32 -march=armv7-a -mfpu=neon -mthumb -O2 -fPIC -nostdinc -isystem $(clang -print-resource-dir)/include -Iinc/bionic -isystem inc/uapi -isystem inc/uapi/asm-arm -isystem inc/auapi -Iinc -Wall -Wno-unused-parameter -Wno-unused-function -Wno-macro-redefined"
clang $F -c audio_hw.c -o audio_hw.o 2>&1 | grep -E "error|warning" | head -20
clang --target=armv7a-linux-androideabi32 -fuse-ld=lld -nostdlib -shared -Wl,-soname,audio.primary.passport.so -Wl,--hash-style=both -Wl,-z,defs audio_hw.o lib/libtinyalsa.so lib/liblog.so lib/libc.so lib/libm.so lib/libdl.so -o audio.primary.passport.so -Wl,--allow-shlib-undefined
clang $F -fPIE -c wav.c -o wav.o 2>&1 | grep -E "error|warning: (impl|incomp)" | head
clang --target=armv7a-linux-androideabi32 -fuse-ld=lld -nostdlib -pie -Wl,--dynamic-linker=/system/bin/linker -Wl,--hash-style=both wav.o lib/libtinyalsa.so lib/libc.so -o wavtest -Wl,--allow-shlib-undefined
llvm-readelf -d audio.primary.passport.so | grep -E "NEEDED|SONAME|TEXTREL"; llvm-nm -D audio.primary.passport.so | grep -E " U | D | R |HMI"; ls -l *.so wavtest
