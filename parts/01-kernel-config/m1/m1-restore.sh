#!/bin/sh
# m1-restore.sh (runs ON BB10 as root): put back the v0.2 kernel, initrd, dtb and sums.txt.
L=/var/rootdata/linux; B=$L/backup-v0.2
[ -d $B ] || { echo "m1-restore: no backup in $B"; exit 1; }
cp -p $B/zImage $B/initrd.xz $B/linux.dtb $B/sums.txt $L/ && echo "m1-restore: v0.2 files restored" && cat $L/sums.txt
