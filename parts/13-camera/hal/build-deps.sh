#!/bin/bash
# Static libjpeg, libexif, libyuv for the libcamera Android HAL, from the Lineage 19.1 tree's own sources.
set -e
. /h/env.sh
rm -rf /tmp/o $P; mkdir -p /tmp/o/jpeg /tmp/o/exif /tmp/o/yuv $P/lib/pkgconfig $P/include
E=$S/external
# libjpeg-turbo (no SIMD: jsimd_none.c)
cd $E/libjpeg-turbo
for f in jaricom jcapimin jcapistd jcarith jccoefct jccolor jcdctmgr jchuff jcicc jcinit jcmainct jcmarker jcmaster jcomapi jcparam jcphuff jcprepct jcsample jctrans jdapimin jdapistd jdarith jdatadst jdatasrc jdcoefct jdcolor jddctmgr jdhuff jdicc jdinput jdmainct jdmarker jdmaster jdmerge jdphuff jdpostct jdsample jdtrans jerror jfdctflt jfdctfst jfdctint jidctflt jidctfst jidctint jidctred jmemmgr jmemnobs jpeg_nbits_table jquant1 jquant2 jutils jsimd_none; do
  clang $CFLAGS -DNO_GETENV -I. -c $f.c -o /tmp/o/jpeg/$f.o; done
llvm-ar rcs $P/lib/libjpeg.a /tmp/o/jpeg/*.o
cp jpeglib.h jconfig.h jmorecfg.h jerror.h $P/include/
# libexif
cd $E/libexif
for f in libexif/*.c; do o=/tmp/o/exif/$(echo $f | tr / _).o; clang $CFLAGS -I. -DGETTEXT_PACKAGE=\"libexif\" -Wno-everything -c $f -o $o; done
llvm-ar rcs $P/lib/libexif.a /tmp/o/exif/*.o
mkdir -p $P/include/libexif; cp libexif/*.h $P/include/libexif/
# libyuv (armv7 NEON, no jpeg)
cd $E/libyuv/files
for f in source/*.cc; do case $f in *neon64*|*mmi*|*msa*|*lsx*|*lasx*|*jpeg*|*rvv*|*sme*|*sve*) continue;; esac
  clang++ $CXXFLAGS -std=c++17 -Iinclude -c $f -o /tmp/o/yuv/$(basename $f .cc).o; done
llvm-ar rcs $P/lib/libyuv.a /tmp/o/yuv/*.o
cp -r include/* $P/include/
for n in libjpeg:jpeg libexif:exif libyuv:yuv; do pc=${n%%:*}; l=${n##*:}
  printf 'prefix=%s\nName: %s\nDescription: %s\nVersion: 99\nLibs: -L%s/lib -l%s\nCflags: -I%s/include\n' $P $pc $pc $P $l $P > $P/lib/pkgconfig/$pc.pc; done
ls -l $P/lib/*.a | awk '{print $5, $9}'
# __emutls_get_address for NDK r23 libc++ (no Android compiler-rt in Debian clang)
clang $CFLAGS -c /h/rt/emutls.c -o /tmp/o/emutls.o && llvm-ar rcs $P/lib/libemutls.a /tmp/o/emutls.o
# libhardware (hw_get_module for the gralloc module) from the image's /system/lib
printf 'Name: libhardware\nDescription: libhardware\nVersion: 99\nLibs: -L%s -lhardware\nCflags:\n' $S/l > $P/lib/pkgconfig/libhardware.pc
