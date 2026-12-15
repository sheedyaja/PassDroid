// SPDX-License-Identifier: GPL-2.0
/* Adds the SLIMbus controller and its BAM to the running device tree, so that it can be tried without a new dtb. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include "slimdtb.h"

static int __init slimdt_init(void)
{
	struct device_node *soc, *root = NULL;
	struct platform_device *parent;
	void *blob;

	soc = of_find_node_by_path("/soc");
	if (!soc)
		return -ENODEV;
	parent = of_find_device_by_node(soc);
	blob = kmemdup(slim_dtb, sizeof(slim_dtb), GFP_KERNEL);
	if (!blob)
		return -ENOMEM;
	if (!of_fdt_unflatten_tree(blob, NULL, &root) || !root)
		return -EINVAL;
	root->parent = soc;
	root->sibling = soc->child;
	smp_wmb();
	soc->child = root;
	pr_info("slimdt: added, soc device %s\n", parent ? dev_name(&parent->dev) : "none");
	return of_platform_populate(root, NULL, NULL, parent ? &parent->dev : NULL);
}
/* no exit: the nodes stay referenced */
module_init(slimdt_init);
MODULE_LICENSE("GPL");
