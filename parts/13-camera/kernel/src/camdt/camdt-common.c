// SPDX-License-Identifier: GPL-2.0
/*
 * passport-camdt: add camera nodes to the running device tree, so the camera can be tried
 * without a new dtb (the kernel has no CONFIG_OF_OVERLAY). Same method as passport-slimdt.
 *
 * The blob's root carries "passport,expect" = "<phandle>=<compatible or node name>", ...:
 * every entry must match the live tree, or nothing is added. Each top-level node names its
 * parent in "passport,parent" (a path, or "compatible:<string>"); with "passport,device" a
 * platform device is made for it, whose parent is the parent node's device.
 * Root "passport,enable" = path of a live node whose status is "disabled": it is set to "okay"
 * and gets its platform device (used for the stock CCI node).
 * Nothing is removed at unload: the nodes stay referenced (no module_exit, as passport-slimdt).
 * This module drives no GPIO, clock or rail itself.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/string.h>

#define CAMDT_MAX_NODES 16

static struct device_node *camdt_find_parent(const char *spec)
{
	if (!strncmp(spec, "compatible:", 11))
		return of_find_compatible_node(NULL, NULL, spec + 11);
	return of_find_node_by_path(spec);
}

static int camdt_check_expect(struct device_node *root)
{
	const char *e;
	int i, n;

	n = of_property_count_strings(root, "passport,expect");
	for (i = 0; i < n; i++) {
		struct device_node *np;
		char buf[64], *want;
		u32 ph;

		if (of_property_read_string_index(root, "passport,expect", i, &e))
			return -EINVAL;
		strscpy(buf, e, sizeof(buf));
		want = strchr(buf, '=');
		if (!want)
			return -EINVAL;
		*want++ = '\0';
		if (kstrtou32(buf, 16, &ph))
			return -EINVAL;
		np = of_find_node_by_phandle(ph);
		if (!np) {
			pr_err("camdt: live phandle 0x%x missing: refusing\n", ph);
			return -ENODEV;
		}
		if (strchr(want, ',') ? !of_device_is_compatible(np, want) :
					strcmp(kbasename(np->full_name), want)) {
			pr_err("camdt: live phandle 0x%x is %pOF, not %s: refusing\n", ph, np, want);
			of_node_put(np);
			return -ENODEV;
		}
		of_node_put(np);
	}
	return 0;
}

/* Refuse if any phandle of the blob is already used in the live tree. */
static int camdt_check_phandles(struct device_node *np)
{
	struct device_node *child, *live;

	if (np->phandle) {
		live = of_find_node_by_phandle(np->phandle);
		if (live) {
			pr_err("camdt: phandle 0x%x already used by %pOF\n", np->phandle, live);
			of_node_put(live);
			return -EEXIST;
		}
	}
	for (child = np->child; child; child = child->sibling)
		if (camdt_check_phandles(child))
			return -EEXIST;
	return 0;
}

static void camdt_clear_detached(struct device_node *np)
{
	struct device_node *child;

	/* of_find_node_by_phandle() skips OF_DETACHED nodes: endpoints must be found */
	of_node_clear_flag(np, OF_DETACHED);
	for (child = np->child; child; child = child->sibling)
		camdt_clear_detached(child);
}

static char camdt_okay[] = "okay";

/* Check (no change) that @path is a live, disabled node without a device. */
static struct device_node *camdt_enable_target(struct device_node *root)
{
	struct platform_device *pdev;
	struct device_node *np;
	const char *path;

	if (of_property_read_string(root, "passport,enable", &path))
		return NULL;
	np = of_find_node_by_path(path);
	if (!np) {
		pr_err("camdt: %s not found\n", path);
		return ERR_PTR(-ENODEV);
	}
	pdev = of_find_device_by_node(np);
	if (pdev || of_device_is_available(np)) {
		pr_err("camdt: %pOF is already enabled: loaded twice?\n", np);
		if (pdev)
			put_device(&pdev->dev);
		of_node_put(np);
		return ERR_PTR(-EEXIST);
	}
	return np;
}

static void camdt_enable(struct device_node *np)
{
	struct property *st = of_find_property(np, "status", NULL);
	struct platform_device *pdev, *soc;

	/*
	 * No of_update_property() export and no OF_DYNAMIC: point the existing property at
	 * "okay". A reader sees either the old or the new value; both are NUL-terminated.
	 */
	if (st) {
		st->value = camdt_okay;
		smp_wmb();
		st->length = sizeof(camdt_okay);
	}
	soc = np->parent ? of_find_device_by_node(np->parent) : NULL;
	pdev = of_platform_device_create(np, NULL, soc ? &soc->dev : NULL);
	pr_info("camdt(" CAMDT_NAME "): enabled %pOF, device %s\n", np,
		pdev ? dev_name(&pdev->dev) : "FAILED");
	if (soc)
		put_device(&soc->dev);
}

static int __init camdt_init(void)
{
	struct device_node *root = NULL, *np;
	struct device_node *nodes[CAMDT_MAX_NODES], *parents[CAMDT_MAX_NODES];
	struct device *devparents[CAMDT_MAX_NODES];
	struct device_node *enable;
	int i, n = 0, ret;
	void *blob;

	blob = kmemdup(camdt_dtb, sizeof(camdt_dtb), GFP_KERNEL);
	if (!blob)
		return -ENOMEM;
	if (!of_fdt_unflatten_tree(blob, NULL, &root) || !root) {
		kfree(blob);
		return -EINVAL;
	}

	ret = camdt_check_expect(root);
	if (!ret)
		ret = camdt_check_phandles(root);
	if (ret)
		return ret;	/* blob and tree leak on purpose: unflatten has no free */
	enable = camdt_enable_target(root);
	if (IS_ERR(enable))
		return PTR_ERR(enable);

	/* Resolve every parent first: all or nothing */
	for (np = root->child; np; np = np->sibling) {
		const char *spec;
		struct device_node *c;

		if (n == CAMDT_MAX_NODES)
			return -E2BIG;
		if (of_property_read_string(np, "passport,parent", &spec)) {
			pr_err("camdt: %s has no passport,parent\n", np->full_name);
			return -EINVAL;
		}
		parents[n] = camdt_find_parent(spec);
		if (!parents[n]) {
			pr_err("camdt: parent %s not found (stage A not loaded?)\n", spec);
			return -ENODEV;
		}
		for (c = parents[n]->child; c; c = c->sibling)
			if (!strcmp(c->full_name, np->full_name)) {
				pr_err("camdt: %pOF already has %s: loaded twice?\n",
				       parents[n], np->full_name);
				return -EEXIST;
			}
		devparents[n] = NULL;
		if (!of_property_read_string(np, "passport,device-parent-like", &spec)) {
			/*
			 * Use the parent device of a live node with this compatible: the RPM
			 * regulators hang off the rpmsg device of rpm-requests, which is not a
			 * platform device. Looked up before anything is added.
			 */
			struct device_node *like = of_find_compatible_node(NULL, NULL, spec);
			struct platform_device *lp = like ? of_find_device_by_node(like) : NULL;

			of_node_put(like);
			if (!lp || !lp->dev.parent) {
				pr_err("camdt: no live device like %s\n", spec);
				return -ENODEV;
			}
			devparents[n] = get_device(lp->dev.parent);
			put_device(&lp->dev);
		}
		nodes[n++] = np;
	}

	camdt_clear_detached(root);
	for (i = 0; i < n; i++) {
		np = nodes[i];
		np->parent = parents[i];
		np->sibling = parents[i]->child;
		smp_wmb();
		parents[i]->child = np;
		pr_info("camdt(" CAMDT_NAME "): added %pOF\n", np);
	}

	if (enable)
		camdt_enable(enable);

	for (i = 0; i < n; i++) {
		struct platform_device *pdev, *pparent;

		if (!of_property_read_bool(nodes[i], "passport,device"))
			continue;
		if (devparents[i]) {
			pdev = of_platform_device_create(nodes[i], NULL, devparents[i]);
			pr_info("camdt(" CAMDT_NAME "): device %s under %s\n",
				pdev ? dev_name(&pdev->dev) : "FAILED", dev_name(devparents[i]));
			/* the reference on devparents[i] is kept: the child device stays */
			continue;
		}
		pparent = of_find_device_by_node(parents[i]);
		pdev = of_platform_device_create(nodes[i], NULL, pparent ? &pparent->dev : NULL);
		pr_info("camdt(" CAMDT_NAME "): device %s under %s\n",
			pdev ? dev_name(&pdev->dev) : "FAILED",
			pparent ? dev_name(&pparent->dev) : "platform");
		if (pparent)
			put_device(&pparent->dev);
	}
	return 0;
}
/* no exit: the nodes stay referenced */
module_init(camdt_init);
MODULE_DESCRIPTION("Passport camera device-tree nodes (" CAMDT_NAME ")");
MODULE_LICENSE("GPL");
