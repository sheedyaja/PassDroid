# On the phone, as root: swap the gauge module in RAM only. A restart brings the old one back.
P=/sys/class/power_supply; N=/data/local/tmp/max17042_battery.ko
z() { for t in /sys/class/thermal/thermal_zone*; do [ "$(cat $t/type)" = battery-thermal ] && cat $t/temp; done; }
echo "before: gauge $(cat $P/max170xx_battery/temp) zone $(z)"
# Android must not see the short time without a battery as 0 %: hold its values during the swap.
dumpsys battery set level "$(cat $P/max170xx_battery/capacity)"
trap 'dumpsys battery reset' EXIT
rmmod max17042_battery || exit 1
insmod $N || { echo "new module failed, old one back"; modprobe -d /vendor/lib/modules max17042_battery; exit 1; }
sleep 15
dumpsys battery reset; trap - EXIT
i=0; while [ $i -lt 6 ]; do echo "after: gauge $(cat $P/max170xx_battery/temp) zone $(z) health $(cat $P/max170xx_battery/health) cap $(cat $P/max170xx_battery/capacity) status $(cat $P/max170xx_battery/status)"; sleep 11; i=$((i+1)); done
dumpsys battery | grep -E "temperature|health|level|status"
dmesg | grep -iE "max17|BUG|Oops|lockdep" | tail -5
