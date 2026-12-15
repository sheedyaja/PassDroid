set -e; B=/work/build-m3s; rm -rf $B; mkdir $B; cp /work/build-m3/.config $B/
/work/linux/scripts/config --file $B/.config -m IIO_ST_ACCEL_3AXIS -m IIO_ST_ACCEL_I2C_3AXIS -m IIO_ST_GYRO_3AXIS -m IIO_ST_GYRO_I2C_3AXIS -m IIO_ST_MAGN_3AXIS -m IIO_ST_MAGN_I2C_3AXIS -m VL6180
make -C /work/linux O=$B ARCH=arm LLVM=1 KERNELRELEASE=7.3.8-passport-m3-ge82b94abbad0 olddefconfig >/dev/null
diff <(grep -v "^#" /work/build-m3/.config | sort) <(grep -v "^#" $B/.config | sort) || true
