# Sensors (2026-12-12)

From BB10's sensor_config_windermere.xml (read-only, board "windermere" = Passport): all on one I2C bus (BB10 /dev/i2c12).

| Sensor | Part | I2C | Mainline driver (built as modules, kernel unchanged) |
|---|---|---|---|
| Accelerometer + compass | ST LSM303D (BB10 "r303d") | 0x1E or 0x1D | st_lsm9ds0 ("st,lsm303d-imu") over st_accel + st_magn |
| Gyroscope | ST L3GD20 | 0x6A | st_gyro ("l3gd20") |
| Light + proximity | ST VL6180(X) | 0x29 | vl6180 |
| Lid/holster | hall sensor | GPIO | later |
Axis remap (BB10): accel/mag x=y, y=-x, z=z; gyro the same on board rev 3/4. Android needs a sensors HAL (IIO-based) next.
build.sh/build2.sh: modules against build-m3 (only new modules, config diff checked). sensors-test.sh: finds the bus by WHO_AM_I and binds.
NOT run yet.

## Boot 27 result
The sensor bus (BLSP2 QUP6 i2c@f9968000, GPIO 87/88 function 3 as BB10 left them, lines idle high) was disabled in our dtb;
passport-i2c12.ko enables it at run time (bus 3). Nothing answers at 0x6A/0x1E/0x1D/0x29; a scan finds only 0x03.
Likely: sensors unpowered after hand-off (their supply is not described in our dts; the PMIC write gate blocks unknown rails),
or a sensor hub. Next, in BB10: read /base/etc/system/config/windermere.pm (power config) for the sensor rail.

## Boot 30 (2026-12-12): rails are on, bus still silent
PM8941 L17 (0x5046=0x80, status 0x82) and LVS1 (0x8046=0x80, status 0x80) are enabled (regmap debugfs, read only).
The old Passport tree (BBAndroids msm8974-oslo.dtsi) uses the same bus (i2c@f9968000, GPIO 87 SDA / 88 SCL, 400 kHz)
and addresses (lsm303d 0x1e, l3gd20 0x6a, vl6180 0x29, reset GPIO 25, IRQs GPIO 74/66). Our qup at 100 kHz gets a
NACK at every address; the GPIOs read cfg 0x20c (func 3, OE), in 0x3 (both high). Open: QUP clock source or bus
access, sensor reset/enable lines.
