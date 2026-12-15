#!/bin/sh
# m1-install.sh (runs ON BB10 as root): swap in the M1 kernel (Android config + IPv6), keep a backup.
# Expects zImage-m1, initrd-m1.xz, linux-m1.dtb in /var/tmp/m1. Undo: sh /var/tmp/m1/m1-restore.sh
L=/var/rootdata/linux; B=$L/backup-v0.2; S=/var/tmp/m1; FW=1048576; KIT_INITRD=2119908
fail() { echo "m1-install: FAILED: $*"; exit 1; }
cd $L || fail "no $L"
set -- $(cksum initrd.xz); [ "$2" = $((FW + KIT_INITRD)) ] || [ -d $B ] || fail "initrd.xz is $2 bytes, not the v0.2 layout; stopping"
if [ ! -d $B ]; then
  mkdir $B && cp -p zImage initrd.xz linux.dtb sums.txt $B/ || fail "backup"
  echo "m1-install: backup in $B"
fi
dd if=$B/initrd.xz of=$S/fw.part bs=$FW count=1 2>/dev/null || fail "firmware part"
set -- $(cksum $S/fw.part); [ "$2" = $FW ] || fail "firmware part is $2 bytes"
cat $S/fw.part $S/initrd-m1.xz > $S/initrd.new || fail "join initrd"
cp $S/zImage-m1 zImage && cp $S/initrd.new initrd.xz && cp $S/linux-m1.dtb linux.dtb || fail "copy"
while read -r sum size name; do cksum "$name"; done < $B/sums.txt > sums.txt.new && mv sums.txt.new sums.txt || fail "sums"
rm -f $S/fw.part $S/initrd.new
echo "m1-install: done"; cat sums.txt
