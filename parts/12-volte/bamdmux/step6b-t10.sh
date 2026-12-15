#!/system/bin/sh
mount --bind /data/local/tmp/ril/libq20-ril.so /vendor/lib/libq20-ril.so && echo "ril lib bound: $(cksum /vendor/lib/libq20-ril.so)" || { echo "STOP: bind mount"; exit 1; }
setprop vendor.q20.ril.ipfam 1
# Data path step 6b (BB10-like DMUX use). Run as root on the phone: sh /data/local/tmp/bamdmux/step6b.sh
# Stops before anything is written if a stop check fails.
D=/data/local/tmp/bamdmux
S=/data/local/tmp/qmux/smdsnap
log() { echo "$(cut -d' ' -f1 /proc/uptime) $*"; }

w=$($S | grep "smsm item 85")
log "before: $w"
apps=$(echo "$w" | sed -E 's/.*\[0\]=(0x[0-9a-f]+).*/\1/')
modem=$(echo "$w" | sed -E 's/.*\[1\]=(0x[0-9a-f]+).*/\1/')
[ $(( apps & 2 )) -eq 0 ] || { log "STOP: apps pc vote set"; exit 1; }
[ $(( modem & 64 )) -eq 0 ] || { log "STOP: modem RESET set"; exit 1; }
lsmod | grep -q passport_bamdmux && { log "STOP: bamdmux already loaded"; exit 1; }

setprop vendor.q20.ril.data hold
stop vendor.ril-daemon
sleep 2
rmmod passport_qmux || { log "STOP: qmux busy"; start vendor.ril-daemon; exit 1; }
insmod /vendor/lib/modules/passport-qmux.ko allow_mode=1 allow_wds=1 || { log "STOP: qmux insmod"; exit 1; }
chown radio:radio /dev/smdcntl0; chmod 0660 /dev/smdcntl0
log "qmux allow_wds=$(cat /sys/module/passport_qmux/parameters/allow_wds)"

insmod $D/passport-bamdmux.ko attach=1 assume_open=1 power_test=1 open_cmd=4 log_frames=400 || { log "STOP: bamdmux insmod"; exit 1; }
sleep 15; log "after hold: $($S | grep "smsm item 85")"; dmesg | grep passport-bam-dmux | tail -6
m2=$($S | grep "smsm item 85" | sed -E 's/.*\[1\]=(0x[0-9a-f]+).*/\1/')
[ $(( m2 & 64 )) -eq 0 ] || { log "STOP: modem RESET after the hold, no call"; exit 1; }
echo 1 > /proc/sys/net/ipv6/conf/rmnet0/disable_ipv6

n=$(content query --uri content://telephony/carriers --where "numeric=51010" --projection _id | grep -c _id)
[ "$n" -gt 0 ] || content insert --uri content://telephony/carriers --bind name:s:Telkomsel --bind numeric:s:51010 \
	--bind mcc:s:510 --bind mnc:s:10 --bind apn:s:internet --bind type:s:default,supl --bind protocol:s:IP \
	--bind roaming_protocol:s:IP --bind carrier_enabled:i:1 --bind edited:i:1
id=$(content query --uri content://telephony/carriers --where "numeric=51010" --projection _id | sed -n 's/.*_id=\([0-9]*\).*/\1/p' | head -1)
content insert --uri content://telephony/carriers/preferapn --bind apn_id:i:$id
log "apn id $id"

svc data enable
setprop vendor.rild.libargs "-d /dev/smdcntl0 -i rmnet0 -l auto"
setprop vendor.q20.ril.data on
start vendor.ril-daemon
sleep 8
settings put global mobile_data_always_on 0
sleep 3
settings put global mobile_data_always_on 1
log "requested; waiting 30 s"
sleep 30
log "rmnet0: $(ip addr show rmnet0 | grep -c 'inet ') ipv4, $(grep rmnet0 /proc/net/dev)"
log "after: $($S | grep 'smsm item 85')"
log "sfr: $($S | grep 'item 421')"
dmesg | grep -E "passport-bam-dmux" | tail -25
logcat -d -b radio -s Q20RIL | grep -i -E "data|setup|iface|fail" | tail -10
# step 6 (run 6 on): downlink check
log "ping: $(ping -I rmnet0 -c 3 -W 3 8.8.8.8 2>&1 | grep -E 'transmitted')"
log "rx: $(cat /sys/class/net/rmnet0/statistics/rx_packets) packets; $(grep rmnet0 /proc/net/dev)"
log "after ping: $($S | grep 'smsm item 85')"
dmesg | grep -E "downlink frame|RESET" | tail -5
logcat -d -b radio -s Q20RIL | grep -iE "wda data format|ip family" | tail -12
dumpsys connectivity | grep -A3 -E "NetworkAgentInfo.*CELLULAR" | grep -oE "Capabilities: [A-Z_&]*" | head -2
echo done
