# Camera findings (2026-12-12, read-only from BB10; no BB10 file committed)

- BB10 board name: windermere. Its camera config library (libcamera_config-windermere.so, 2014-04-21) names:
  - rear: **Sony IMX135, 13 MP Bayer** (BB10's camera log also names CameraSensorDriver_IMX135_13M_Bayer)
  - front: **Aptina A2030, 2 MP Bayer**
  - flash: **PM8941 LED flash**
- Camera power/reset GPIOs are set through BB10's gpio client in that library: not decoded yet (next: disassemble GetCameraConfigPowerInterface).
- Kernel 7.3.8: CAMSS has VFE 4.1 / CSID 4.1 / CSIPHY 2ph 1.0 (MSM8916). MSM8974 is VFE 4.0, close to 4.1: add an 8974 resource table, not a new driver.
  CCI pins already in qcom-msm8974.dtsi. No IMX135 or A2030 sensor driver upstream: both must be written (IMX135 register tables
  can come from GPL downstream kernels). leds-qcom-flash covers newer PMICs, not PM8941: small new driver or a GPIO-style flash.
- Order: decode power GPIOs/regulators -> CCI probe reads sensor IDs (IMX135 0x0135 at 0x10/0x1a?) -> CAMSS 8974 -> raw frame -> HAL.

Power sequence decoded from libcamera_config-windermere.so (BB10's own code, not a guess):
power on = TLMM GPIO 26 output high, then GPIO 27 output high; power off = GPIO 27 low, then GPIO 26 low.
Likely the camera supply enables. Reset/standby lines and MCLK are in the sensor libraries (next to decode: IMX135 and A2030
drivers, for I2C address, reset GPIO, MCLK rate, lane count). Driving 26/27 under Linux only with the user's yes.

## 2026-12-12, sensor libraries (copied from BB10 to the Mac only, never committed)
- IMX135 library: OIS on the rear camera ("peacock" OIS controller with its own firmware update), AF actuator, OTP calibration
  (AWB, lens roll-off) read from the sensor. Register tables are not plain arrays in the library (written from code or packed):
  copying them is not practical. Better route: IMX135 follows SMIA register layout; mainline's CCS driver (MIPI CCS / SMIA++)
  may drive it with static limit data. To check once CCI works.
- A2030 library: functions InitializeRegisters, SetSensorMode0..5, DetectDevice, MIPI_INDEX; also register writes in code.
- Our kernel has MEDIA_SUPPORT off and no CCI driver: camera needs a kernel with MEDIA_SUPPORT, V4L2, I2C_QCOM_CCI,
  VIDEO_QCOM_CAMSS (+ msm8974 port) and VIDEO_CCS. Built together with the CAMSS port (separate build, not staged).
- BB10's sensor plugin list (for phase 2 sensors): accel lis3dsh/bma223/mma8451q, gyro r3gd20, mag ami306r/mag3110,
  light/prox tsl2772/isl29028/stk3210/vl6180/bh1761, pressure lps331ap, hall holster. Which are fitted is in BB10's sensor config (next).
