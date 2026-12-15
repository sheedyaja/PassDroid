// SPDX-License-Identifier: GPL-2.0
/* Adds the ADSP's audio services (APR) under the running ADSP smd-edge node. Load while the ADSP is stopped. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>
#include "aprdtb.h"

static int __init aprdt_init(void)
{
	struct device_node *edge = of_find_node_by_path("/soc/remoteproc@fe200000/smd-edge"), *root = NULL, *apr;
	void *blob;

	if (!edge)
		return -ENODEV;
	if (of_get_child_by_name(edge, "apr"))
		return -EEXIST;
	blob = kmemdup(apr_dtb, sizeof(apr_dtb), GFP_KERNEL);
	if (!blob)
		return -ENOMEM;
	if (!of_fdt_unflatten_tree(blob, NULL, &root) || !root || !root->child)
		return -EINVAL;
	apr = root->child;
	apr->parent = edge;
	apr->sibling = edge->child;
	smp_wmb();
	edge->child = apr;
	pr_info("aprdt: added\n");
	return 0;
}
module_init(aprdt_init);
MODULE_DESCRIPTION("BlackBerry Passport ADSP audio services");
MODULE_LICENSE("GPL");
