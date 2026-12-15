// SPDX-License-Identifier: GPL-2.0
/* Keeps the modem's GCC clocks on. Linux's clk_disable_unused turns off gcc_mss_cfg_ahb_clk and
 * gcc_mss_q6_bimc_axi_clk a few seconds after boot because no driver claims them (the mss remoteproc node is
 * disabled); BB10 left the modem running, and without the BIMC AXI clock the modem Q6 cannot reach DDR/SMEM.
 * This only enables clocks named by /soc/remoteproc@fc880000 ("iface", "bus", "mem"); it writes nothing to the
 * modem. Unloading disables them again. */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>

static const char *const names[] = { "iface", "bus", "mem" };
static struct clk *clks[ARRAY_SIZE(names)];

static int __init mssclk_init(void)
{
	struct device_node *np = of_find_node_by_path("/soc/remoteproc@fc880000");
	int i, rc;

	if (!np)
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		clks[i] = of_clk_get_by_name(np, names[i]);
		if (IS_ERR(clks[i])) {
			pr_err("mssclk: %s: %ld\n", names[i], PTR_ERR(clks[i]));
			clks[i] = NULL;
			continue;
		}
		rc = clk_prepare_enable(clks[i]);
		pr_info("mssclk: %s (%s) enable rc=%d rate=%lu\n", names[i], __clk_get_name(clks[i]), rc,
			clk_get_rate(clks[i]));
		if (rc) {
			clk_put(clks[i]);
			clks[i] = NULL;
		}
	}
	of_node_put(np);
	return 0;
}

static void __exit mssclk_exit(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(names); i++)
		if (clks[i]) {
			clk_disable_unprepare(clks[i]);
			clk_put(clks[i]);
		}
}
module_init(mssclk_init);
module_exit(mssclk_exit);
MODULE_LICENSE("GPL");
