#!/bin/sh
# Streams the phone's kernel log, and every 5 s the module state and temperatures, to Mac files.
# Reconnects after drops. Stop with: pkill -f boot33/livelog.sh
D=${D:?set D=ip:5555}; O=$HOME/passport-root/boot33
A() { perl -e 'alarm shift; exec @ARGV' "$@"; }
while :; do
  A 5 adb connect $D >/dev/null 2>&1
  adb -s $D shell 'dmesg -w' >> $O/dmesg.log 2>/dev/null &
  K=$!
  while kill -0 $K 2>/dev/null; do
    A 8 adb -s $D shell 'echo "$(date +%T) up $(cut -d" " -f1 /proc/uptime) load $(cut -d" " -f1 /proc/loadavg) t $(for z in 0 5 6 7 8 4 2 11; do printf "%s," $(($(cat /sys/class/thermal/thermal_zone$z/temp)/1000)); done) f $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq) i $(grep passport_qmux /proc/interrupts | tr -s " " | cut -d" " -f2-6)"; sed -n 4p /proc/passport_qmux; top -b -n1 -m3 | tail -3' >> $O/state.log 2>/dev/null
    perl -e 'select undef,undef,undef,5'
  done
  echo "$(date +%T) stream lost" >> $O/state.log
  perl -e 'select undef,undef,undef,5'
done
