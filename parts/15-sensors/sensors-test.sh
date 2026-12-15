# Sensor bring-up test, Android as root, modules in /data/local/tmp/sensors. Reads chip IDs, then binds drivers.
# From BB10's sensor_config_windermere.xml: LSM303D accel+mag at 0x1E (or 0x1D), L3GD20 gyro 0x6A, VL6180 light/prox 0x29,
# all on one bus (BB10 /dev/i2c12). WHO_AM_I: LSM303D reg 0x0F = 0x49, L3GD20 reg 0x0F = 0xD4.
D=/data/local/tmp/sensors; found=
grep -q "^passport_i2c12" /proc/modules || insmod $D/passport-i2c12.ko; sleep 1
for a in /sys/bus/i2c/devices/i2c-*; do
  n=${a##*-}; g=$(i2cget -y -f $n 0x6a 0x0f 2>/dev/null); m=$(i2cget -y -f $n 0x1e 0x0f 2>/dev/null || i2cget -y -f $n 0x1d 0x0f 2>/dev/null)
  echo "bus $n ($(cat $a/of_node/name 2>/dev/null) $(basename $(readlink $a/device 2>/dev/null) 2>/dev/null)): gyro=$g accelmag=$m"
  [ "$g" = 0xd4 ] && found=$n
done
[ -n "$found" ] || { echo "sensor bus not found"; exit 1; }
echo "sensor bus = $found"
for k in st_sensors st_sensors_i2c st_accel st_magn st_gyro st_gyro_i2c st_lsm9ds0 st_lsm9ds0_i2c vl6180; do insmod $D/$k.ko 2>/dev/null; done
B=/sys/bus/i2c/devices/i2c-$found
echo l3gd20 0x6a > $B/new_device
if [ "$(i2cget -y -f $found 0x1e 0x0f 2>/dev/null)" = 0x49 ]; then echo lsm303d 0x1e > $B/new_device; else echo lsm303d 0x1d > $B/new_device; fi
echo vl6180 0x29 > $B/new_device
sleep 2; for d in /sys/bus/iio/devices/iio:device*; do echo "$d $(cat $d/name)"; done
dmesg | grep -iE "st_|lsm|l3g|vl6180|iio" | tail -10
