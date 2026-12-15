#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# build.sh: host test, ARM program (clang + lld from the passport-kbuild image), boot-helper.bar. No BlackBerry NDK.
set -eo pipefail
cd "$(dirname "$0")"; mkdir -p out
python3 mkassets.py out/assets.h
cc -Iout -std=gnu11 -w -DHOST_TEST -o out/host-test host-test.c; (cd out && ./host-test)
python3 -I mkicon.py out/icon.png
rm -rf "$HOME/.boothelper"; mkdir "$HOME/.boothelper"; cp app.c out/assets.h start_min.S link.ld "$HOME/.boothelper"
docker run --rm -v "$HOME/.boothelper:/w" -w /w passport-kbuild:trixie sh -ec '
T="--target=armv7-linux-gnueabi -marm -mfloat-abi=soft -mhwdiv=arm,thumb"
clang $T -std=gnu11 -O2 -fPIE -ffreestanding -nostdinc -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-stack-protector -Wall -c app.c
clang $T -c start_min.S
stub() { so=$1; shift; { echo .text; for f; do echo ".globl $f"; echo ".type $f,%function"; echo "$f: bx lr"; done; } > s.s; clang $T -c s.s -o s.o; ld.lld -shared -soname $so --hash-style=sysv -o $so s.o; }
stub libscreen.so.1 screen_create_context screen_create_window screen_set_window_property_iv screen_set_window_property_pv screen_get_window_property_pv screen_get_context_property_iv screen_get_context_property_pv screen_get_display_property_iv screen_create_window_buffers screen_get_buffer_property_pv screen_get_buffer_property_iv screen_post_window screen_get_event_property_iv screen_destroy_window screen_destroy_context
stub libbps.so.3 bps_initialize bps_shutdown navigator_request_events navigator_get_domain screen_request_events screen_stop_events screen_get_domain bps_get_event bps_event_get_domain bps_event_get_code screen_event_get_event
stub libc.so.3 _init_libc exit open read write close unlink access snprintf strlen strstr strcmp time memset memcpy
ld.lld -pie -z now -z norelro -z nognustack -z max-page-size=4096 --hash-style=sysv --no-rosegment --no-eh-frame-hdr --no-undefined -T link.ld -dynamic-linker /usr/lib/ldqnx.so.2 -e _start -o launcher start_min.o app.o libscreen.so.1 libbps.so.3 libc.so.3
llvm-readelf -hldrW launcher'
cp "$HOME/.boothelper/launcher" out/launcher
python3 -I mkbar.py
