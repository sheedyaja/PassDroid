#!/system/bin/sh
# Passport heat test: msm_thermal-like CPU frequency limit in userspace (values from Qualcomm's msm8974 dtsi as used
# by the BBAndroids Passport kernel): above LIMIT C go down STEP levels every POLL; below LIMIT-HYST go up one level.
# Core offline is not done. Only scaling_max_freq is written. Stop: kill the process; the max goes back to the top.
LIMIT=${1:-60}; HYST=${2:-10}; STEP=2; POLL=0.25
F=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies); set -- $F; N=$#
lvl=$N
setmax() { for p in /sys/devices/system/cpu/cpufreq/policy*; do echo $1 > $p/scaling_max_freq 2>/dev/null; done; }
top() { eval echo \${$N}; }
trap 'setmax $(eval echo \${$N}); exit 0' TERM INT
last=0
while :; do
	t=0; for z in 5 6 7 8; do v=$(cat /sys/class/thermal/thermal_zone$z/temp); [ $v -gt $t ] && t=$v; done
	t=$((t / 1000)); old=$lvl
	if [ $t -ge $LIMIT ]; then lvl=$((lvl - STEP)); [ $lvl -lt 1 ] && lvl=1
	elif [ $t -lt $((LIMIT - HYST)) ]; then lvl=$((lvl + 1)); [ $lvl -gt $N ] && lvl=$N; fi
	if [ $lvl -ne $old ]; then f=$(eval echo \${$lvl}); setmax $f; fi
	now=$(cut -d. -f1 /proc/uptime); if [ $((now - last)) -ge 5 ]; then echo "$now t=$t max=$(eval echo \${$lvl})"; last=$now; fi
	sleep $POLL
done
