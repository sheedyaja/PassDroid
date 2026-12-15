// SPDX-License-Identifier: GPL-2.0
/*
 * Passport camera: the camdt-rear module adds the MCLK0 pin-state nodes under an already bound pinctrl device, so
 * fw_devlink treats them as devices that never probe and the IMX135 waits for them forever ("wait for supplier
 * .../cam-mclk0-off-state"). Mark those two nodes as "not a device" and drop the links that wait on them.
 * Touches no GPIO, rail, clock or register. Usage: insmod, then: echo 4-0010 > /sys/bus/i2c/drivers_probe
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/fwnode.h>

static const char *const paths[] = {
	"/soc/pinctrl@fd510000/cam-mclk0-off-state",
	"/soc/pinctrl@fd510000/cam-mclk0-on-state",
};

static int __init camfix_init(void)
{
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(paths); i++) {
		struct device_node *np = of_find_node_by_path(paths[i]);

		if (!np) {
			pr_info("camfix: %s not found\n", paths[i]);
			continue;
		}
		fw_devlink_purge_absent_suppliers(of_fwnode_handle(np));
		of_node_put(np);
		pr_info("camfix: %s marked not-a-device\n", paths[i]);
		n++;
	}
	return n ? 0 : -ENODEV;
}
module_init(camfix_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Passport: let the IMX135 probe past run-time pin-state nodes");
