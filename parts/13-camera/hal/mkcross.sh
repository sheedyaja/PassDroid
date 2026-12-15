#!/bin/bash
# Writes /h/cross.ini from env.sh.
. /h/env.sh
L=$S/l; LCXX=$S/prebuilts/ndk/current/sources/cxx-stl/llvm-libc++/libs/armeabi-v7a
q() { local o="[" a; for a in $1; do o="$o'$a', "; done; echo "${o%, }]"; }
# Android-style sysroot for the clang driver: it then picks crtbegin_so/crtbegin_dynamic itself.
SR=/tmp/sr; D=$SR/usr/lib/arm-linux-androideabi/31; mkdir -p $D
for f in $L/*; do ln -sf $f $D/; done
# The driver links <resource>/lib/linux/libclang_rt.builtins-arm-android.a; Debian has none. Bionic libc.so
# exports the __aeabi helpers, so only emutls is needed there.
mkdir -p $RES/lib/linux && cp $P/lib/libemutls.a $RES/lib/linux/libclang_rt.builtins-arm-android.a
LD="$TGT --sysroot=$SR -L$D -fuse-ld=lld -nostdlib++ --rtlib=compiler-rt --unwindlib=none -Wl,--hash-style=both -Wl,-z,defs"
cat > /h/cross.ini <<E2
[binaries]
c = 'clang'
cpp = 'clang++'
ar = 'llvm-ar'
strip = 'llvm-strip'
pkg-config = 'pkg-config'

[properties]
pkg_config_libdir = '$P/lib/pkgconfig'
needs_exe_wrapper = true

[built-in options]
c_args = $(q "$CFLAGS")
cpp_args = $(q "$CXXFLAGS")
c_link_args = $(q "$LD -llog")
cpp_link_args = $(q "$LD -lc++_shared -llog")

[host_machine]
system = 'android'
cpu_family = 'arm'
cpu = 'armv7a'
endian = 'little'
E2
