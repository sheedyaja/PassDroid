// SPDX-License-Identifier: GPL-2.0
/* Turns on the disabled sensor I2C bus (BLSP2 QUP6, i2c@f9968000, GPIO 87/88 "blsp_i2c12", BB10's /dev/i2c12) in the
 * running device tree, so the boot dtb stays as it is. BB10 leaves both pins in that function. Lost at reboot. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

static char okay[] = "okay";

static int __init i2c12_init(void)
{
	struct device_node *soc = of_find_node_by_path("/soc");
	struct device_node *np = of_find_node_by_path("/soc/i2c@f9968000");
	struct platform_device *parent, *pdev;
	struct property *st;

	if (!soc || !np)
		return -ENODEV;
	st = of_find_property(np, "status", NULL);
	if (!st || of_device_is_available(np))
		return -EBUSY;
	st->value = kstrdup(okay, GFP_KERNEL);
	if (!st->value)
		return -ENOMEM;
	st->length = sizeof(okay);
	parent = of_find_device_by_node(soc);
	pdev = of_platform_device_create(np, NULL, parent ? &parent->dev : NULL);
	pr_info("i2c12: %s\n", pdev ? dev_name(&pdev->dev) : "FAILED");
	return pdev ? 0 : -EINVAL;
}
module_init(i2c12_init);
MODULE_LICENSE("GPL");
