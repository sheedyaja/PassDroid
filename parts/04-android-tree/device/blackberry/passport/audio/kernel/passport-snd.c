// SPDX-License-Identifier: GPL-2.0
/*
 * BlackBerry Passport sound card (part 08): speaker (card/passport-snd.c) plus
 *   - handset microphone capture: AMIC4 -> ADC4 -> DEC3 -> SLIM TX7 (codec port 6, channel 134) -> SLIMBUS_0_TX -> MultiMedia2
 *     MIC BIAS1 from CFILT1 at 2.0 V, external cap (BBAndroids msm8974-common.dtsi taiko_codec / sound routing)
 *   - earpiece route: SLIM RX1 -> RX1 MIX1 -> RX1 -> CLASS_H_DSM (HPHL_RX1) -> DAC1 -> EAR PA (gain NEG_12_DB only)
 *     Gated: module parameter ear_ok=0 by default. Class-H EAR steps from hammerhead's wcd9xxx-common.c.
 * Register sequences from Google's hammerhead kernel wcd9320.c / wcd9xxx-resmgr.c / wcd9xxx-slimslave.c (GPL-2.0).
 * Speaker and mic worked on the phone, boot 35 (parts/08-audio/STATUS-2026-12-12.md sections 9-10).
 * The earpiece was NOT heard on boot 35: keep ear_ok=0 (default).
 *
 * WCD9320 bring-up helper for tests, driven from a root shell:
 *   echo "r REG" / "w REG MASK VAL" / "i REG VAL" (interface device) / "la" / "clk 1|0" / "play 1|0"
 *     > /sys/module/passport_wcd/parameters/cmd        (numbers in hex; answers in the kernel log)
 */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/slimbus.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

#define BASE 0x800
static struct slim_device *codec, *ifd;
static struct clk *mclk;
static bool mclk_on;
static struct slim_stream_runtime *rt;
static DEFINE_MUTEX(lock);

static int rd(struct slim_device *s, u32 reg, u8 *v)
{
	return slim_read(s, BASE + reg, 1, v);
}
static int wr(struct slim_device *s, u32 reg, u8 v)
{
	return slim_write(s, BASE + reg, 1, &v);
}

static int set_clk(int on)
{
	struct of_phandle_args a = { .args_count = 1, .args = { 46 } }; /* RPM_SMD_DIV_CLK1 */
	int ret = 0;

	if (!mclk) {
		struct clk *c;

		a.np = of_find_compatible_node(NULL, NULL, "qcom,rpmcc-msm8974");
		if (!a.np)
			return -ENODEV;
		c = of_clk_get_from_provider(&a);
		if (IS_ERR(c))
			return PTR_ERR(c);
		mclk = c;
	}
	if (on && !mclk_on) {
		ret = clk_prepare_enable(mclk);
		mclk_on = !ret;
	} else if (!on && mclk_on) {
		clk_disable_unprepare(mclk);
		mclk_on = false;
	}
	pr_info("wcd: mclk %d ret %d rate %lu\n", mclk_on, ret, clk_get_rate(mclk));
	return ret;
}

static int play(int on)
{
	static unsigned int chs[] = { 144 };
	struct slim_stream_config cfg = {
		.rate = 48000, .bps = 16, .ch_count = 1, .chs = chs, .port_mask = BIT(16),
		.direction = SNDRV_PCM_STREAM_PLAYBACK,
	};
	int ret;

	if (on) {
		if (rt)
			return -EBUSY;
		ret = wr(ifd, 0x180, 1);	/* RX_PORT_MULTI_CHANNEL_0, port 16 */
		if (!ret)
			ret = wr(ifd, 0x40, 5);	/* water mark 12 bytes, enable */
		if (ret)
			return ret;
		rt = slim_stream_allocate(codec, "passport-rx");
		if (!rt)
			return -ENOMEM;
		ret = slim_stream_prepare(rt, &cfg);
		pr_info("wcd: stream prepare %d\n", ret);
		if (!ret)
			ret = slim_stream_enable(rt);
		pr_info("wcd: stream enable %d\n", ret);
		return ret;
	}
	if (!rt)
		return 0;
	slim_stream_disable(rt);
	slim_stream_unprepare(rt);
	slim_stream_free(rt);
	rt = NULL;
	return 0;
}

static int cmd_set(const char *p, const struct kernel_param *kp)
{
	u32 a, b, c;
	u8 v = 0;
	int ret = -EINVAL;

	mutex_lock(&lock);
	if (sscanf(p, "clk %x", &a) == 1) {
		ret = set_clk(a);
	} else if (!codec || !ifd) {
		ret = -ENODEV;
	} else if (!strncmp(p, "la", 2)) {
		ret = slim_get_logical_addr(ifd);
		c = slim_get_logical_addr(codec);
		pr_info("wcd: la ifd %d %x codec %d %x\n", ret, ifd->laddr, (int)c, codec->laddr);
		if (!ret)
			ret = c;
	} else if (sscanf(p, "play %x", &a) == 1) {
		ret = play(a);
	} else if (sscanf(p, "r %x", &a) == 1 && a < 0x400) {
		ret = rd(codec, a, &v);
		pr_info("wcd: r %03x = %02x (%d)\n", a, v, ret);
	} else if (sscanf(p, "i %x %x", &a, &b) == 2 && a < 0x400 && b < 0x100) {
		ret = wr(ifd, a, b);
	} else if (sscanf(p, "q %x", &a) == 1 && a < 0x400) {
		ret = rd(ifd, a, &v);
		pr_info("wcd: if %03x = %02x (%d)\n", a, v, ret);
	} else if (sscanf(p, "w %x %x %x", &a, &b, &c) == 3 && a < 0x400 && b < 0x100 && c < 0x100) {
		ret = b == 0xff ? 0 : rd(codec, a, &v);
		if (!ret)
			ret = wr(codec, a, (v & ~b) | (c & b));
		if (ret)
			pr_info("wcd: w %03x failed %d\n", a, ret);
	}
	mutex_unlock(&lock);
	return ret;
}
static const struct kernel_param_ops cmd_ops = { .set = cmd_set };
module_param_cb(cmd, &cmd_ops, NULL, 0200);

struct w3 { u16 reg; u8 mask, val; };
static const struct w3 codec_init[] = {
	{ 0x0, 0xff, 0x2 },
	{ 0x314, 0xff, 0x3 },
	{ 0x1be, 0xff, 0x5 },
	{ 0x2b4, 0xff, 0x78 },
	{ 0x2bc, 0xff, 0x78 },
	{ 0x2c4, 0xff, 0x78 },
	{ 0x2cc, 0xff, 0x78 },
	{ 0x2d4, 0xff, 0x78 },
	{ 0x2dc, 0xff, 0x78 },
	{ 0x2e4, 0xff, 0x78 },
	{ 0x2b5, 0xff, 0xa0 },
	{ 0x2bd, 0xff, 0xa0 },
	{ 0x2c5, 0xff, 0x80 },
	{ 0x2cd, 0xff, 0x80 },
	{ 0x2d5, 0xff, 0x80 },
	{ 0x2dd, 0xff, 0x80 },
	{ 0x2e5, 0xff, 0x80 },
	{ 0x150, 0xff, 0xf1 },
	{ 0x3e0, 0xff, 0x0 },
	{ 0x3e1, 0xff, 0x0 },
	{ 0x3e2, 0xff, 0x0 },
	{ 0x3e3, 0xff, 0x3 },
	{ 0x3e4, 0xff, 0x0 },
	{ 0x3e5, 0xff, 0x0 },
	{ 0x3e6, 0xff, 0x0 },
	{ 0x3e7, 0xff, 0x0 },
	{ 0x3e8, 0xff, 0x0 },
	{ 0x3e9, 0xff, 0x0 },
	{ 0x3ea, 0xff, 0x0 },
	{ 0x3eb, 0xff, 0x40 },
	{ 0x27e, 0xff, 0x0 },
	{ 0x308, 0xff, 0x0 },
	{ 0x30c, 0xff, 0x0 },
	{ 0x3b2, 0xff, 0x1 },
	{ 0x153, 0xff, 0x2 },
	{ 0x155, 0xff, 0x2 },
	{ 0x156, 0xff, 0x44 },
	{ 0x15d, 0xff, 0x2 },
	{ 0x15f, 0xff, 0x2 },
	{ 0x160, 0xff, 0x44 },
	{ 0x167, 0xff, 0x2 },
	{ 0x169, 0xff, 0x2 },
	{ 0x16a, 0xff, 0x44 },
	{ 0x183, 0xff, 0xce },
	{ 0x186, 0xff, 0x8 },
	{ 0x18c, 0xff, 0x51 },
	{ 0x198, 0xff, 0x10 },
	{ 0x1a5, 0xff, 0xa4 },
	{ 0x1a6, 0xff, 0x7a },
	{ 0x1aa, 0xff, 0x69 },
	{ 0x1ac, 0xff, 0xda },
	{ 0x1ad, 0xff, 0x15 },
	{ 0x1ba, 0xff, 0x76 },
	{ 0x1c2, 0xff, 0xc0 },
	{ 0x1c6, 0xff, 0x78 },
	{ 0x1ce, 0xff, 0x2 },
	{ 0x1d2, 0xff, 0x2 },
	{ 0x1d6, 0xff, 0x2 },
	{ 0x1da, 0xff, 0x2 },
	{ 0x1e2, 0xff, 0x97 },
	{ 0x1e3, 0xff, 0x1 },
	{ 0x1e4, 0xff, 0x0 },
	{ 0x223, 0xff, 0x48 },
	{ 0x22b, 0xff, 0x48 },
	{ 0x233, 0xff, 0x48 },
	{ 0x23b, 0xff, 0x48 },
	{ 0x243, 0xff, 0x48 },
	{ 0x24b, 0xff, 0x48 },
	{ 0x253, 0xff, 0x48 },
	{ 0x25b, 0xff, 0x48 },
	{ 0x263, 0xff, 0x48 },
	{ 0x26b, 0xff, 0x48 },
	{ 0x2b3, 0xff, 0x8 },
	{ 0x2bb, 0xff, 0x8 },
	{ 0x2c3, 0xff, 0x8 },
	{ 0x2cb, 0xff, 0x8 },
	{ 0x2d3, 0xff, 0x8 },
	{ 0x2db, 0xff, 0x8 },
	{ 0x2e3, 0xff, 0x8 },
	{ 0x2fa, 0xff, 0x0 },
	{ 0x361, 0xff, 0x0 },
	{ 0x362, 0xff, 0x0 },
	{ 0x363, 0xff, 0x0 },
	{ 0x364, 0xff, 0x0 },
	{ 0x365, 0xff, 0x0 },
	{ 0x36b, 0xff, 0x37 },
	{ 0x36c, 0xff, 0x7f },
	{ 0x1aa, 0xe1, 0x61 },
	{ 0x1a0, 0xff, 0xff },
	{ 0x1af, 0x1, 0x1 },
	{ 0x1b5, 0x1, 0x1 },
	{ 0x1ae, 0x20, 0x20 },
	{ 0x1b4, 0x20, 0x20 },
	{ 0x1cd, 0x20, 0x20 },
	{ 0x1d1, 0x20, 0x20 },
	{ 0x1d5, 0x20, 0x20 },
	{ 0x1d9, 0x20, 0x20 },
	{ 0x1e0, 0x4, 0x4 },
	{ 0x3a3, 0x30, 0x20 },
	{ 0x3a4, 0x30, 0x20 },
	{ 0x3a5, 0x30, 0x20 },
	{ 0x3a6, 0x30, 0x20 },
	{ 0x3a7, 0x30, 0x20 },
	{ 0x3a8, 0x30, 0x20 },
	{ 0x3a9, 0x60, 0x40 },
	{ 0x3aa, 0x60, 0x40 },
	{ 0x3ab, 0x60, 0x40 },
	{ 0x3ac, 0x60, 0x40 },
	{ 0x223, 0x8, 0x0 },
	{ 0x22b, 0x8, 0x0 },
	{ 0x233, 0x8, 0x0 },
	{ 0x23b, 0x8, 0x0 },
	{ 0x243, 0x8, 0x0 },
	{ 0x24b, 0x8, 0x0 },
	{ 0x253, 0x8, 0x0 },
	{ 0x25b, 0x8, 0x0 },
	{ 0x263, 0x8, 0x0 },
	{ 0x26b, 0x8, 0x0 },
	{ 0x36b, 0x3f, 0x37 },
	{ 0x373, 0x3f, 0x37 },
	{ 0x37b, 0x3f, 0x37 },
	{ 0x36c, 0x7f, 0x7f },
	{ 0x374, 0x7f, 0x7f },
	{ 0x37c, 0x7f, 0x7f },
	{ 0x1ac, 0xff, 0xdb },
	{ 0x1ad, 0xff, 0x58 },
	{ 0x1a9, 0xff, 0x1a },
	{ 0x1a5, 0xff, 0x24 },
	{ 0x193, 0xff, 0xfc },
	{ 0x104, 0xff, 0x4 },
	{ 0x3b2, 0xf, 0x8 },
};

static int upd(u32 reg, u8 mask, u8 val)
{
	u8 v = 0;
	int ret = mask == 0xff ? 0 : rd(codec, reg, &v);

	return ret ?: wr(codec, reg, (v & ~mask) | (val & mask));
}

/* Speaker level, kept low on purpose: line-out gain register (0x34 = lowest, 0x24 = BB10's own) and digital volume. */
static int lo_gain = 0x34;
static int dvol_db = -20;
static int dvol_set(const char *p, const struct kernel_param *kp)
{
	static const u16 r[] = { 0x2c7, 0x2cf, 0x2d7, 0x2df };
	int v, i, ret = kstrtoint(p, 0, &v);

	if (ret || v < -84 || v > 0)
		return -EINVAL;
	mutex_lock(&lock);
	dvol_db = v;
	for (i = 0; rt && codec && i < 4; i++)
		wr(codec, r[i], (u8)v);
	mutex_unlock(&lock);
	return 0;
}
static const struct kernel_param_ops dvol_ops = { .set = dvol_set, .get = param_get_int };
module_param_cb(dvol_db, &dvol_ops, &dvol_db, 0644);

static int gain_set(const char *p, const struct kernel_param *kp)
{
	int v, ret = kstrtoint(p, 0, &v);

	/* never above BB10's own level */
	if (ret || v < 0x24 || v > 0x34)
		return -EINVAL;
	lo_gain = v;
	return 0;
}
static const struct kernel_param_ops gain_ops = { .set = gain_set, .get = param_get_int };
module_param_cb(lo_gain, &gain_ops, &lo_gain, 0644);

static void __iomem *tlmm;	/* 0xfd511000 */
#define AMP_EN		0x604	/* GPIO 96 */
#define BOOST_CFG	0x670	/* GPIO 103: 5 V for the amplifier */
#define BOOST_EN	0x674
static u32 boost_cfg;
static bool spk_on, path_on, codec_ready;

static int codec_setup(void)
{
	int i, ret;

	upd(0x88, 0xff, 4); upd(0x80, 0xff, 0); msleep(10); upd(0x80, 0xff, 3); upd(0x88, 0xff, 3);
	for (i = 0; i < ARRAY_SIZE(codec_init); i++) {
		ret = upd(codec_init[i].reg, codec_init[i].mask, codec_init[i].val);
		if (ret)
			return ret;
	}
	upd(0x101, 0x80, 0x80); upd(0x101, 4, 4); upd(0x101, 1, 1); msleep(2); upd(0x101, 0x80, 0);
	upd(0x108, 8, 0); upd(0x108, 0xc, 4); upd(0x108, 1, 1); msleep(2); upd(0x109, 2, 0); upd(0x109, 4, 4); upd(0x311, 1, 1);
	upd(0x3ae, 3, 2);
	for (i = 0x30; i < 0x34; i++)
		wr(ifd, i, 0xff);
	return 0;
}

static void spk_down(void)
{
	if (!spk_on)
		return;
	writel(0, tlmm + AMP_EN);
	writel(0, tlmm + BOOST_EN);
	writel(boost_cfg, tlmm + BOOST_CFG);
	spk_on = false;
	/*
	 * Only the amplifier goes off. The codec path and the SLIMbus stream stay up until the module goes: cutting either
	 * while the ADSP still sends overflows the codec's port, and it stays silent until the codec is reset.
	 */
	pr_info("wcd: speaker off\n");
}

/* Class-H supply for the line outs: buck 1.8 V, NCP level 5 (hammerhead wcd9xxx_clsh_state_lo, buck not 1.8 V branch) */
static void lo_supply(void)
{
	upd(0x185, 2, 2); upd(0x184, 0xff, 0xe6); upd(0x181, 4, 4); upd(0x181, 8, 0); upd(0x183, 8, 0); upd(0x183, 4, 0);
	upd(0x181, 0x80, 0x80); msleep(2);
	upd(0x194, 0xf, 5); upd(0x194, 0x20, 0x20); upd(0x192, 0x40, 0); upd(0x192, 1, 1); msleep(2);
	upd(0x185, 1, 1); upd(0x185, 0xfc, 8); upd(0x181, 4, 0);
}

/* The codec path has to run before the ADSP starts sending, or its SLIMbus port overflows and stays silent. */
static int path_up(void)
{
	static const u16 iir[] = { 0x386, 0x388, 0x38a, 0x38c }, bps[] = { 0x2c4, 0x2cc, 0x2d4, 0x2dc };
	static const u16 gn[] = { 0x1cd, 0x1d1, 0x1d5, 0x1d9 }, pa[] = { 0x1cf, 0x1d3, 0x1d7, 0x1db };
	int i, ret;

	if (path_on)
		return 0;
	if (!codec || !ifd)
		return -ENODEV;
	if (!rt)
		wr(ifd, 0x40, 0);
	boost_cfg = readl(tlmm + BOOST_CFG);
	if (boost_cfg > 3 && boost_cfg != 0x200) {
		pr_err("wcd: GPIO 103 in unexpected state %x\n", boost_cfg);
		return -EBUSY;
	}
	if (!codec_ready) {
		ret = codec_setup();
		if (ret)
			return ret;
		codec_ready = true;
	}
	ret = upd(0x1a2, 0x80, 0x80);
	if (ret)
		return ret;
	for (i = 0; i < 4; i++) {
		upd(iir[i], 0xf, 5);
		upd(bps[i], 0xe0, 0x60);
	}
	upd(0x301, 0x3c, 0x3c); upd(0x301, 0x3c, 0); upd(0x30f, 0x3c, 0x3c); upd(0x3b1, 6, 6);
	for (i = 0; i < 4; i++)
		upd(gn[i], 0x3f, lo_gain);
	for (i = 0; i < 4; i++) {
		upd(pa[i], 0x40, 0x40);
		upd(pa[i], 0x80, 0x80);
	}
	lo_supply();
	upd(0x1ca, 0xf, 0xf); msleep(50);
	path_on = true;
	return 0;
}

static void port_state(const char *when)
{
	u8 a = 0, b = 0;

	rd(ifd, 0x34, &a);
	rd(ifd, 0x60, &b);
	pr_info("wcd: port %s: int %02x cause %02x\n", when, a, b);
}

static int spk_up(void)
{
	static const u16 vol[] = { 0x2c7, 0x2cf, 0x2d7, 0x2df };
	int i, ret;

	if (spk_on)
		return 0;
	if (!path_on || !codec || !ifd)
		return -ENODEV;
	for (i = 0x38; i < 0x3c; i++)
		wr(ifd, i, 0xff);	/* clear old port interrupts */
	port_state("before");
	ret = rt ? 0 : play(1);
	port_state("after");
	msleep(20);
	spk_on = true;
	if (ret) {
		spk_down();
		return ret;
	}
	for (i = 0; i < 4; i++)
		wr(codec, vol[i], (u8)dvol_db);
	writel(0, tlmm + BOOST_EN); writel(0x200, tlmm + BOOST_CFG); writel(2, tlmm + BOOST_EN);
	msleep(20);
	writel(2, tlmm + AMP_EN);
	pr_info("wcd: speaker on, gain %x, %d dB\n", lo_gain, dvol_db);
	return 0;
}

/*
 * ---- Earpiece (draft) ----
 * Output route: 0 = speaker (line outs + amplifier), 1 = earpiece. The amplifier (GPIO 96) and the 5 V (GPIO 103) stay off
 * while route = 1. Both outputs use the same SLIMbus stream (SLIM RX1, port 16, channel 144): only the codec path changes.
 */
static int route;
static bool ear_ok;		/* second gate: must be set by hand after the user's OK */
static int ear_dvol_db = -30;	/* RX1 digital volume, dB; never above -20 until a BB10 value is read */
static bool ear_on;
module_param(ear_ok, bool, 0644);

static int route_set(const char *p, const struct kernel_param *kp)
{
	int v, ret = kstrtoint(p, 0, &v);

	if (ret || v < 0 || v > 1)
		return -EINVAL;
	mutex_lock(&lock);
	ret = (spk_on || ear_on) ? -EBUSY : 0;	/* change the route only while no stream plays */
	if (!ret)
		route = v;
	mutex_unlock(&lock);
	return ret;
}
static const struct kernel_param_ops route_ops = { .set = route_set, .get = param_get_int };
module_param_cb(route, &route_ops, &route, 0644);

static int ear_dvol_set(const char *p, const struct kernel_param *kp)
{
	int v, ret = kstrtoint(p, 0, &v);

	if (ret || v < -84 || v > -20)
		return -EINVAL;
	mutex_lock(&lock);
	ear_dvol_db = v;
	if (ear_on && codec)
		wr(codec, 0x2b7, (u8)v);
	mutex_unlock(&lock);
	return 0;
}
static const struct kernel_param_ops ear_dvol_ops = { .set = ear_dvol_set, .get = param_get_int };
module_param_cb(ear_dvol_db, &ear_dvol_ops, &ear_dvol_db, 0644);

/*
 * Class-H controller for the EAR PA, from hammerhead's wcd9xxx-common.c (GPL-2.0, The Linux Foundation;
 * ~/passport-root/audio/ref/dl-common): wcd9xxx_clsh_state_ear (PRE_DAC), wcd9xxx_clsh_enable_post_pa (POST_PA).
 * Hammerhead has no LO+EAR state, so EAR replaces the line-out supply while it runs; on the way down, the line-out
 * supply comes back (lo_supply) instead of hammerhead's turnoff_postpa, because our line-out path stays up.
 */
static void clsh_ear_on(void)
{
	static const u8 k[] = { 0x1b, 0x00, 0x2d, 0x00, 0x36, 0x00, 0x37, 0x00 };
	int i;

	/* wcd9xxx_cfg_clsh_buck */
	upd(0x18c, 0x0b, 0x00); upd(0x189, 0xf0, 0x50); upd(0x18b, 0x03, 0x00); upd(0x18b, 0x0b, 0x00);
	/* wcd9xxx_cfg_clsh_param_common */
	upd(0x323, 0x03, 0x00); upd(0x323, 0x0c, 0x04); upd(0x323, 0x10, 0x00);
	upd(0x321, 0x03, 0x01); upd(0x321, 0x0c, 0x04); upd(0x321, 0xf0, 0x30);
	upd(0x322, 0xf0, 0x30); upd(0x322, 0x0f, 0x0b);
	upd(0x320, 0x20, 0x20); upd(0x320, 0x02, 0x02);
	/* wcd9xxx_cfg_clsh_param_ear (EAR load assumed 10.7 ohm there) */
	upd(0x320, 0x80, 0x00);
	upd(0x32e, 0x3f, 0x0d); upd(0x330, 0x3f, 0x3a); upd(0x325, 0x3f, 0x26); upd(0x327, 0x3f, 0x2c);
	upd(0x32c, 0xff, 0xa9); upd(0x32d, 0xff, 0x07);
	upd(0x328, 0x80, 0x00); upd(0x328, 0x0f, 0x08);
	for (i = 0; i < ARRAY_SIZE(k); i++)
		wr(codec, 0x329, k[i]);
	upd(0x320, 0x01, 0x01);		/* class-H block */
	upd(0x30c, 0x01, 0x01);		/* charge pump */
	upd(0x320, 0x02, 0x02);		/* ANC delay */
	upd(0x320, 0x10, 0x10);		/* EAR computation */
	/* wcd9xxx_enable_buck_mode(BUCK_VREF_2V) */
	upd(0x185, 0x02, 0x02); upd(0x184, 0xff, 0xff); upd(0x181, 0x04, 0x04); upd(0x181, 0x08, 0x00);
	upd(0x183, 0x04, 0x00); upd(0x183, 0x08, 0x00); upd(0x181, 0x80, 0x80);
	usleep_range(50, 60);
	/* wcd9xxx_set_fclk_enable_ncp(NCP_FCLK_LEVEL_8) */
	upd(0x194, 0x10, 0x00); upd(0x194, 0x0f, 0x08); upd(0x194, 0x20, 0x20); upd(0x192, 0x01, 0x01);
	usleep_range(50, 60);
}

static void clsh_ear_post_pa(void)
{
	upd(0x185, 0x02, 0x00); upd(0x194, 0x20, 0x00); upd(0x183, 0x04, 0x04); upd(0x183, 0x08, 0x08);
}

static void clsh_ear_off(void)
{
	upd(0x320, 0x10, 0x00);		/* EAR computation off */
	upd(0x30c, 0x01, 0x00);		/* charge pump off (only EAR asked for it) */
	upd(0x320, 0x01, 0x00);		/* class-H block off */
	lo_supply();			/* back to the line-out supply */
}

static const u16 lo_vol[] = { 0x2c7, 0x2cf, 0x2d7, 0x2df };	/* RX3-RX6 digital volume */

static int ear_up(void)
{
	int i, ret;

	if (ear_on)
		return 0;
	if (!ear_ok || !path_on)
		return -EPERM;
	upd(0x380, 0x0f, 0x05);		/* CONN_RX1_B1: RX1 MIX1 INP1 = RX1 */
	upd(0x301, 0x01, 0x01);		/* CLK_RX_RESET: RX1 interpolator reset ... */
	upd(0x301, 0x01, 0x00);		/* ... released */
	upd(0x30f, 0x01, 0x01);		/* CLK_RX_B1: RX1 MIX2 clock on */
	wr(codec, 0x2b7, (u8)ear_dvol_db);	/* RX1 digital volume */
	upd(0x2b5, 0x20, 0x20);		/* RX1_B6: RX1 CHAIN */
	upd(0x3b0, 0x30, 0x10);		/* CONN_CLSH: DSM = HPHL_RX1 */
	upd(0x3b0, 0x0c, 0x04);		/* ZOH mux for DSM_HPHL_RX1 */
	upd(0x1a2, 0x80, 0x80);		/* RX_COM_BIAS */
	upd(0x1bd, 0xe0, 0xe0);		/* EAR gain NEG_12_DB, the lowest */
	ret = rt ? 0 : play(1);		/* SLIM RX1 stream; stays up afterwards, like the speaker's (see spk_down) */
	if (ret)
		goto off;
	for (i = 0; i < 4; i++)
		wr(codec, lo_vol[i], (u8)-84);	/* line outs silent (their amplifier is off anyway) */
	clsh_ear_on();
	upd(0x1bc, 0x40, 0x40);		/* DAC1 */
	upd(0x1bc, 0x20, 0x20);		/* DAC1 switch (CLASS_H_DSM -> DAC1) */
	upd(0x1bc, 0x10, 0x10);		/* EAR PA */
	clsh_ear_post_pa();
	usleep_range(5000, 6000);
	ear_on = true;
	pr_info("wcd: earpiece on, %d dB, EAR -12 dB\n", ear_dvol_db);
	return 0;
off:
	upd(0x1bc, 0x70, 0x00);
	upd(0x3b0, 0x3c, 0x00);
	upd(0x30f, 0x01, 0x00);
	pr_info("wcd: earpiece refused %d\n", ret);
	return ret;
}

static void ear_down(void)
{
	int i;

	if (!ear_on)
		return;
	wr(codec, 0x2b7, (u8)-84);	/* mute first */
	upd(0x1bc, 0x10, 0x00);		/* EAR PA off */
	usleep_range(5000, 6000);
	clsh_ear_off();
	upd(0x1bc, 0x60, 0x00);		/* DAC1 and its switch off */
	upd(0x3b0, 0x3c, 0x00);
	upd(0x30f, 0x01, 0x00);
	for (i = 0; i < 4; i++)
		wr(codec, lo_vol[i], (u8)dvol_db);	/* line outs back to the speaker level (amp still off) */
	ear_on = false;
	pr_info("wcd: earpiece off\n");
}

static int out_up(void)
{
	return route ? ear_up() : spk_up();
}
static void out_down(void)
{
	ear_down();
	spk_down();
}

static int spk_prepare(struct snd_pcm_substream *ss, struct snd_soc_dai *dai)
{
	int ret;

	mutex_lock(&lock);
	dev_info(dai->dev, "prepare route %d\n", route);
	ret = out_up();
	mutex_unlock(&lock);
	if (ret)
		dev_err(dai->dev, "speaker start failed %d\n", ret);
	return ret;
}
static int spk_hw_free(struct snd_pcm_substream *ss, struct snd_soc_dai *dai)
{
	mutex_lock(&lock);
	out_down();
	mutex_unlock(&lock);
	return 0;
}
static void spk_shutdown(struct snd_pcm_substream *ss, struct snd_soc_dai *dai)
{
	spk_hw_free(ss, dai);
}

/*
 * ---- Handset microphone (draft) ----
 * AMIC4 -> ADC4 -> DEC3 -> SLIM TX7 (codec TX port 6, shared channel 128 + 6 = 134) -> AFE SLIMBUS_0_TX -> MultiMedia2.
 * Silent by design: nothing here drives an output. MIC BIAS1 = CFILT1 at 2.0 V with LDO_H at 3.0 V (k = 27).
 */
static struct slim_stream_runtime *rt_tx;
static bool mic_on;
static int adc4_gain = 14;	/* "ADC4 Volume" 0..19; 19 (BBAndroids) clipped close speech on 2026-12-12, 14 gave peak -19 dBFS */
module_param(adc4_gain, int, 0644);

static int mic_stream(int on)
{
	static unsigned int chs[] = { 134 };
	struct slim_stream_config cfg = {
		.rate = 48000, .bps = 16, .ch_count = 1, .chs = chs, .port_mask = BIT(6),
		.direction = SNDRV_PCM_STREAM_CAPTURE,
	};
	int ret;

	if (!on) {
		if (rt_tx) {
			slim_stream_disable(rt_tx);
			slim_stream_unprepare(rt_tx);
			slim_stream_free(rt_tx);
			rt_tx = NULL;
		}
		wr(ifd, 0x118, 0);	/* TX_PORT_MULTI_CHANNEL_0(6) */
		wr(ifd, 0x056, 0);	/* TX port 6 config: off */
		return 0;
	}
	if (rt_tx)
		return -EBUSY;
	ret = wr(ifd, 0x118, BIT(6));	/* TX_PORT_MULTI_CHANNEL_0(6): channel slot 6 */
	if (!ret)
		ret = wr(ifd, 0x119, 0);	/* TX_PORT_MULTI_CHANNEL_1(6) */
	if (!ret)
		ret = wr(ifd, 0x056, 5);	/* TX port 6: water mark 12 bytes, enable */
	if (ret)
		return ret;
	rt_tx = slim_stream_allocate(codec, "passport-tx");
	if (!rt_tx)
		return -ENOMEM;
	ret = slim_stream_prepare(rt_tx, &cfg);
	if (!ret)
		ret = slim_stream_enable(rt_tx);
	pr_info("wcd: tx stream %d\n", ret);
	return ret;
}

static int mic_up(void)
{
	int ret;

	if (mic_on)
		return 0;
	if (!codec || !ifd)
		return -ENODEV;
	if (adc4_gain < 0 || adc4_gain > 19)
		return -EINVAL;
	if (!codec_ready) {
		/* the same silent defaults, bandgap and clock setup the speaker path uses; drives no output */
		ret = codec_setup();
		if (ret)
			return ret;
		codec_ready = true;
	}
	upd(0x30c, 0x04, 0x04);		/* CDC_CLK_OTHR: CDC_CONN */
	/* LDO_H 3.0 V, then on (bandgap and clock block are already up for the speaker path) */
	upd(0x110, 0x0c, 0x0c);
	upd(0x110, 0x80, 0x80);
	usleep_range(1000, 1100);
	/* MIC BIAS1: CFILT1 = 2.0 V (k 27), CFILT1 selected, external bypass cap */
	upd(0x129, 0xfc, 27 << 2);
	upd(0x12b, 0x60, 0x00);
	upd(0x12b, 0x1e, 0x00);
	upd(0x128, 0x80, 0x80);		/* CFILT1 on */
	upd(0x12b, 0x80, 0x80);		/* MIC BIAS1 on */
	msleep(20);
	/* ADC4 (Taiko 2.x: enable bit 7 of CDC_TX_4_GAIN, init pulse on TX_3_4_TEST_CTL bit 6) */
	upd(0x30c, 0x02, 0x02);		/* ADC block clock */
	upd(0x162, 0x40, 0x40);
	upd(0x15f, 0x7c, adc4_gain << 2);
	upd(0x15f, 0x80, 0x80);
	upd(0x162, 0x40, 0x00);
	/* DEC3 = ADC4, high-pass 150 Hz, decimator on, unmute */
	upd(0x393, 0x30, 0x20);		/* CONN_TX_B1: DEC3 MUX = ADC4 */
	upd(0x232, 0x01, 0x01);		/* TX3 digital mute */
	upd(0x302, 0x04, 0x04);		/* TX_RESET_B1: DEC3 reset ... */
	upd(0x302, 0x04, 0x00);		/* ... released */
	upd(0x233, 0x30, 0x10);		/* TX3_MUX_CTL: HPF cut-off 150 Hz */
	upd(0x233, 0x08, 0x00);		/* HPF on */
	upd(0x30a, 0x04, 0x04);		/* CLK_TX_CLK_EN_B1: DEC3 clock */
	upd(0x3a9, 0x1f, 10);		/* CONN_TX_SB_B7: SLIM TX7 MUX = DEC3 */
	ret = mic_stream(1);
	if (ret) {
		pr_err("wcd: tx stream failed %d\n", ret);
		goto off;
	}
	wr(codec, 0x231, 0);		/* TX3 digital gain 0 dB */
	upd(0x232, 0x01, 0x00);		/* unmute */
	mic_on = true;
	pr_info("wcd: mic on, ADC4 gain %d\n", adc4_gain);
	return 0;
off:
	mic_on = true;
	return ret;	/* caller runs mic_down() */
}

static void mic_down(void)
{
	if (!mic_on)
		return;
	upd(0x232, 0x01, 0x01);		/* mute */
	mic_stream(0);
	upd(0x3a9, 0x1f, 0);
	upd(0x30a, 0x04, 0x00);
	upd(0x233, 0x08, 0x08);		/* HPF bypass, as at reset */
	upd(0x15f, 0x80, 0x00);		/* ADC4 off */
	upd(0x30c, 0x02, 0x00);
	upd(0x12b, 0x80, 0x00);		/* MIC BIAS1 off */
	upd(0x128, 0x80, 0x00);		/* CFILT1 off */
	upd(0x110, 0x80, 0x00);		/* LDO_H off */
	mic_on = false;
	pr_info("wcd: mic off\n");
}

/*
 * Runs as the BE link's prepare, before the DAI prepares: mainline q6afe-dai starts the AFE port in its own DAI
 * prepare, and the codec's TX port (watermark, enable, channel) must be set before that (xperia-sirius README, point 3).
 */
static int mic_link_prepare(struct snd_pcm_substream *ss)
{
	int ret;

	mutex_lock(&lock);
	ret = mic_up();
	if (ret)
		mic_down();
	mutex_unlock(&lock);
	return ret;
}
static int mic_hw_free(struct snd_pcm_substream *ss, struct snd_soc_dai *dai)
{
	mutex_lock(&lock);
	mic_down();
	mutex_unlock(&lock);
	return 0;
}
static void mic_shutdown(struct snd_pcm_substream *ss, struct snd_soc_dai *dai)
{
	mic_hw_free(ss, dai);
}
static const struct snd_soc_dai_ops mic_ops = { .hw_free = mic_hw_free, .shutdown = mic_shutdown };

static const struct snd_soc_dai_ops spk_ops = { .prepare = spk_prepare, .hw_free = spk_hw_free, .shutdown = spk_shutdown };
static struct snd_soc_dai_driver spk_dai[] = {
	{
		.name = "passport-spk",
		.ops = &spk_ops,
		.playback = {
			.stream_name = "Speaker Playback", .channels_min = 1, .channels_max = 1,
			.rates = SNDRV_PCM_RATE_48000, .formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
	}, {
		.name = "passport-mic",
		.ops = &mic_ops,
		.capture = {
			.stream_name = "Mic Capture", .channels_min = 1, .channels_max = 1,
			.rates = SNDRV_PCM_RATE_48000, .formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
	},
};
static const struct snd_soc_dapm_widget spk_w[] = { SND_SOC_DAPM_OUTPUT("SPK"), SND_SOC_DAPM_INPUT("MIC") };
static const struct snd_soc_dapm_route spk_r[] = { { "SPK", NULL, "Speaker Playback" }, { "Mic Capture", NULL, "MIC" } };
static const struct snd_soc_component_driver spk_comp = {
	.dapm_widgets = spk_w, .num_dapm_widgets = ARRAY_SIZE(spk_w),
	.dapm_routes = spk_r, .num_dapm_routes = ARRAY_SIZE(spk_r),
	.idle_bias_on = 1,
};

static int be_fixup(struct snd_soc_pcm_runtime *rtd, struct snd_pcm_hw_params *params)
{
	struct snd_interval *rate = hw_param_interval(params, SNDRV_PCM_HW_PARAM_RATE);
	struct snd_interval *ch = hw_param_interval(params, SNDRV_PCM_HW_PARAM_CHANNELS);

	rate->min = rate->max = 48000;
	ch->min = ch->max = 1;
	snd_mask_none(hw_param_mask(params, SNDRV_PCM_HW_PARAM_FORMAT));
	params_set_format(params, SNDRV_PCM_FORMAT_S16_LE);
	return 0;
}
static int be_hw_params(struct snd_pcm_substream *ss, struct snd_pcm_hw_params *params)
{
	static const unsigned int ch[] = { 144 };

	return snd_soc_dai_set_channel_map(snd_soc_rtd_to_cpu(snd_soc_substream_to_rtd(ss), 0), 0, NULL, 1, ch);
}
static int be_prepare(struct snd_pcm_substream *ss)
{
	int ret;

	mutex_lock(&lock);
	pr_info("wcd: be prepare\n");
	ret = path_up();
	mutex_unlock(&lock);
	return ret;
}
static const struct snd_soc_ops be_ops = { .hw_params = be_hw_params, .prepare = be_prepare };
static int be_tx_hw_params(struct snd_pcm_substream *ss, struct snd_pcm_hw_params *params)
{
	static const unsigned int ch[] = { 134 };	/* SLIM TX7: codec port 6 */

	return snd_soc_dai_set_channel_map(snd_soc_rtd_to_cpu(snd_soc_substream_to_rtd(ss), 0), 1, ch, 0, NULL);
}
static const struct snd_soc_ops be_tx_ops = { .hw_params = be_tx_hw_params, .prepare = mic_link_prepare };

SND_SOC_DAILINK_DEFS(fe, DAILINK_COMP_ARRAY(COMP_CPU("MultiMedia1")), DAILINK_COMP_ARRAY(COMP_DUMMY()),
		     DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(be, DAILINK_COMP_ARRAY(COMP_CPU("SLIMBUS_0_RX")),
		     DAILINK_COMP_ARRAY(COMP_CODEC("passport-snd", "passport-spk")), DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(fe2, DAILINK_COMP_ARRAY(COMP_CPU("MultiMedia2")), DAILINK_COMP_ARRAY(COMP_DUMMY()),
		     DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(be_tx, DAILINK_COMP_ARRAY(COMP_CPU("SLIMBUS_0_TX")),
		     DAILINK_COMP_ARRAY(COMP_CODEC("passport-snd", "passport-mic")), DAILINK_COMP_ARRAY(COMP_EMPTY()));
static struct snd_soc_dai_link links[] = {
	{
		.name = "MultiMedia1", .stream_name = "MultiMedia1", .id = 0, .dynamic = 1, .playback_only = 1,
		.trigger = { SND_SOC_DPCM_TRIGGER_POST, SND_SOC_DPCM_TRIGGER_POST },
		SND_SOC_DAILINK_REG(fe),
	}, {
		.name = "Speaker", .stream_name = "Speaker", .id = 2, .no_pcm = 1, .playback_only = 1,
		.be_hw_params_fixup = be_fixup, .ops = &be_ops, .ignore_pmdown_time = 1,
		SND_SOC_DAILINK_REG(be),
	}, {
		/* pcmC0D2c: needs dai@1 (MultiMedia2) under q6asm-dais, see apr.dts */
		.name = "MultiMedia2", .stream_name = "MultiMedia2", .id = 1, .dynamic = 1, .capture_only = 1,
		.trigger = { SND_SOC_DPCM_TRIGGER_POST, SND_SOC_DPCM_TRIGGER_POST },
		SND_SOC_DAILINK_REG(fe2),
	}, {
		.name = "Handset Mic", .stream_name = "Handset Mic", .id = 3, .no_pcm = 1, .capture_only = 1,
		.be_hw_params_fixup = be_fixup, .ops = &be_tx_ops,
		SND_SOC_DAILINK_REG(be_tx),
	},
};
static struct snd_soc_card card = {
	.name = "Passport", .driver_name = "passport", .owner = THIS_MODULE,
	.dai_link = links, .num_links = ARRAY_SIZE(links),
};

static int psnd_probe(struct platform_device *pdev)
{
	struct device_node *asm_np = of_find_compatible_node(NULL, NULL, "qcom,q6asm-dais");
	struct device_node *afe_np = of_find_compatible_node(NULL, NULL, "qcom,q6afe-dais");
	struct device_node *rt_np = of_find_compatible_node(NULL, NULL, "qcom,q6adm-routing");
	int ret;

	if (!asm_np || !afe_np || !rt_np)
		return -ENODEV;
	links[0].cpus->of_node = asm_np;
	links[0].platforms->of_node = asm_np;
	links[1].cpus->of_node = afe_np;
	links[1].platforms->of_node = rt_np;
	links[2].cpus->of_node = asm_np;
	links[2].platforms->of_node = asm_np;
	links[3].cpus->of_node = afe_np;
	links[3].platforms->of_node = rt_np;
	ret = devm_snd_soc_register_component(&pdev->dev, &spk_comp, spk_dai, ARRAY_SIZE(spk_dai));
	if (ret)
		return ret;
	card.dev = &pdev->dev;
	return devm_snd_soc_register_card(&pdev->dev, &card);
}
static struct platform_driver psnd_drv = { .probe = psnd_probe, .driver = { .name = "passport-snd" } };
static struct platform_device *psnd_dev;
/* echo 1 (0: remove) > /sys/module/passport_snd/parameters/card once the ADSP is up */
static int card_set(const char *p, const struct kernel_param *kp)
{
	if (p[0] == '0') {
		if (!IS_ERR_OR_NULL(psnd_dev))
			platform_device_unregister(psnd_dev);
		psnd_dev = NULL;
		return 0;
	}
	if (psnd_dev || !codec || !ifd)
		return -EBUSY;
	psnd_dev = platform_device_register_simple("passport-snd", PLATFORM_DEVID_NONE, NULL, 0);
	return PTR_ERR_OR_ZERO(psnd_dev);
}
static const struct kernel_param_ops card_ops = { .set = card_set };
module_param_cb(card, &card_ops, NULL, 0200);

static int wcd_probe(struct slim_device *s)
{
	if (s->e_addr.dev_index)
		codec = s;
	else
		ifd = s;
	return 0;
}
static void wcd_remove(struct slim_device *s)
{
	mutex_lock(&lock);
	if (s == codec) {
		if (rt) {
			slim_stream_unprepare(rt);
			slim_stream_free(rt);
			rt = NULL;
		}
		if (rt_tx) {
			slim_stream_unprepare(rt_tx);
			slim_stream_free(rt_tx);
			rt_tx = NULL;
		}
		codec = NULL;
		codec_ready = false;
	} else if (s == ifd) {
		ifd = NULL;
	}
	mutex_unlock(&lock);
}
static int wcd_status(struct slim_device *s, enum slim_device_status st)
{
	dev_info(&s->dev, "status %d laddr %x\n", st, s->laddr);
	return 0;
}
static const struct slim_device_id ids[] = {
	{ .manf_id = 0x217, .prod_code = 0xa0, .dev_index = 0 },
	{ .manf_id = 0x217, .prod_code = 0xa0, .dev_index = 1 },
	{ }
};
static const struct of_device_id of_ids[] = { { .compatible = "slim217,a0" }, { } };
static struct slim_driver drv = {
	.probe = wcd_probe, .remove = wcd_remove, .device_status = wcd_status, .id_table = ids,
	.driver = { .name = "passport-wcd", .of_match_table = of_ids },
};
static int __init wcd_init(void)
{
	int ret;

	tlmm = ioremap(0xfd511000, 0x1000);
	if (!tlmm)
		return -ENOMEM;
	ret = platform_driver_register(&psnd_drv);
	return ret ?: slim_driver_register(&drv);
}
static void __exit wcd_exit(void)
{
	if (!IS_ERR_OR_NULL(psnd_dev))
		platform_device_unregister(psnd_dev);
	platform_driver_unregister(&psnd_drv);
	slim_driver_unregister(&drv);
	iounmap(tlmm);
	set_clk(0);
	if (mclk)
		clk_put(mclk);
}
module_init(wcd_init);
module_exit(wcd_exit);
MODULE_DESCRIPTION("BlackBerry Passport speaker: WCD9320 and sound card");
MODULE_LICENSE("GPL");
