#!/bin/bash
# stage-d.sh FILE : replace only the Android dtb in the launcher's Android folder on BB10 (backup android.dtb.safe, once)
set -eu
F=$1; NEW=$(cksum < "$F" | awk '{print $1,$2}')
P() { ssh -F ~/passport-root/ssh_config -o ConnectTimeout=8 ${HOST:-passport} "$@"; }
A=/var/rootdata/linux/android
P "cd $A && while read -r s z n; do set -- \$(cksum \$n); [ \"\$1 \$2\" = \"\$s \$z\" ] || { echo BADSTAGE \$n; exit 1; }; done < sums.txt" || { echo "STOP: staged set not intact"; exit 1; }
P "df -k $A; cd $A && { [ -f android.dtb.safe ] || cp -p android.dtb android.dtb.safe; } && cksum android.dtb.safe"
P "cat > $A/android.dtb.new" < "$F"
P "cd $A && cksum android.dtb.new" | awk '{print $1,$2}' | grep -qx "$NEW" || { echo "STOP: copy differs"; exit 1; }
P "cd $A && mv android.dtb.new android.dtb && cksum zImage initrd.xz android.dtb > sums.new && mv sums.new sums.txt && sync && cat sums.txt"
echo STAGED
