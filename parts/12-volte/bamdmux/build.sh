#!/bin/sh
# Builds passport-bamdmux.ko out of tree against /work/build-m3 (read only) in Docker, with W=1.
# Usage (on the Mac): sh ~/passport-root/bamdmux/build.sh
set -e
export PATH=/opt/homebrew/bin:/usr/local/bin:$PATH
B=$HOME/passport-root/bamdmux
command docker run --rm -v passport-kbuild:/work -v "$B":/m passport-kbuild:trixie bash -c '
set -e
rm -rf /tmp/k && mkdir /tmp/k && cp /m/passport-bamdmux.c /m/Kbuild /tmp/k/
make -C /work/linux O=/work/build-m3 M=/tmp/k ARCH=arm LLVM=1 W=1 modules 2>&1 | tee /tmp/k/build.log | grep -E "error|warning|LD|MODPOST" || true
if grep -q -E "error|warning" /tmp/k/build.log; then echo "BUILD HAS ERRORS OR WARNINGS"; exit 1; fi
cp /tmp/k/passport-bamdmux.ko /m/
cd /m; modinfo passport-bamdmux.ko | grep -E "vermagic|depends|parm"; sha256sum passport-bamdmux.ko passport-bamdmux.c > SHA256SUMS; cksum passport-bamdmux.ko
'
