// SPDX-License-Identifier: GPL-2.0
/*
 * passport-modemlink: attach Linux to the SMD edge of the modem that BB10 left running.
 *
 * The modem's remoteproc node stays disabled and CONFIG_QCOM_Q6V5_MSS is off, so nothing here loads, starts, stops or
 * resets the modem. Only the shared-memory channel table is scanned (qcom_smd_register_edge on
 * /soc/remoteproc@fc880000/smd-edge: SMD edge 0, GIC SPI 25, APCS mailbox bit 12). Channels the modem has open show up
 * as rpmsg devices; drivers that bind to them (qrtr-smd for "IPCRTR") are loaded separately. rmmod detaches the edge.
 */
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/rpmsg/qcom_smd.h>

static struct platform_device *pdev;
static struct qcom_smd_edge *edge;
static struct platform_device *dmux;

/* Second step, off by default: also create the BAM-DMUX device (mobile data channel), for qcom_bam_dmux.ko to bind. */
static bool dmux_on;
module_param_named(dmux, dmux_on, bool, 0444);
MODULE_PARM_DESC(dmux, "also create the bam-dmux data device (default 0)");

static int __init modemlink_init(void)
{
	struct device_node *np = of_find_node_by_path("/soc/remoteproc@fc880000/smd-edge");
	int ret;

	if (!np)
		return -ENODEV;
	pdev = platform_device_register_simple("passport-modemlink", -1, NULL, 0);
	if (IS_ERR(pdev)) {
		of_node_put(np);
		return PTR_ERR(pdev);
	}
	edge = qcom_smd_register_edge(&pdev->dev, np);	/* takes the node reference */
	if (IS_ERR(edge)) {
		ret = PTR_ERR(edge);
		pr_err("modemlink: edge failed %d\n", ret);
		platform_device_unregister(pdev);
		return ret;
	}
	pr_info("modemlink: modem SMD edge attached (modem not touched)\n");
	if (dmux_on) {
		struct device_node *dn = of_find_node_by_path("/soc/remoteproc@fc880000/bam-dmux");

		dmux = dn ? of_platform_device_create(dn, NULL, &pdev->dev) : NULL;
		of_node_put(dn);
		pr_info("modemlink: bam-dmux %s\n", dmux ? dev_name(&dmux->dev) : "FAILED");
	}
	return 0;
}

static void __exit modemlink_exit(void)
{
	if (dmux)
		of_platform_device_destroy(&dmux->dev, NULL);
	qcom_smd_unregister_edge(edge);
	platform_device_unregister(pdev);
}

module_init(modemlink_init);
module_exit(modemlink_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Attach to the running Passport modem's SMD edge, read-only start");
