# Camera and SIM notes (2026-12-11, Mac-only study, nothing built or tried)
- Camera: kernel 7.3.8 has the msm8974 CCI (sensor I2C) but NO msm8974 CAMSS (image path); sensors not identified (forum rumour: IMX135 + Aptina).
  Order: read sensor names in BB10, CCI probe, port CAMSS (msm8974 VFE 4.0), raw frame, then a camera HAL. Rear has OIS and autofocus.
- SIM: modem remoteproc for msm8974 and BAM-DMUX exist upstream; postmarketOS data works on related devices (not proven on this one).
  BB10 leaves its modem running at hand-off. rmtfs must serve RAM copies: never write the modem calibration partitions.
  Android also needs a RIL (QMI) we do not have. Data before SMS before calls (calls also need sound).
