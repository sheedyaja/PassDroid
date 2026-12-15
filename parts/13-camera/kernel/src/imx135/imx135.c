// SPDX-License-Identifier: GPL-2.0
/*
 * Sony IMX135 (13 MP, MIPI CSI-2, 4 lanes) for the BlackBerry Passport rear camera: BRING-UP driver.
 *
 * What it does: power sequence from BlackBerry's msm8974-camera-sensor-oslo.dtsi, chip ID check
 * (0x0016 = 0x0135), and streaming with the register values BB10 10.3.3 writes
 * (libSony_IMX135_13M_Bayer_302.so: SonyIMX135_InitializeRegisters, SetSensorMode0/2, StartStream;
 * values read from the user's own phone image, parts/13-camera/KERNEL-PLAN.md section 19).
 * BB10 runs INCK at 16 MHz (PLL input 2 MHz, 880 Mbps per lane). This SoC can only give 19.2 MHz,
 * so the PLL here is rescaled: 19.2 / 10 x 458 = 879.36 Mbps per lane (EXCK_FREQ 19.2).
 *
 * Safety (Passport project rules):
 *  - allow_power=0 (default): probe touches nothing (no GPIO, no rail, no clock, no pin mux)
 *    and fails with -EPERM. allow_power=1 needs the user's yes: it drives GPIO 27 (CAM_LDO_EN,
 *    shared with the front camera) and GPIO 23 (reset), enables pm8941 L3 (1.05 V) and LVS3,
 *    and runs MCLK0 on GPIO 15.
 *  - INCK must read back as exactly 19.2 MHz: msm8974's MCLK RCGs have no M/N counter, and a
 *    24 MHz request comes out at 120 MHz (postmarketos-amami 0090). Any other rate: refuse.
 *
 * Values marked UNVERIFIED are from the SMIA++ register map and arithmetic, not from a datasheet
 * or a capture of BB10. See parts/13-camera/KERNEL-PLAN.md.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/machine.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <media/v4l2-cci.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

static bool allow_power;
module_param(allow_power, bool, 0444);
static bool allow_af;
module_param(allow_af, bool, 0444);
static bool af_probe;
module_param(af_probe, bool, 0644);
MODULE_PARM_DESC(af_probe,
		 "Read-only check of the OIS/AF MCU (7-bit 0x24) after each power-on: reg 0x0001 (state) and 0x00FC "
		 "(FW version), at the BB10 time (3 ms after reset) and once more at 100 ms. No writes. Default 0");
MODULE_PARM_DESC(allow_af,
		 "Also drive GPIO 26 (AF/OIS supply enable) in BB10 order: high before GPIO 27, low after. Needs the user's yes. Default 0");
static bool af_ctl;
module_param(af_ctl, bool, 0444);
MODULE_PARM_DESC(af_ctl,
		 "Focus control (needs allow_af=1 and the user's yes): after power-on wait for the AF/OIS MCU, send BB10's "
		 "start writes (0x0061=2, 0x02d0=0, 0x0060=1) and drive the lens with V4L2_CID_FOCUS_ABSOLUTE "
		 "(0x0062, 0-1023). Writes only these registers. Default 0");
MODULE_PARM_DESC(allow_power,
		 "Power the sensor (drives GPIO 23 and 27, L3, LVS3, MCLK0). Needs the user's yes. Default 0");

/* SMIA / SMIA++ standard registers */
#define IMX135_REG_MODEL_ID		CCI_REG16(0x0016)
#define IMX135_MODEL_ID			0x0135
#define IMX135_REG_MODE_SELECT		CCI_REG8(0x0100)
#define IMX135_REG_ORIENTATION		CCI_REG8(0x0101)
#define IMX135_REG_SW_RESET		CCI_REG8(0x0103)
#define IMX135_REG_GROUP_HOLD		CCI_REG8(0x0104)
#define IMX135_REG_DATA_FORMAT		CCI_REG16(0x0112)
#define IMX135_REG_EXPOSURE		CCI_REG16(0x0202)
#define IMX135_REG_ANALOG_GAIN		CCI_REG16(0x0204)
#define IMX135_REG_VT_PIX_DIV		CCI_REG16(0x0300)
#define IMX135_REG_VT_SYS_DIV		CCI_REG16(0x0302)
#define IMX135_REG_PRE_PLL_DIV		CCI_REG16(0x0304)
#define IMX135_REG_PLL_MULT		CCI_REG16(0x0306)
#define IMX135_REG_OP_PIX_DIV		CCI_REG16(0x0308)
#define IMX135_REG_OP_SYS_DIV		CCI_REG16(0x030a)
#define IMX135_REG_FRAME_LENGTH		CCI_REG16(0x0340)
#define IMX135_REG_LINE_LENGTH		CCI_REG16(0x0342)
#define IMX135_REG_X_ADDR_START		CCI_REG16(0x0344)
#define IMX135_REG_Y_ADDR_START		CCI_REG16(0x0346)
#define IMX135_REG_X_ADDR_END		CCI_REG16(0x0348)
#define IMX135_REG_Y_ADDR_END		CCI_REG16(0x034a)
#define IMX135_REG_X_OUTPUT_SIZE	CCI_REG16(0x034c)
#define IMX135_REG_Y_OUTPUT_SIZE	CCI_REG16(0x034e)
#define IMX135_REG_X_ODD_INC		CCI_REG16(0x0382)
#define IMX135_REG_Y_ODD_INC		CCI_REG16(0x0386)
#define IMX135_REG_BINNING_MODE		CCI_REG8(0x0390)
#define IMX135_REG_BINNING_TYPE		CCI_REG8(0x0391)
#define IMX135_REG_TEST_PATTERN		CCI_REG16(0x0600)

#define IMX135_INCK_HZ			19200000
/*
 * Bit rate per lane = INCK / PREPLLCK_DIV (0x0305) x MPY (0x030c:0x030d) / OPSYCK_DIV (0x030b).
 * BB10: 16 / 8 x 440 / 1 = 880 Mbps. Here: 19.2 / 10 x 458 / 1 = 879.36 Mbps, PLL input 1.92 MHz
 * (closest to BB10's 2 MHz). D-PHY link frequency = half the bit rate. Pixel rate = 4 lanes x
 * 879.36 / 10 bit = 351.744 Mpixel/s (BB10's mode 0: 4708 x 3398 at 22 fps = 351.9).
 */
#define IMX135_PRE_PLL_DIV		10
#define IMX135_PLL_MPY			458
#define IMX135_LINK_FREQ		439680000ULL
#define IMX135_PIXEL_RATE		351744000ULL
#define IMX135_LANES			4

#define IMX135_PIXEL_ARRAY_WIDTH	4208
#define IMX135_PIXEL_ARRAY_HEIGHT	3120
#define IMX135_LINE_LENGTH_MIN		4708	/* BB10 modes 0-2 */
#define IMX135_FRAME_LENGTH_MAX		0xffff
#define IMX135_EXPOSURE_OFFSET		5	/* UNVERIFIED */
#define IMX135_EXPOSURE_MIN		1
#define IMX135_AGAIN_MAX		224	/* Sony code: gain = 256 / (256 - code), 8x */

struct imx135_mode {
	u32 width, height;
	u32 binning;		/* 1 or 2 */
	u32 frame_length;	/* default */
	u32 x_start, y_start;	/* window on the pixel array (binned: x2) */
	u16 r331c;		/* Sony register 0x331c:0x331d, per BB10 mode */
	u16 exposure;		/* default, lines */
};

static const struct imx135_mode imx135_modes[] = {
	/* BB10 SetSensorMode0: full 4208 x 3120, 4708 x 3398, 22 fps */
	{ 4208, 3120, 1, 3398, 0, 0, 0x0168, 0x0bd7 },
	/*
	 * 2x2 binned 2096 x 1560: BB10 SetSensorMode2's binning (0x0390/0x0391 = 01/22), 0x331c and
	 * x window (8..4199), over the full array height instead of BB10's 2096 x 1184 crop. Frame
	 * length 1640 (~45 fps). Not 2104: msm8974's VFE write master counts a line in pairs of 64-bit
	 * words, and 2104 px RAW10 is 329 words, so every line was sheared by 8 bytes (Passport boot 42).
	 */
	{ 2096, 1560, 2, 1640, 8, 0, 0x04ce, 0x0600 },
};

/* BB10 SonyIMX135_InitializeRegisters, in order (PLL and EXCK_FREQ written separately). */
static const struct cci_reg_sequence imx135_global[] = {
	{ CCI_REG8(0x0100), 0x00 }, { CCI_REG8(0x3314), 0x00 }, { CCI_REG8(0x0101), 0x00 },
	{ CCI_REG8(0x0105), 0x01 }, { CCI_REG8(0x0110), 0x00 }, { CCI_REG8(0x0220), 0x01 },
	{ CCI_REG8(0x3302), 0x01 }, { CCI_REG8(0x3833), 0x20 }, { CCI_REG8(0x3893), 0x00 },
	{ CCI_REG8(0x3906), 0x08 }, { CCI_REG8(0x3907), 0x01 }, { CCI_REG8(0x391b), 0x01 },
	{ CCI_REG8(0x3c09), 0x01 }, { CCI_REG8(0x600a), 0x00 }, { CCI_REG8(0x3008), 0xb0 },
	{ CCI_REG8(0x320a), 0x01 }, { CCI_REG8(0x320d), 0x10 }, { CCI_REG8(0x3216), 0x2e },
	{ CCI_REG8(0x322c), 0x02 }, { CCI_REG8(0x3409), 0x0c }, { CCI_REG8(0x340c), 0x2d },
	{ CCI_REG8(0x3411), 0x39 }, { CCI_REG8(0x3414), 0x1e }, { CCI_REG8(0x3427), 0x04 },
	{ CCI_REG8(0x3480), 0x1e }, { CCI_REG8(0x3484), 0x1e }, { CCI_REG8(0x3488), 0x1e },
	{ CCI_REG8(0x348c), 0x1e }, { CCI_REG8(0x3490), 0x1e }, { CCI_REG8(0x3494), 0x1e },
	{ CCI_REG8(0x3511), 0x8f }, { CCI_REG8(0x364f), 0x2d }, { CCI_REG8(0x0700), 0x00 },
	{ CCI_REG8(0x3a63), 0x00 }, { CCI_REG8(0x4100), 0xf8 }, { CCI_REG8(0x4203), 0xff },
	{ CCI_REG8(0x4344), 0x00 }, { CCI_REG8(0x441c), 0x02 },
};

/* PLL: BB10's dividers, with PREPLLCK_DIV and MPY rescaled for INCK 19.2 MHz, then EXCK_FREQ. */
static const struct cci_reg_sequence imx135_pll[] = {
	{ CCI_REG8(0x011e), 0x13 }, { CCI_REG8(0x011f), 0x33 },	/* EXCK_FREQ 19.2 (BB10: 0x10 0x00) */
	{ CCI_REG8(0x0301), 0x05 }, { CCI_REG8(0x0303), 0x01 }, { CCI_REG8(0x0304), 0x01 },
	{ CCI_REG8(0x0305), IMX135_PRE_PLL_DIV },		/* BB10: 0x08 */
	{ CCI_REG8(0x0306), 0x00 }, { CCI_REG8(0x0307), 0x4f },
	{ CCI_REG8(0x0309), 0x05 }, { CCI_REG8(0x030b), 0x01 },
	{ CCI_REG8(0x030c), IMX135_PLL_MPY >> 8 },		/* BB10: 0x01 */
	{ CCI_REG8(0x030d), IMX135_PLL_MPY & 0xff },		/* BB10: 0xb8 (MPY 440) */
	{ CCI_REG8(0x030e), 0x01 }, { CCI_REG8(0x3a06), 0x11 },
	{ CCI_REG8(0x0108), 0x03 },				/* 4 lanes (BB10 never writes 0x0114) */
	{ CCI_REG8(0x0112), 0x0a }, { CCI_REG8(0x0113), 0x0a },	/* RAW10 */
};

/* Written by every BB10 SetSensorMode function (none of them touches the PLL). */
static const struct cci_reg_sequence imx135_mode_common[] = {
	{ CCI_REG8(0x0100), 0x00 }, { CCI_REG8(0x0230), 0x00 }, { CCI_REG8(0x0231), 0x00 },
	{ CCI_REG8(0x0233), 0x00 }, { CCI_REG8(0x0234), 0x00 }, { CCI_REG8(0x0235), 0x40 },
	{ CCI_REG8(0x0238), 0x00 }, { CCI_REG8(0x0239), 0x04 }, { CCI_REG8(0x023b), 0x00 },
	{ CCI_REG8(0x023c), 0x01 }, { CCI_REG8(0x33b0), 0x04 }, { CCI_REG8(0x33b1), 0x00 },
	{ CCI_REG8(0x33b3), 0x00 }, { CCI_REG8(0x33b4), 0x01 }, { CCI_REG8(0x3800), 0x00 },
	{ CCI_REG8(0x0381), 0x01 }, { CCI_REG8(0x0383), 0x01 }, { CCI_REG8(0x0385), 0x01 },
	{ CCI_REG8(0x0387), 0x01 }, { CCI_REG8(0x0392), 0x00 }, { CCI_REG8(0x0401), 0x00 },
	{ CCI_REG8(0x0404), 0x00 }, { CCI_REG8(0x0405), 0x10 }, { CCI_REG8(0x4082), 0x01 },
	{ CCI_REG8(0x4083), 0x01 }, { CCI_REG8(0x7006), 0x04 },
	{ CCI_REG8(0x0350), 0x00 }, { CCI_REG8(0x0351), 0x00 }, { CCI_REG8(0x0352), 0x00 },
	{ CCI_REG8(0x0353), 0x00 }, { CCI_REG8(0x301d), 0x30 }, { CCI_REG8(0x4084), 0x00 },
	{ CCI_REG8(0x4085), 0x00 }, { CCI_REG8(0x4086), 0x00 }, { CCI_REG8(0x4087), 0x00 },
	{ CCI_REG8(0x4400), 0x00 },
	/* MIPI D-PHY timing for 880 Mbps */
	{ CCI_REG8(0x0830), 0x7f }, { CCI_REG8(0x0831), 0x37 }, { CCI_REG8(0x0832), 0x67 },
	{ CCI_REG8(0x0833), 0x3f }, { CCI_REG8(0x0834), 0x3f }, { CCI_REG8(0x0835), 0x47 },
	{ CCI_REG8(0x0836), 0xdf }, { CCI_REG8(0x0837), 0x47 }, { CCI_REG8(0x0839), 0x1f },
	{ CCI_REG8(0x083a), 0x17 }, { CCI_REG8(0x083b), 0x02 },
	/* gains: analogue low byte 0, digital gains 1.0 */
	{ CCI_REG8(0x0205), 0x00 }, { CCI_REG8(0x020e), 0x01 }, { CCI_REG8(0x020f), 0x00 },
	{ CCI_REG8(0x0210), 0x01 }, { CCI_REG8(0x0211), 0x00 }, { CCI_REG8(0x0212), 0x01 },
	{ CCI_REG8(0x0213), 0x00 }, { CCI_REG8(0x0214), 0x01 }, { CCI_REG8(0x0215), 0x00 },
	{ CCI_REG8(0x3a43), 0x01 },
};

static const s64 imx135_link_freqs[] = { IMX135_LINK_FREQ };

static const char * const imx135_test_pattern_menu[] = {
	"Disabled", "Solid Colour", "Colour Bars", "Colour Bars Fade To Grey", "PN9",
};

static const char * const imx135_supply_names[] = { "vdig", "vio" };

struct imx135 {
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct regmap *regmap;
	struct clk *inck;
	struct regulator_bulk_data supplies[ARRAY_SIZE(imx135_supply_names)];
	struct gpio_desc *reset_gpio;
	struct gpio_desc *ldo_gpio;
	struct gpio_desc *af_gpio;	/* GPIO 26, NULL unless allow_af=1 */
	struct pinctrl *pinctrl;
	struct pinctrl_state *pins_on, *pins_off;

	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *vblank, *hblank, *exposure, *focus;
	bool af_ready;		/* the AF/OIS MCU answered and got the start writes in this power cycle */
};

static inline struct imx135 *to_imx135(struct v4l2_subdev *sd)
{
	return container_of(sd, struct imx135, sd);
}

static const struct imx135_mode *imx135_mode_of(const struct v4l2_mbus_framefmt *fmt)
{
	return v4l2_find_nearest_size(imx135_modes, ARRAY_SIZE(imx135_modes),
				      width, height, fmt->width, fmt->height);
}

/* ------------------------------------------------------------------ power */

/* Read-only access to the OIS/AF MCU "peacock": 16-bit register address, then a read. No writes. */
#define IMX135_OIS_ADDR		0x24
static int imx135_ois_read(struct i2c_adapter *adap, u16 reg, u8 *buf, u16 len)
{
	u8 a[2] = { reg >> 8, reg & 0xff };
	struct i2c_msg m[2] = {
		{ .addr = IMX135_OIS_ADDR, .flags = 0, .len = 2, .buf = a },
		{ .addr = IMX135_OIS_ADDR, .flags = I2C_M_RD, .len = len, .buf = buf },
	};
	int ret = i2c_transfer(adap, m, 2);

	return ret == 2 ? 0 : (ret < 0 ? ret : -EIO);
}

static void imx135_ois_check(struct device *dev, const char *when)
{
	struct i2c_client *client = to_i2c_client(dev);
	u8 st = 0, fw[4] = {};
	int ret = imx135_ois_read(client->adapter, 0x0001, &st, 1);

	if (ret) {
		dev_info(dev, "OIS 0x%02x %s: no answer (%d)\n", IMX135_OIS_ADDR, when, ret);
		return;
	}
	ret = imx135_ois_read(client->adapter, 0x00fc, fw, 4);
	dev_info(dev, "OIS 0x%02x %s: state 0x%02x, FW %u (%d)\n", IMX135_OIS_ADDR, when, st,
		 fw[0] | fw[1] << 8 | fw[2] << 16 | (u32)fw[3] << 24, ret);
}

static void imx135_af_start(struct imx135 *imx);

static int imx135_power_on(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct imx135 *imx = to_imx135(sd);
	int ret;

	if (!allow_power)
		return -EPERM;

	/* oslo: reset low, CAM_LDO_EN low, 1 ms, CAM_LDO_EN high, 1 ms, vdig, vio, MCLK, reset high */
	gpiod_set_value_cansleep(imx->reset_gpio, 1);
	gpiod_set_value_cansleep(imx->ldo_gpio, 0);
	usleep_range(1000, 1500);
	/* BB10: GPIO 26 high, then GPIO 27 high */
	if (imx->af_gpio) {
		gpiod_set_value_cansleep(imx->af_gpio, 1);
		usleep_range(1000, 1500);
	}
	gpiod_set_value_cansleep(imx->ldo_gpio, 1);
	usleep_range(1000, 1500);

	ret = regulator_enable(imx->supplies[0].consumer);	/* vdig, L3 1.05 V */
	if (ret)
		goto err_ldo;
	usleep_range(1000, 1500);
	ret = regulator_enable(imx->supplies[1].consumer);	/* vio, LVS3 */
	if (ret)
		goto err_vdig;
	usleep_range(1000, 1500);

	ret = pinctrl_select_state(imx->pinctrl, imx->pins_on);
	if (ret)
		goto err_vio;
	ret = clk_prepare_enable(imx->inck);
	if (ret)
		goto err_pins;
	usleep_range(1000, 1500);

	gpiod_set_value_cansleep(imx->reset_gpio, 0);
	if (af_probe) {
		/* BB10 PostPowerOn: XCLR high, wait 3 ms, then the first OIS access */
		usleep_range(3000, 3500);
		imx135_ois_check(dev, "at 3 ms");
		msleep(100);
		imx135_ois_check(dev, "at 100 ms");
		return 0;
	}
	/* oslo waits 5 ms after reset; 10 ms for margin */
	usleep_range(10000, 11000);
	if (af_ctl && imx->af_gpio)
		imx135_af_start(imx);
	return 0;

err_pins:
	pinctrl_select_state(imx->pinctrl, imx->pins_off);
err_vio:
	regulator_disable(imx->supplies[1].consumer);
err_vdig:
	regulator_disable(imx->supplies[0].consumer);
err_ldo:
	gpiod_set_value_cansleep(imx->ldo_gpio, 0);
	gpiod_set_value_cansleep(imx->af_gpio, 0);
	return ret;
}

static int imx135_power_off(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct imx135 *imx = to_imx135(sd);

	imx->af_ready = false;
	gpiod_set_value_cansleep(imx->reset_gpio, 1);
	usleep_range(1000, 1500);
	clk_disable_unprepare(imx->inck);
	pinctrl_select_state(imx->pinctrl, imx->pins_off);
	regulator_disable(imx->supplies[1].consumer);
	regulator_disable(imx->supplies[0].consumer);
	gpiod_set_value_cansleep(imx->ldo_gpio, 0);
	/* BB10: GPIO 27 low, then GPIO 26 low */
	gpiod_set_value_cansleep(imx->af_gpio, 0);
	return 0;
}

/* --------------------------------------------------------------- controls */

/* Test hook: set the focus control from the shell (no v4l2-ctl on the phone). One sensor only. */
static struct imx135 *imx135_af_dev;
static int imx135_af_pos_set(const char *val, const struct kernel_param *kp)
{
	int pos, ret = kstrtoint(val, 0, &pos);

	if (ret)
		return ret;
	if (!imx135_af_dev || !imx135_af_dev->focus)
		return -ENODEV;
	return v4l2_ctrl_s_ctrl(imx135_af_dev->focus, clamp(pos, 0, 1023));
}
static int imx135_af_pos_get(char *buf, const struct kernel_param *kp)
{
	if (!imx135_af_dev || !imx135_af_dev->focus)
		return sysfs_emit(buf, "-1\n");
	return sysfs_emit(buf, "%d %s\n", v4l2_ctrl_g_ctrl(imx135_af_dev->focus),
			  imx135_af_dev->af_ready ? "ready" : "off");
}
static const struct kernel_param_ops imx135_af_pos_ops = {
	.set = imx135_af_pos_set,
	.get = imx135_af_pos_get,
};
module_param_cb(af_pos, &imx135_af_pos_ops, NULL, 0644);
MODULE_PARM_DESC(af_pos, "Test hook (af_ctl=1): lens position 0-1023 through V4L2_CID_FOCUS_ABSOLUTE; read: value and state");

/* Write to the AF/OIS MCU: 16-bit register address, then data. Used only with af_ctl=1. */
static int imx135_ois_write(struct i2c_adapter *adap, u16 reg, const u8 *data, u16 len)
{
	u8 b[4] = { reg >> 8, reg & 0xff };
	struct i2c_msg m = { .addr = IMX135_OIS_ADDR, .flags = 0, .len = 2 + len, .buf = b };
	int ret;

	if (len > 2)
		return -EINVAL;
	memcpy(b + 2, data, len);
	ret = i2c_transfer(adap, &m, 1);
	return ret == 1 ? 0 : (ret < 0 ? ret : -EIO);
}

static int imx135_af_set(struct imx135 *imx, u32 dac)
{
	struct i2c_client *client = v4l2_get_subdevdata(&imx->sd);
	u8 d[2] = { dac >> 8, dac & 0xff };	/* BB10 AF_Move_Focus_DAC: big-endian 16-bit */

	return imx135_ois_write(client->adapter, 0x0062, d, 2);
}

/* BB10 SonyIMX135_InitializeRegisters, the part for 0x48 (8-bit): 0x0061=2, 0x02d0=0, 0x0060=1. */
static void imx135_af_start(struct imx135 *imx)
{
	struct i2c_client *client = v4l2_get_subdevdata(&imx->sd);
	struct device *dev = &client->dev;
	static const struct { u16 reg; u8 val; } seq[] = { { 0x0061, 2 }, { 0x02d0, 0 }, { 0x0060, 1 } };
	u8 st = 0;
	int i, ret = -ETIMEDOUT;

	imx->af_ready = false;
	/* the MCU is busy for a few ms after XCLR; it answered at 100 ms in tests */
	for (i = 0; i < 10; i++) {
		msleep(20);
		ret = imx135_ois_read(client->adapter, 0x0001, &st, 1);
		if (!ret && st == 0x01)
			break;
	}
	if (ret || st != 0x01) {
		dev_warn(dev, "AF: MCU not ready (%d, state 0x%02x), no focus control\n", ret, st);
		return;
	}
	for (i = 0; i < ARRAY_SIZE(seq); i++) {
		ret = imx135_ois_write(client->adapter, seq[i].reg, &seq[i].val, 1);
		if (ret) {
			dev_warn(dev, "AF: start write 0x%04x failed (%d)\n", seq[i].reg, ret);
			return;
		}
	}
	imx->af_ready = true;
	if (imx->focus)
		ret = imx135_af_set(imx, imx->focus->val);
	dev_dbg(dev, "AF ready after %d ms, lens %d (%d)\n", (i + 1) * 20, imx->focus ? imx->focus->val : -1, ret);
}

static int imx135_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx135 *imx = container_of(ctrl->handler, struct imx135, ctrls);
	struct device *dev = imx->sd.dev;
	struct v4l2_subdev_state *state;
	const struct v4l2_mbus_framefmt *fmt;
	int ret = 0;

	state = v4l2_subdev_get_locked_active_state(&imx->sd);
	fmt = v4l2_subdev_state_get_format(state, 0);

	if (ctrl->id == V4L2_CID_VBLANK) {
		s64 max = fmt->height + ctrl->val - IMX135_EXPOSURE_OFFSET;

		ret = __v4l2_ctrl_modify_range(imx->exposure, IMX135_EXPOSURE_MIN, max, 1,
					       min_t(s64, imx->exposure->val, max));
		if (ret)
			return ret;
	}

	/* controls reach the sensor only while it is powered */
	if (pm_runtime_get_if_in_use(dev) <= 0)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		cci_write(imx->regmap, IMX135_REG_EXPOSURE, ctrl->val, &ret);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		cci_write(imx->regmap, IMX135_REG_ANALOG_GAIN, ctrl->val, &ret);
		break;
	case V4L2_CID_VBLANK:
		cci_write(imx->regmap, IMX135_REG_FRAME_LENGTH, fmt->height + ctrl->val, &ret);
		break;
	case V4L2_CID_TEST_PATTERN:
		cci_write(imx->regmap, IMX135_REG_TEST_PATTERN, ctrl->val, &ret);
		break;
	case V4L2_CID_FOCUS_ABSOLUTE:
		ret = imx->af_ready ? imx135_af_set(imx, ctrl->val) : 0;
		break;
	default:
		ret = -EINVAL;
		break;
	}

	pm_runtime_put(dev);
	return ret;
}

static const struct v4l2_ctrl_ops imx135_ctrl_ops = {
	.s_ctrl = imx135_set_ctrl,
};

static int imx135_init_controls(struct imx135 *imx)
{
	const struct imx135_mode *mode = &imx135_modes[0];
	struct v4l2_ctrl_handler *hdl = &imx->ctrls;
	struct v4l2_fwnode_device_properties props;
	struct v4l2_ctrl *ctrl;
	int ret;

	v4l2_ctrl_handler_init(hdl, 11);

	ctrl = v4l2_ctrl_new_int_menu(hdl, &imx135_ctrl_ops, V4L2_CID_LINK_FREQ,
				      ARRAY_SIZE(imx135_link_freqs) - 1, 0, imx135_link_freqs);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_PIXEL_RATE,
			  IMX135_PIXEL_RATE, IMX135_PIXEL_RATE, 1, IMX135_PIXEL_RATE);
	imx->hblank = v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_HBLANK,
					IMX135_LINE_LENGTH_MIN - mode->width,
					IMX135_LINE_LENGTH_MIN - mode->width, 1,
					IMX135_LINE_LENGTH_MIN - mode->width);
	if (imx->hblank)
		imx->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	imx->vblank = v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_VBLANK,
					mode->frame_length - mode->height,
					IMX135_FRAME_LENGTH_MAX - mode->height, 1,
					mode->frame_length - mode->height);
	imx->exposure = v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_EXPOSURE,
					  IMX135_EXPOSURE_MIN,
					  mode->frame_length - IMX135_EXPOSURE_OFFSET, 1,
					  mode->exposure);
	v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_ANALOGUE_GAIN,
			  0, IMX135_AGAIN_MAX, 1, 0);
	v4l2_ctrl_new_std_menu_items(hdl, &imx135_ctrl_ops, V4L2_CID_TEST_PATTERN,
				     ARRAY_SIZE(imx135_test_pattern_menu) - 1, 0, 0,
				     imx135_test_pattern_menu);

	if (af_ctl && imx->af_gpio)
		imx->focus = v4l2_ctrl_new_std(hdl, &imx135_ctrl_ops, V4L2_CID_FOCUS_ABSOLUTE,
					       0, 1023, 1, 300);

	ret = v4l2_fwnode_device_parse(imx->sd.dev, &props);
	if (!ret)
		v4l2_ctrl_new_fwnode_properties(hdl, &imx135_ctrl_ops, &props);

	if (hdl->error) {
		ret = hdl->error;
		v4l2_ctrl_handler_free(hdl);
		return ret;
	}
	imx->sd.ctrl_handler = hdl;
	return 0;
}

/* ----------------------------------------------------------------- stream */

static int imx135_write_mode(struct imx135 *imx, const struct imx135_mode *mode)
{
	u32 bin = mode->binning;
	int ret = 0;

	cci_multi_reg_write(imx->regmap, imx135_global, ARRAY_SIZE(imx135_global), &ret);
	cci_multi_reg_write(imx->regmap, imx135_pll, ARRAY_SIZE(imx135_pll), &ret);
	cci_multi_reg_write(imx->regmap, imx135_mode_common, ARRAY_SIZE(imx135_mode_common), &ret);
	if (bin == 1)
		cci_write(imx->regmap, CCI_REG8(0x446c), 0x01, &ret);	/* BB10 mode 0 only */
	cci_write(imx->regmap, IMX135_REG_FRAME_LENGTH, mode->frame_length, &ret);
	cci_write(imx->regmap, IMX135_REG_LINE_LENGTH, IMX135_LINE_LENGTH_MIN, &ret);
	cci_write(imx->regmap, IMX135_REG_X_ADDR_START, mode->x_start, &ret);
	cci_write(imx->regmap, IMX135_REG_Y_ADDR_START, mode->y_start, &ret);
	cci_write(imx->regmap, IMX135_REG_X_ADDR_END, mode->x_start + mode->width * bin - 1, &ret);
	cci_write(imx->regmap, IMX135_REG_Y_ADDR_END, mode->y_start + mode->height * bin - 1, &ret);
	cci_write(imx->regmap, IMX135_REG_X_OUTPUT_SIZE, mode->width, &ret);
	cci_write(imx->regmap, IMX135_REG_Y_OUTPUT_SIZE, mode->height, &ret);
	/* BB10 writes the output size again at 0x0354 and 0x3310 */
	cci_write(imx->regmap, CCI_REG16(0x0354), mode->width, &ret);
	cci_write(imx->regmap, CCI_REG16(0x0356), mode->height, &ret);
	cci_write(imx->regmap, CCI_REG16(0x3310), mode->width, &ret);
	cci_write(imx->regmap, CCI_REG16(0x3312), mode->height, &ret);
	cci_write(imx->regmap, IMX135_REG_BINNING_MODE, bin > 1, &ret);
	cci_write(imx->regmap, IMX135_REG_BINNING_TYPE, bin > 1 ? 0x22 : 0x11, &ret);
	cci_write(imx->regmap, CCI_REG16(0x331c), mode->r331c, &ret);
	return ret;
}

static int imx135_enable_streams(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				 u32 pad, u64 streams_mask)
{
	struct imx135 *imx = to_imx135(sd);
	struct device *dev = sd->dev;
	int ret;

	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;

	ret = imx135_write_mode(imx, imx135_mode_of(v4l2_subdev_state_get_format(state, 0)));
	if (!ret)
		ret = __v4l2_ctrl_handler_setup(sd->ctrl_handler);
	if (!ret)
		ret = cci_write(imx->regmap, CCI_REG8(0x3a43), 0x01, NULL);	/* BB10 StartStream */
	if (!ret)
		ret = cci_write(imx->regmap, IMX135_REG_MODE_SELECT, 1, NULL);
	if (ret) {
		dev_err(dev, "stream on failed: %d\n", ret);
		pm_runtime_put_autosuspend(dev);
	}
	return ret;
}

static int imx135_disable_streams(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				  u32 pad, u64 streams_mask)
{
	struct imx135 *imx = to_imx135(sd);
	int ret;

	ret = cci_write(imx->regmap, IMX135_REG_MODE_SELECT, 0, NULL);
	pm_runtime_put_autosuspend(sd->dev);
	return ret;
}

/* ------------------------------------------------------------------ pads */

static void imx135_fill_fmt(const struct imx135_mode *mode, struct v4l2_mbus_framefmt *fmt)
{
	fmt->width = mode->width;
	fmt->height = mode->height;
	fmt->code = MEDIA_BUS_FMT_SRGGB10_1X10;	/* Bayer order UNVERIFIED */
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->xfer_func = V4L2_XFER_FUNC_NONE;
}

static int imx135_enum_mbus_code(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = MEDIA_BUS_FMT_SRGGB10_1X10;
	return 0;
}

static int imx135_enum_frame_size(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->code != MEDIA_BUS_FMT_SRGGB10_1X10 || fse->index >= ARRAY_SIZE(imx135_modes))
		return -EINVAL;
	fse->min_width = fse->max_width = imx135_modes[fse->index].width;
	fse->min_height = fse->max_height = imx135_modes[fse->index].height;
	return 0;
}

static int imx135_set_fmt(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct imx135 *imx = to_imx135(sd);
	const struct imx135_mode *mode = imx135_mode_of(&fmt->format);
	struct v4l2_rect *crop;
	int ret;

	imx135_fill_fmt(mode, &fmt->format);
	*v4l2_subdev_state_get_format(state, 0) = fmt->format;

	crop = v4l2_subdev_state_get_crop(state, 0);
	crop->left = mode->x_start;
	crop->top = mode->y_start;
	crop->width = mode->width * mode->binning;
	crop->height = mode->height * mode->binning;

	if (fmt->which != V4L2_SUBDEV_FORMAT_ACTIVE || !imx->vblank)
		return 0;

	ret = __v4l2_ctrl_modify_range(imx->hblank, IMX135_LINE_LENGTH_MIN - mode->width,
				       IMX135_LINE_LENGTH_MIN - mode->width, 1,
				       IMX135_LINE_LENGTH_MIN - mode->width);
	if (!ret)
		ret = __v4l2_ctrl_modify_range(imx->vblank, mode->frame_length - mode->height,
					       IMX135_FRAME_LENGTH_MAX - mode->height, 1,
					       mode->frame_length - mode->height);
	if (!ret)
		ret = __v4l2_ctrl_s_ctrl(imx->vblank, mode->frame_length - mode->height);
	return ret;
}

static int imx135_get_selection(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		sel->r = *v4l2_subdev_state_get_crop(state, 0);
		return 0;
	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.left = 0;
		sel->r.top = 0;
		sel->r.width = IMX135_PIXEL_ARRAY_WIDTH;
		sel->r.height = IMX135_PIXEL_ARRAY_HEIGHT;
		return 0;
	}
	return -EINVAL;
}

static int imx135_init_state(struct v4l2_subdev *sd, struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = { .width = imx135_modes[1].width, .height = imx135_modes[1].height },
	};

	return imx135_set_fmt(sd, state, &fmt);
}

static const struct v4l2_subdev_video_ops imx135_video_ops = {
	.s_stream = v4l2_subdev_s_stream_helper,
};

static const struct v4l2_subdev_pad_ops imx135_pad_ops = {
	.enum_mbus_code = imx135_enum_mbus_code,
	.enum_frame_size = imx135_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = imx135_set_fmt,
	.get_selection = imx135_get_selection,
	.enable_streams = imx135_enable_streams,
	.disable_streams = imx135_disable_streams,
};

static const struct v4l2_subdev_ops imx135_subdev_ops = {
	.video = &imx135_video_ops,
	.pad = &imx135_pad_ops,
};

static const struct v4l2_subdev_internal_ops imx135_internal_ops = {
	.init_state = imx135_init_state,
};

/* ----------------------------------------------------------------- probe */

static int imx135_check_endpoint(struct device *dev)
{
	struct v4l2_fwnode_endpoint ep = { .bus_type = V4L2_MBUS_CSI2_DPHY };
	struct fwnode_handle *fw;
	int ret;

	fw = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!fw)
		return dev_err_probe(dev, -EINVAL, "no endpoint\n");
	ret = v4l2_fwnode_endpoint_alloc_parse(fw, &ep);
	fwnode_handle_put(fw);
	if (ret)
		return dev_err_probe(dev, ret, "bad endpoint\n");

	if (ep.bus.mipi_csi2.num_data_lanes != IMX135_LANES)
		ret = dev_err_probe(dev, -EINVAL, "need %u data lanes\n", IMX135_LANES);
	else if (ep.nr_of_link_frequencies != 1 ||
		 ep.link_frequencies[0] != IMX135_LINK_FREQ)
		ret = dev_err_probe(dev, -EINVAL, "link-frequencies must be <%llu>\n",
				    IMX135_LINK_FREQ);
	v4l2_fwnode_endpoint_free(&ep);
	return ret;
}

static int imx135_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct imx135 *imx;
	unsigned long rate;
	u64 id = 0;
	unsigned int i;
	int ret;

	if (!allow_power)
		return dev_err_probe(dev, -EPERM,
				     "not powering the sensor: load with allow_power=1 (needs the user's yes)\n");

	imx = devm_kzalloc(dev, sizeof(*imx), GFP_KERNEL);
	if (!imx)
		return -ENOMEM;
	v4l2_i2c_subdev_init(&imx->sd, client, &imx135_subdev_ops);
	imx->sd.internal_ops = &imx135_internal_ops;

	ret = imx135_check_endpoint(dev);
	if (ret)
		return ret;

	imx->regmap = devm_cci_regmap_init_i2c(client, 16);
	if (IS_ERR(imx->regmap))
		return dev_err_probe(dev, PTR_ERR(imx->regmap), "regmap\n");

	imx->inck = devm_clk_get(dev, NULL);
	if (IS_ERR(imx->inck))
		return dev_err_probe(dev, PTR_ERR(imx->inck), "no inck clock\n");
	ret = clk_set_rate(imx->inck, IMX135_INCK_HZ);
	rate = clk_get_rate(imx->inck);
	if (ret || rate != IMX135_INCK_HZ)
		return dev_err_probe(dev, -EINVAL, "INCK is %lu Hz, need exactly %u: refusing\n",
				     rate, IMX135_INCK_HZ);

	for (i = 0; i < ARRAY_SIZE(imx135_supply_names); i++)
		imx->supplies[i].supply = imx135_supply_names[i];
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(imx->supplies), imx->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "supplies\n");

	imx->pinctrl = devm_pinctrl_get(dev);
	if (IS_ERR(imx->pinctrl))
		return dev_err_probe(dev, PTR_ERR(imx->pinctrl), "pinctrl\n");
	imx->pins_on = pinctrl_lookup_state(imx->pinctrl, "active");
	imx->pins_off = pinctrl_lookup_state(imx->pinctrl, "off");
	if (IS_ERR(imx->pins_on) || IS_ERR(imx->pins_off))
		return dev_err_probe(dev, -EINVAL, "pinctrl states active/off\n");

	/* First touch of GPIO 23 / 27: both start low (reset asserted, LDO off) */
	imx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(imx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(imx->reset_gpio), "reset gpio\n");
	imx->ldo_gpio = devm_gpiod_get(dev, "passport,ldo-en", GPIOD_OUT_LOW);
	if (IS_ERR(imx->ldo_gpio))
		return dev_err_probe(dev, PTR_ERR(imx->ldo_gpio), "ldo-en gpio\n");
	if (allow_af) {
		/*
		 * Until the camdt blob in use carries passport,af-en-gpios, give GPIO 26 of
		 * the TLMM through a lookup table (removed again right after the get).
		 */
		static struct gpiod_lookup_table af_lookup = {
			.dev_id = "4-0010",
			.table = {
				GPIO_LOOKUP("fd510000.pinctrl", 26, "passport,af-en",
					    GPIO_ACTIVE_HIGH),
				{ },
			},
		};
		bool lookup = !device_property_present(dev, "passport,af-en-gpios");

		if (lookup)
			gpiod_add_lookup_table(&af_lookup);
		imx->af_gpio = devm_gpiod_get_optional(dev, "passport,af-en", GPIOD_OUT_LOW);
		if (lookup)
			gpiod_remove_lookup_table(&af_lookup);
		if (IS_ERR(imx->af_gpio))
			return dev_err_probe(dev, PTR_ERR(imx->af_gpio), "af-en gpio\n");
		dev_info(dev, "AF/OIS supply GPIO %s\n", imx->af_gpio ? "in use" : "not in the dt");
	}

	ret = imx135_power_on(dev);
	if (ret)
		return dev_err_probe(dev, ret, "power on\n");

	ret = cci_read(imx->regmap, IMX135_REG_MODEL_ID, &id, NULL);
	if (ret || id != IMX135_MODEL_ID) {
		ret = dev_err_probe(dev, ret ?: -ENODEV, "model id 0x%04llx, want 0x%04x\n",
				    id, IMX135_MODEL_ID);
		goto err_power;
	}
	dev_info(dev, "IMX135 found (model id 0x%04llx)\n", id);

	ret = imx135_init_controls(imx);
	if (ret)
		goto err_power;

	imx->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	imx->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	imx->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&imx->sd.entity, 1, &imx->pad);
	if (ret)
		goto err_ctrls;

	imx->sd.state_lock = imx->ctrls.lock;
	if (imx->focus)
		imx135_af_dev = imx;
	ret = v4l2_subdev_init_finalize(&imx->sd);
	if (ret)
		goto err_entity;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);

	ret = v4l2_async_register_subdev_sensor(&imx->sd);
	if (ret)
		goto err_subdev;

	pm_runtime_set_autosuspend_delay(dev, 1000);
	pm_runtime_use_autosuspend(dev);
	pm_runtime_idle(dev);
	return 0;

err_subdev:
	pm_runtime_disable(dev);
	pm_runtime_set_suspended(dev);
	v4l2_subdev_cleanup(&imx->sd);
err_entity:
	media_entity_cleanup(&imx->sd.entity);
err_ctrls:
	v4l2_ctrl_handler_free(&imx->ctrls);
err_power:
	imx135_power_off(dev);
	return ret;
}

static void imx135_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx135 *imx = to_imx135(sd);

	if (imx135_af_dev == imx)
		imx135_af_dev = NULL;
	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&imx->ctrls);
	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		imx135_power_off(&client->dev);
	pm_runtime_set_suspended(&client->dev);
}

static DEFINE_RUNTIME_DEV_PM_OPS(imx135_pm_ops, imx135_power_off, imx135_power_on, NULL);

static const struct of_device_id imx135_of_match[] = {
	{ .compatible = "sony,imx135" },
	{ }
};
MODULE_DEVICE_TABLE(of, imx135_of_match);

static struct i2c_driver imx135_driver = {
	.driver = {
		.name = "imx135",
		.of_match_table = imx135_of_match,
		.pm = pm_ptr(&imx135_pm_ops),
	},
	.probe = imx135_probe,
	.remove = imx135_remove,
};
module_i2c_driver(imx135_driver);

MODULE_DESCRIPTION("Sony IMX135 bring-up driver (BlackBerry Passport)");
MODULE_LICENSE("GPL");
