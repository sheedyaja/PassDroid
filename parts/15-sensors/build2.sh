set -e; L=/work/linux/drivers/iio; T=/tmp/s; rm -rf $T; mkdir -p $T
cp $L/common/st_sensors/*.c $L/common/st_sensors/*.h $T/ 2>/dev/null || true
cp $L/accel/st_accel*.[ch] $L/gyro/st_gyro*.[ch] $L/magnetometer/st_magn*.[ch] $L/light/vl6180.c $L/imu/st_lsm9ds0/*.[ch] $T/
ls $T
cat > $T/Makefile <<'M'
obj-m += st_sensors.o st_sensors_i2c.o st_accel.o st_accel_i2c.o st_gyro.o st_gyro_i2c.o st_magn.o st_magn_i2c.o vl6180.o st_lsm9ds0.o st_lsm9ds0_i2c.o
st_sensors-y := st_sensors_core.o st_sensors_trigger.o st_sensors_buffer.o
st_accel-y := st_accel_core.o st_accel_buffer.o
st_gyro-y := st_gyro_core.o st_gyro_buffer.o
st_magn-y := st_magn_core.o st_magn_buffer.o
st_lsm9ds0-y := st_lsm9ds0_core.o
ccflags-y += -I$(src)
M
make -C /work/linux O=/work/build-m3s ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 -j8 modules_prepare >/dev/null 2>&1
cp /work/build-m3/Module.symvers /work/build-m3s/
make -C /work/linux O=/work/build-m3s ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 M=$T -j8 modules 2>&1 | tail -15 || true
mkdir -p /m/ko; cp $T/*.ko /m/ko/; ls -l /m/ko
