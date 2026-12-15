# Shared compiler flags for the armv7 Android (API 31) cross build. Sourced inside passport-camhal:trixie with /h = ~/passport-root/libcamera.
S=/h/sysroot
RES=$(clang -print-resource-dir)
TGT="--target=armv7a-linux-androideabi31 -march=armv7-a -mfpu=neon -mfloat-abi=softfp -mthumb -fPIC"
CINC="-nostdlibinc -isystem $S/bionic/libc/include -isystem $S/bionic/libc/kernel/uapi -isystem $S/bionic/libc/kernel/uapi/asm-arm -isystem $S/bionic/libc/kernel/android/uapi -isystem $S/system/logging/liblog/include -isystem $S/system/core/libcutils/include -isystem $S/hardware/libhardware/include"
CXXINC="-nostdinc++ -isystem $S/prebuilts/ndk/current/sources/cxx-stl/llvm-libc++/include -isystem $S/prebuilts/ndk/current/sources/cxx-stl/llvm-libc++abi/include"
CFLAGS="$TGT $CINC -O2"
CXXFLAGS="$TGT $CXXINC $CINC -O2 -DLIBCAMERA_OLD_LIBYUV"
P=/h/prefix
