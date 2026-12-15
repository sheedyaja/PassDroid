// SPDX-License-Identifier: GPL-2.0
/*
 * Shared helpers for the Passport PMIC modules (kpwr-poll, passport-usbin).
 */
#ifndef _PASSPORT_PMIC_H
#define _PASSPORT_PMIC_H

#include <linux/device.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>

/*
 * find_sid0: find the SID0 SPMI device that holds the PM8941 peripherals.
 * It is SPMI device "0-00" under controller spmi-0, itself a child of the
 * "qcom,spmi-pmic-arb" platform device. Same lookup kpdbl-poke uses for
 * SID1 ("0-01"). The caller drops the returned device reference.
 *
 * Returns the device, or an ERR_PTR:
 *   -ENODEV        arbiter, controller or SID0 device not found
 *   -EPROBE_DEFER  the arbiter node has no platform device bound yet
 */
static struct device *find_sid0(const char *sid_arb, const char *sid_ctrl,
				const char *sid_dev)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, sid_arb);
	struct platform_device *arb;
	struct device *ctrl, *sdev;

	if (!np)
		return ERR_PTR(-ENODEV);
	arb = of_find_device_by_node(np);
	of_node_put(np);
	if (!arb)
		return ERR_PTR(-EPROBE_DEFER);

	ctrl = device_find_child_by_name(&arb->dev, sid_ctrl);
	put_device(&arb->dev);
	if (!ctrl)
		return ERR_PTR(-ENODEV);

	sdev = device_find_child_by_name(ctrl, sid_dev);
	put_device(ctrl);
	return sdev ? sdev : ERR_PTR(-ENODEV);
}

/*
 * passport_arm_poll: arm a poll work, pinned to CPU `cpu` when cpu >= 0, or
 * unpinned when cpu < 0. Default cpu 0: in s2idle only CPU0 keeps its tick
 * (the CPU0 guard in cpuidle-qcom-spm.c), so a timer handed to another core
 * never fires until resume — same reasoning as passport-handoff.c ph_arm()
 * (passport-handoff.c:302-320), which pins the PMIC pets the same way.
 *
 * The work must run in s2idle (it is what detects the wake edges), so it goes
 * to system_wq, which is created without WQ_FREEZABLE (workqueue.c:8233;
 * compare system_freezable_wq, workqueue.c:8240-8241) — its work is not frozen
 * in s2idle. `delay` is in jiffies.
 */
static inline void passport_arm_poll(struct delayed_work *work,
				     unsigned long delay, int cpu)
{
	if (cpu >= 0 && cpu_online(cpu))
		queue_delayed_work_on(cpu, system_wq, work, delay);
	else
		schedule_delayed_work(work, delay);
}

#endif /* _PASSPORT_PMIC_H */
