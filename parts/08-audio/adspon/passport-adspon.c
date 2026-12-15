// SPDX-License-Identifier: GPL-2.0
/* Turns on the disabled ADSP node in the running device tree, so the boot dtb stays as it is. Lost at reboot. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

static char okay[] = "okay";

static int __init adspon_init(void)
{
	struct device_node *soc = of_find_node_by_path("/soc");
	struct device_node *np = of_find_node_by_path("/soc/remoteproc@fe200000");
	struct platform_device *parent, *pdev;
	struct property *st, *fw;
	int ret;

	if (!soc || !np)
		return -ENODEV;
	st = of_find_property(np, "status", NULL);
	if (!st || of_device_is_available(np))
		return -EBUSY;
	fw = kzalloc(sizeof(*fw), GFP_KERNEL);
	if (!fw)
		return -ENOMEM;
	fw->name = kstrdup("firmware-name", GFP_KERNEL);
	fw->value = kstrdup("adsp.mdt", GFP_KERNEL);
	fw->length = sizeof("adsp.mdt");
	if (!fw->name || !fw->value)
		return -ENOMEM;
	ret = of_add_property(np, fw);
	if (ret && ret != -EEXIST)
		return ret;
	st->value = kstrdup(okay, GFP_KERNEL);
	if (!st->value)
		return -ENOMEM;
	st->length = sizeof(okay);
	parent = of_find_device_by_node(soc);
	pdev = of_platform_device_create(np, NULL, parent ? &parent->dev : NULL);
	pr_info("adspon: %s\n", pdev ? dev_name(&pdev->dev) : "FAILED");
	return pdev ? 0 : -EINVAL;
}
/* no exit: the node stays on until reboot */
module_init(adspon_init);
MODULE_LICENSE("GPL");
