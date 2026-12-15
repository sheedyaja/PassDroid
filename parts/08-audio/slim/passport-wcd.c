// SPDX-License-Identifier: GPL-2.0
/*
 * WCD9320 bring-up helper for tests, driven from a root shell:
 *   echo "r REG" / "w REG MASK VAL" / "i REG VAL" (interface device) / "la" / "clk 1|0" / "play 1|0"
 *     > /sys/module/passport_wcd/parameters/cmd        (numbers in hex; answers in the kernel log)
 */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slimbus.h>
#include <sound/asound.h>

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
		codec = NULL;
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
	return slim_driver_register(&drv);
}
static void __exit wcd_exit(void)
{
	slim_driver_unregister(&drv);
	set_clk(0);
	if (mclk)
		clk_put(mclk);
}
module_init(wcd_init);
module_exit(wcd_exit);
MODULE_DESCRIPTION("WCD9320 test helper");
MODULE_LICENSE("GPL");
