// SPDX-License-Identifier: GPL-2.0
/*
 * passport-usbin: tell Linux whether the BlackBerry Passport is on external power.
 *
 * The PM8941 charger keeps charging under Linux with the setup BB10 leaves in its
 * registers (4.35 V, hardware end-of-charge and recharge, safety timer, battery
 * temperature comparators). Nothing in Linux has to write to it, and the Passport
 * PMIC write gate refuses charger writes anyway, so the mainline qcom_smbb driver
 * is not used. Without a charger driver the MAX17047 fuel gauge has no supplier
 * and reports status "Unknown" (max17042_get_status(): power_supply_am_i_supplied()
 * finds none), so the desktop shows neither "charging" nor "full".
 *
 * This module registers one power supply, "passport-usbin", whose ONLINE property
 * follows the charger's real-time status bits, and names the gauge as its
 * supplicant. The gauge then reports Charging / Discharging / Full from its own
 * current and capacity registers.
 *
 * Charging on: BB10 sometimes hands over with the charger off (CHG_CTRL 0x1049 = 0,
 * USB IUSB_MAX 0x1344 = 0, measured 2026-12-09), and then nothing charges under
 * Linux. With charge_writes set, a cable-in edge with charging off writes BB10's own
 * values: IUSB_MAX = 0x0f (1500 mA, bit 0 of charge_writes) and CHG_CTRL = 0x80
 * (CHG_EN, bit 1). Once per plug-in. The kernel's Passport SPMI gate allows exactly
 * these two values on these two registers; every other charger register (voltage,
 * battery current, safety timer, temperature comparators) stays as BB10 left it.
 * No interrupt is requested.
 *
 * Device facts (addresses, bits, values, SID0 names) are in passport_usbin_regs
 * below; the code reads them only through that table.
 * Register facts (mainline drivers/power/supply/qcom_smbb.c and pm8941.dtsi):
 *   charger base 0x1000 on SID0; USB_CHGPTH block +0x300, DC block +0x400
 *   INT_RT_STS is block + 0x10
 *   "usb-valid" = USB_CHGPTH interrupt 1, "dc-valid" = DC interrupt 1  (pm8941.dtsi)
 */
#include <linux/bitops.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/thermal.h>
#include <linux/jiffies.h>
#include <linux/minmax.h>
#include <linux/workqueue.h>

#include "passport-pmic.h"

/*
 * Device facts for the PM8941 charger on the Passport. Offsets are from the
 * charger base (chg_base); the sid_* strings name the SID0 device in the SPMI tree.
 */
struct usbin_regs {
	unsigned int usb_int_rt_sts;	/* USB_CHGPTH INT_RT_STS, offset from chg_base */
	unsigned int dc_int_rt_sts;	/* DC INT_RT_STS, offset from chg_base */
	unsigned int in_valid;		/* INT_RT_STS bit 1: input valid */
	/*
	 * USB_CHGPTH interrupt 2, "chg-gone". Measured on the phone: the USB status reads
	 * 0x3 with the cable in and 0x7 with it out, so "usb-valid" alone stays set after
	 * an unplug and chg-gone is the bit that tells the two apart.
	 */
	unsigned int usb_chg_gone;
	unsigned int chg_ctrl;		/* SMBB_CHG_CTRL 0x049 (CTRL_EN bit 7), offset from chg_base */
	unsigned int chg_en;		/* CHG_CTRL CTRL_EN bit: charging enable, also the value written */
	unsigned int usb_imax;		/* SMBB_USB_IMAX 0x344 (index * 100 mA), offset from chg_base */
	unsigned int usb_imax_bb10;	/* 0x0f = 1500 mA, what BB10 sets on a wall charger (F4578) */
	unsigned int bat_temp_status;	/* SMBB_BAT_TEMP_STATUS 0x209 (read only), offset from chg_base */
	unsigned int bat_hot;		/* BAT_TEMP_STATUS bit 6: PMIC battery comparator says hot */
	const char *sid_arb;		/* SPMI arbiter compatible */
	const char *sid_ctrl;		/* SPMI controller under the arbiter */
	const char *sid_dev;		/* SID0 device under the controller */
};

/*
 * The only instance: the Passport is found by walking the SPMI tree, not by
 * compatible, so there is no of_device_id match data. A second device would add
 * a table here and a match entry.
 */
#define PASSPORT_CHG_BASE	0x1000

static const struct usbin_regs passport_usbin_regs = {
	.usb_int_rt_sts = 0x310,
	.dc_int_rt_sts = 0x410,
	.in_valid = BIT(1),
	.usb_chg_gone = BIT(2),
	.chg_ctrl = 0x049,
	.chg_en = BIT(7),
	.bat_temp_status = 0x209,
	.bat_hot = BIT(6),
	.usb_imax = 0x344,
	.usb_imax_bb10 = 0x0f,
	.sid_arb = "qcom,spmi-pmic-arb",
	.sid_ctrl = "spmi-0",
	.sid_dev = "0-00",
};

static unsigned int charge_writes = 3;	/* tested 2026-12-09: off -> ~0 mA, on -> +660 mA */
module_param(charge_writes, uint, 0644);
MODULE_PARM_DESC(charge_writes, "on cable-in with charging off: bit0 write IUSB_MAX 1500 mA, bit1 set CHG_EN, bit2 test only: clear CHG_EN (default 3)");

static unsigned int chg_base = PASSPORT_CHG_BASE;
module_param(chg_base, uint, 0444);
MODULE_PARM_DESC(chg_base, "PM8941 charger base on SID0 (default 0x1000)");

static unsigned int poll_ms = 1000;
module_param(poll_ms, uint, 0644);
MODULE_PARM_DESC(poll_ms, "poll period in ms (default 1000)");

/* Pin the poll timer and work to one CPU; -1 = unpinned. Default 0: in s2idle
 * only CPU0 keeps its tick (cpuidle-qcom-spm.c CPU0 guard), so a timer parked
 * on another core never fires and the plug-in edge is missed (see
 * passport-handoff.c ph_arm(), which pins the PMIC pets the same way). */
static int poll_cpu = 0;
module_param(poll_cpu, int, 0644);
MODULE_PARM_DESC(poll_cpu, "CPU to pin the poll timer and work to, -1 = unpinned (default 0)");

/* Diagnostics: last raw status bytes and failed reads. */
static unsigned int usb_sts = 0xffffffff, dc_sts = 0xffffffff, read_errs;
module_param(usb_sts, uint, 0444);
module_param(dc_sts, uint, 0444);
module_param(read_errs, uint, 0444);

/*
 * Software hot/cold charge stop (parts/13-heat, 2026-12-17: the battery thermistor read 49 C while charging and
 * nothing in Linux reacted). Source: thermal zone "battery-thermal" (PM8941 VADC thermistor), plus the PMIC's own
 * read-only hot comparator. Stop: write CHG_CTRL = 0 (one of the two values the SPMI gate allows). Resume: write
 * CTRL_EN again, only if charging was on when this driver stopped it, with USB present and the temperature 3 C
 * inside the window. Writes happen only on a state change.
 */
static bool jeita = true;
module_param(jeita, bool, 0644);
MODULE_PARM_DESC(jeita, "Software hot/cold charge stop (default Y)");

static int jeita_hot_mc = 45000;
static int jeita_cold_mc;
static int jeita_hyst_mc = 3000;
static int jeita_state;		/* 0 normal, 1 hot stop, 2 cold stop */

static int jeita_hot_set(const char *val, const struct kernel_param *kp)
{
	int v, ret = kstrtoint(val, 0, &v);

	if (ret)
		return ret;
	if (v < 40000 || v > 50000)
		return -EINVAL;
	*(int *)kp->arg = v;
	return 0;
}

static const struct kernel_param_ops jeita_hot_ops = {
	.set = jeita_hot_set,
	.get = param_get_int,
};
module_param_cb(jeita_hot_mc, &jeita_hot_ops, &jeita_hot_mc, 0644);
MODULE_PARM_DESC(jeita_hot_mc, "Hot stop threshold in m°C, 40000..50000 (default 45000)");
module_param(jeita_cold_mc, int, 0644);
MODULE_PARM_DESC(jeita_cold_mc, "Cold stop threshold in m°C (default 0)");
module_param(jeita_hyst_mc, int, 0644);
MODULE_PARM_DESC(jeita_hyst_mc, "Resume this far inside the window, m°C (default 3000)");
module_param(jeita_state, int, 0444);
MODULE_PARM_DESC(jeita_state, "0 normal, 1 hot stop, 2 cold stop");
/* Each battery-thermal read starts a PM8941 VADC conversion, which also raises interrupts on two PMIC
 * peripherals Linux does not own ("masked unowned apid" log lines). Read every 10 s, not every poll. */
static unsigned int jeita_ms = 10000;
module_param(jeita_ms, uint, 0644);
MODULE_PARM_DESC(jeita_ms, "Battery temperature read period in ms (default 10000)");
static int jeita_temp = INT_MIN;	/* last battery-thermal reading, m°C */
module_param(jeita_temp, int, 0444);

struct usbin {
	const struct usbin_regs *regs;
	struct device *sdev;	/* SID0 SPMI device, reference held */
	struct regmap *map;
	struct power_supply *psy;
	struct delayed_work poll;
	bool online;
	struct thermal_zone_device *tz;	/* battery-thermal, looked up on first use */
	bool jeita_was_on;		/* charging was on when the stop wrote 0 */
	unsigned long jeita_next;	/* jiffies of the next temperature read */
};

static struct usbin ui;

/* Pure: online from the two raw INT_RT_STS bytes. */
static bool online_from_sts(const struct usbin_regs *r, unsigned int usb, unsigned int dc)
{
	return ((usb & r->in_valid) && !(usb & r->usb_chg_gone)) || (dc & r->in_valid);
}

/* True when USB input is valid and not gone, or DC input is valid. Keeps the last answer when a read fails. */
static bool read_online(struct usbin *u)
{
	const struct usbin_regs *r = u->regs;
	unsigned int usb, dc;

	if (regmap_read(u->map, chg_base + r->usb_int_rt_sts, &usb) ||
	    regmap_read(u->map, chg_base + r->dc_int_rt_sts, &dc)) {
		read_errs++;
		return u->online;
	}
	usb_sts = usb;
	dc_sts = dc;
	return online_from_sts(r, usb, dc);
}

/* Cable in and charging off: write BB10's values, as charge_writes allows. Logs what it did. */
static void charge_on(struct usbin *u)
{
	const struct usbin_regs *r = u->regs;
	unsigned int ctrl, imax;
	int r1 = 0, r2 = 0;

	if (!charge_writes)
		return;
	if (regmap_read(u->map, chg_base + r->chg_ctrl, &ctrl) ||
	    regmap_read(u->map, chg_base + r->usb_imax, &imax)) {
		read_errs++;
		return;
	}
	if (charge_writes & 4) {	/* test only: charging off (BB10's other CHG_CTRL value) */
		r2 = regmap_write(u->map, chg_base + r->chg_ctrl, 0);
		dev_info(u->sdev, "charge test off: ctrl was 0x%02x, rc %d\n", ctrl, r2);
		return;
	}
	if (ctrl & r->chg_en)
		return;			/* BB10 left charging on: leave its setup alone */
	if ((charge_writes & 1) && imax != r->usb_imax_bb10)
		r1 = regmap_write(u->map, chg_base + r->usb_imax, r->usb_imax_bb10);
	if ((charge_writes & 2) && !(jeita && jeita_state))
		r2 = regmap_write(u->map, chg_base + r->chg_ctrl, r->chg_en);
	dev_info(u->sdev, "charge on: ctrl 0x%02x imax 0x%02x, writes %u, rc %d %d\n",
		 ctrl, imax, charge_writes, r1, r2);
}

static void jeita_poll(struct usbin *u)
{
	const struct usbin_regs *r = u->regs;
	struct thermal_zone_device *tz;
	unsigned int st, ctrl;
	bool hw_hot = false;
	int temp, target, ret;

	if (!jeita) {
		jeita_state = 0;	/* switched off: no write; a later plug-in may enable charging again */
		return;
	}
	if (u->tz && time_before(jiffies, u->jeita_next))
		return;
	u->jeita_next = jiffies + msecs_to_jiffies(max(jeita_ms, 1000U));
	if (!u->tz) {
		tz = thermal_zone_get_zone_by_name("battery-thermal");
		if (IS_ERR_OR_NULL(tz))
			return;
		u->tz = tz;
	}
	if (thermal_zone_get_temp(u->tz, &temp))
		return;
	jeita_temp = temp;
	if (!regmap_read(u->map, chg_base + r->bat_temp_status, &st))
		hw_hot = st & r->bat_hot;

	target = jeita_state;
	if (!jeita_state) {
		if (temp >= jeita_hot_mc || hw_hot)
			target = 1;
		else if (temp <= jeita_cold_mc)
			target = 2;
	} else if (!hw_hot && temp <= jeita_hot_mc - jeita_hyst_mc &&
		   temp >= jeita_cold_mc + jeita_hyst_mc) {
		target = 0;
	}
	if (target == jeita_state)
		return;

	if (target) {
		if (regmap_read(u->map, chg_base + r->chg_ctrl, &ctrl)) {
			read_errs++;
			return;		/* try again next poll */
		}
		u->jeita_was_on = ctrl & r->chg_en;
		ret = u->jeita_was_on ? regmap_write(u->map, chg_base + r->chg_ctrl, 0) : 0;
		dev_warn(u->sdev, "battery %s (%d m°C, pmic hot %d): charging stop, was %s, rc %d\n",
			 target == 1 ? "hot" : "cold", temp, hw_hot, u->jeita_was_on ? "on" : "off", ret);
	} else {
		ret = 0;
		if (u->jeita_was_on && u->online)
			ret = regmap_write(u->map, chg_base + r->chg_ctrl, r->chg_en);
		dev_warn(u->sdev, "battery %d m°C: charge stop ends, charging %s, rc %d\n", temp,
			 u->jeita_was_on && u->online ? "on again" : "left as is", ret);
		u->jeita_was_on = false;
	}
	jeita_state = target;
}

static void poll_input(struct work_struct *work)
{
	struct usbin *u = container_of(to_delayed_work(work), struct usbin, poll);
	bool online = read_online(u);

	if (online != u->online) {
		u->online = online;
		if (online) {
			charge_on(u);
			/* plug-in edge: end the s2idle sleep. A hard event is the
			 * one that aborts a suspend in progress and wakes
			 * suspend-to-idle: wakeup_source_report_event(hard) calls
			 * pm_system_wakeup() (wakeup.c:589-590), and s2idle_enter()
			 * waits for S2IDLE_STATE_WAKE (suspend.c:91-127). */
			pm_wakeup_hard_event(u->sdev);
		}
		/* also runs the gauge's external_power_changed, which sends its uevent */
		power_supply_changed(u->psy);
	}
	jeita_poll(u);
	passport_arm_poll(&u->poll, msecs_to_jiffies(poll_ms), poll_cpu);
}

static int usbin_get_property(struct power_supply *psy, enum power_supply_property psp,
			      union power_supply_propval *val)
{
	struct usbin *u = power_supply_get_drvdata(psy);

	if (psp != POWER_SUPPLY_PROP_ONLINE)
		return -EINVAL;
	val->intval = u->online;
	return 0;
}

static enum power_supply_property usbin_properties[] = {
	POWER_SUPPLY_PROP_ONLINE,
};

static char *usbin_supplicants[] = { "max170xx_battery" };

static const struct power_supply_desc usbin_desc = {
	.name = "passport-usbin",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = usbin_properties,
	.num_properties = ARRAY_SIZE(usbin_properties),
	.get_property = usbin_get_property,
};

static int __init passport_usbin_init(void)
{
	struct power_supply_config cfg = {};
	struct device *sdev;
	int ret;

	ui.regs = &passport_usbin_regs;
	sdev = find_sid0(ui.regs->sid_arb, ui.regs->sid_ctrl, ui.regs->sid_dev);
	if (IS_ERR(sdev))
		return PTR_ERR(sdev);

	ui.sdev = sdev;
	ui.map = dev_get_regmap(sdev, NULL);
	if (!ui.map) {
		ret = -ENODEV;
		goto put_sdev;
	}

	/* the poller detects the plug-in edge that ends s2idle */
	device_init_wakeup(ui.sdev, true);

	ui.online = read_online(&ui);
	if (ui.online)
		charge_on(&ui);		/* cable already in at load: no edge will come */

	cfg.drv_data = &ui;
	cfg.supplied_to = usbin_supplicants;
	cfg.num_supplicants = ARRAY_SIZE(usbin_supplicants);
	ui.psy = power_supply_register(sdev, &usbin_desc, &cfg);
	if (IS_ERR(ui.psy)) {
		ret = PTR_ERR(ui.psy);
		goto put_sdev;
	}

	INIT_DELAYED_WORK(&ui.poll, poll_input);
	passport_arm_poll(&ui.poll, msecs_to_jiffies(poll_ms), poll_cpu);
	/* the gauge was registered first: make it look at its new supplier now */
	power_supply_changed(ui.psy);
	return 0;

put_sdev:
	device_init_wakeup(sdev, false);
	put_device(sdev);
	return ret;
}

static void __exit passport_usbin_exit(void)
{
	cancel_delayed_work_sync(&ui.poll);
	power_supply_unregister(ui.psy);
	device_init_wakeup(ui.sdev, false);
	put_device(ui.sdev);
}

module_init(passport_usbin_init);
module_exit(passport_usbin_exit);

MODULE_DESCRIPTION("PM8941 charger input status as a power supply; turns charging on if BB10 left it off (BlackBerry Passport)");
MODULE_LICENSE("GPL");
