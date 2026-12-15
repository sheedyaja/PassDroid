/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Phandles of the RUNNING Passport dtb (decompiled ~/passport-root/cool/a.dts; the same map in
 * c50/c51/c51b.dts, NOT in cool.dts/safe.dts). passport-camdt checks each one against its
 * compatible or name ("passport,expect") before it adds anything, and refuses on a mismatch.
 */
#define LIVE_GIC	0x01	/* /soc/interrupt-controller@f9000000 */
#define LIVE_TLMM	0x1f	/* /soc/pinctrl@fd510000 */
#define LIVE_MMCC	0x57	/* /soc/clock-controller@fd8c0000 */
#define LIVE_L12	0xa1	/* rpm-requests/regulators-1/l12, always-on 1.8 V */
#define LIVE_CCI_DEF	0xaa	/* tlmm/cci-default-state: gpio19-22 = cci_i2c0/1 */
#define LIVE_CCI_SLP	0xab	/* tlmm/cci-sleep-state: gpio19-22 = gpio */

/* New phandles, far above the live maximum (checked by camdt at load) */
#define CAM_L3		0xc010
#define CAM_LVS3	0xc011
#define CAM_MCLK0_ON	0xc020
#define CAM_MCLK0_OFF	0xc021
#define CAM_IMX135_EP	0xc030
#define CAM_CSIPHY0_EP	0xc031
