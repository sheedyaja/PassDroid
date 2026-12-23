# Wi-Fi chip stops with rxctl timeouts: causes and recovery (Command Code study, 2026-12-21)

Update 2026-12-23: probable cause and fix in parts/07-connectivity-power/wifi-irq/README.md.

Source reading only. The draft patch is not built and not tested.


## 1) Can either bv4 patch cause this?

**Patch 02 — icc-rpm skip-unchanged bandwidth: theoretically yes, unproven.**
- It adds a per-node cache `rpm_bw_sent/rpm_bw_valid[ctx]` and `continue`s past the master+slave RPM SMD sends when the aggregated bw equals the last accepted value (`02-icc-rpm-skip-unchanged-bw.patch:8-9,23-25,35-36`). Base loop: `icc-rpm.c:275-306` (bw `276`, master send `279`, slave `292`).
- The cache has **no invalidation** on RPM restart, SMD re-init, or system resume. If RPM/NoC loses its votes, Linux keeps skipping "unchanged" re-votes; a missing SDCC→NoC/DDR path vote can stall SDIO register/DMA access → `-110`. `[src]` for the missing invalidation/skip; the RPM-state-loss trigger is `[guess]`.
- Narrower real gap: a send returning `-ENXIO` with `ignore_enxio=true` does **not** return (`icc-rpm.c:286-287,299-300`), yet the patched code still sets `valid=true/sent=bw`, caching a vote RPM never accepted; later identical votes are skipped. `ignore_enxio` is the early RPM-not-ready path (`icc-rpm.c:571`), and by 195 s RPM is up (`[doc]` "0 RPM timeouts"), so this is an unlikely 195 s trigger. `[src]` structure; timing `[guess]`.
- Ordinary SDHCI runtime PM does **not** leave the cache stale: suspend votes bw 0 (`sdhci-msm.c:2944`), resume re-votes `clk_rate` (`2973`), which differs from the cached low value and is re-sent. OPP/icc votes are found at `sdhci-msm.c:2725`, driven by `dev_pm_opp_set_rate` (`392,2741`); bus voter clock `2695-2704`. `[src]`
- Precedent: the existing `bus_clk_rate[]` cache already skips unchanged bus-clock rates (`icc-rpm.c:459-476,486-503`). `[src]`
- Correlation is weak: one bv4 boot vs four bv3, and the same fault occurred pre-bv4 at boot 66 right after a suspend test (`[doc]` bv4 README:21-23). Points at suspend/resume, not the patch.

**Patch 01 — L2 follows CPU: very unlikely direct cause.**
- It only adds a cpufreq notifier that calls `clk_set_rate` on the Krait L2 clock (`01-passport-l2-cache-scaling.patch:113,121-136,178`). The diff touches no MMC/SDIO/icc/regulator code. `[src]`
- L2/CPU rate changes interrupt/DPC latency, not SDIO DMA correctness (SDCC→NoC→DDR does not traverse the CPU-private L2). `[guess]` generic arch. The rxctl wait is 2500 ms (`sdio.c:39,1728`); low L2/CPU should not block a wakeup that long, and latency would be sporadic under load — not a permanent every-scan `-110` from 195 s to reboot. A clock/voltage fault severe enough to wedge the bus would more likely hang/reset the whole SoC (the known silent resets), not leave Android alive with only Wi-Fi dead. `[guess]`

## 2) Other likely causes of a dead BCM4339 on SDIO

- **Missed SDIO/host-wake interrupt or suspend/resume failure — strongest lead.** BCM4339 on SDCC3, 4-bit, non-removable, 100 MHz, vqmmc PM8941 S3 1.8 V, OOB `WL_HOST_WAKE` GPIO 77 EDGE_FALLING with "Trigger type UNVERIFIED" (`qcom-msm8974pro-blackberry-passport.dts:160-200`). SDHCI runtime PM autosuspends after 50 ms, dropping clocks/icc bw and restoring SDR DLL + bw on resume (`sdhci-msm.c:133,2881-2883,2932-2988`). A missed in-band/OOB wake or failed DLL/vote restore after suspend gives exactly control timeouts; the only earlier case was post-suspend (boot 66). `[src]` mechanism + `[doc]` prior case; that 195 s was a suspend/autosuspend event is `[guess]`.
- **Firmware halt without the FWHALT mailbox.** Auto-crash only fires on `HMB_DATA_FWHALT` (`sdio.c:1130-1134`). "failed to change PSK in firmware" can precede a dongle hang; if the mailbox/SDIO read is itself wedged, FWHALT is never read. `[src]` path; PSK→hang link `[guess]`.
- **IO voltage/signal/tuning or shared-rail glitch** at 1.8 V/100 MHz, or vreg_wlan/S3. The microSD slot is a *different* host (`f98a4900`) whose SDR104/1.8 V caused documented instability — do not conflate, but shared PMIC resources remain candidates. `[src]` dts:163-170 + `[doc]` HANDOFF; causal link `[guess]`.
- Generic mainline BCM4339/brcmfmac SDIO rxctl-timeout class (keep-power-in-suspend, disable host autosuspend, OOB IRQ type, nvram/firmware). `[guess]`
- The full-PMIC/TZ silent resets (`[doc]` HANDOFF boots 48-54) are a different whole-phone reset, not this alive-with-dead-Wi-Fi fault.

## 3) Existing brcmfmac recovery — and why it does not run here

- Auto path: mailbox FWHALT → `brcmf_fw_crashed` (`sdio.c:1133`; `core.c:1448`) → coredump + `brcmf_bus_schedule_reset` (`core.c:1465-1467`) → `bus_reset` work (`core.c:1303,1201-1207`) → `brcmf_sdio_bus_reset` (`sdio.c:4160`): unregister IRQ `4168`, `brcmf_sdiod_remove` `4170` (`bcmsdh.c:869-887`: SDIO_DOWN, funcs disabled), `mmc_hw_reset` `4174`, state DOWN `4177`. `[src]`
- **For this fault it never arms.** rxctl timeout (`sdio.c:3276-3292`) calls `brcmf_sdio_checkdied` then returns `-ETIMEDOUT` (`3292`). In the non-DEBUG build `brcmf_sdio_checkdied()` is an empty stub (`sdio.c:3234-3238`, `#else`/`#endif /* DEBUG */` at `3234,3243`); the DEBUG version (`3122-3143`) only logs assert/trap and also does **not** reset. txctl timeout likewise just returns `-ETIMEDOUT` (`2957-2965`). No `brcmf_fw_crashed`, no reset work. `[src]`; assumption: bv4 production kernel builds without `DEBUG`/`BRCMDBG` (its `.config` was not read) — even if it did, checkdied still doesn't reset.
- Userspace recovery that **does** exist: debugfs `reset`, always compiled (`core.c:1307-1308`; write handler `1209-1224` → same reset work): `echo 1 > .../brcmfmac/*/reset`. SDIO `forensics`/`counters` are DEBUG-only (`sdio.c:3228-3230` vs stub `3240`). `[src]`
- `mmc_hw_reset` on SDIO = `mmc_sdio_hw_reset` (`core.c:2073` → `sdio.c:1157`, ops `1204`): >1 func → rescan/hotplug remove-detect (`1166-1172`); else `mmc_power_cycle` + reinit (`1179-1180`). sdhci-msm provides no `card_hw_reset`/`MMC_CAP_HW_RESET` (`[src]` grep), so the init-time hw reset is a no-op (`core.c:2053-2055`) but the runtime bus_ops path still power-cycles. On a wedged bus that CMD52/power-cycle/reinit can block or fail, and `brcmf_sdio_bus_reset` leaves state DOWN with **no in-work re-attach** (`core.c:1201-1207`); recovery may need reprobe/module reload — and a driver reload previously rebooted this device (`[doc]` user report in prompt). Not a proven Wi-Fi-only recovery here.

## 4) Smallest draft patch (NOT built/applied; read-only draft)

Detect 5 consecutive rxctl timeouts and reuse the existing serialized crash/reset work once per boot. Single file, no module reload:

```diff
--- a/drivers/net/wireless/broadcom/brcm80211/brcmfmac/sdio.c
+++ b/drivers/net/wireless/broadcom/brcm80211/brcmfmac/sdio.c
@@ -37,6 +37,7 @@
 #define DCMD_RESP_TIMEOUT	msecs_to_jiffies(2500)
 #define CTL_DONE_TIMEOUT	msecs_to_jiffies(2500)
+#define BRCMF_RXCTL_TO_RESET_THRESH	5
@@ -3252,6 +3253,9 @@ brcmf_sdio_bus_rxctl(struct device *dev, unsigned char *msg, uint msglen)
 	struct brcmf_bus *bus_if = dev_get_drvdata(dev);
 	struct brcmf_sdio_dev *sdiodev = bus_if->bus_priv.sdio;
 	struct brcmf_sdio *bus = sdiodev->bus;
+	/* Passport draft: consecutive control timeouts; one soldered dongle. */
+	static unsigned int rxctl_to_streak;
+	static bool rxctl_reset_done;
@@ -3272,9 +3276,16 @@ brcmf_sdio_bus_rxctl(struct device *dev, unsigned char *msg, uint msglen)
 	if (rxlen) {
 		brcmf_dbg(CTL, "resumed on rxctl frame, got %d expected %d\n",
 			  rxlen, msglen);
+		rxctl_to_streak = 0;
 	} else if (timeleft == 0) {
 		brcmf_err("resumed on timeout\n");
 		brcmf_sdio_checkdied(bus);
+		if (++rxctl_to_streak >= BRCMF_RXCTL_TO_RESET_THRESH &&
+		    !rxctl_reset_done) {
+			rxctl_reset_done = true; /* once per boot: reload reboots this phone */
+			brcmf_err("rxctl: %u timeouts; scheduling chip reset\n",
+				  rxctl_to_streak);
+			brcmf_fw_crashed(&sdiodev->func1->dev);
+		}
 	} else if (pending) {
```

`brcmf_fw_crashed` is already declared (`bus.h:316`) and called from this file (`sdio.c:1133`); it takes `bus_reset_lock` and checks `drvr/removing` before scheduling (`core.c:1177-1183,1448-1468`).

Risks: `[guess]` unless noted.
- **Untested, not built, never run on a phone** (hard rule 1). Source-level draft only.
- `brcmf_fw_crashed` first runs a coredump memdump over the wedged bus (`core.c:1465`), which can add long SDIO timeouts before the reset work is scheduled. Cleaner variant: export a tiny wrapper around static `brcmf_bus_schedule_reset()` to skip the dump (touches `core.c`/`bus.h`).
- The reset is not a clean Wi-Fi-only restart on this phone: it disables SDIO funcs, power-cycles SDCC3 and leaves state DOWN with no in-work re-attach (`sdio.c:4160-4178`, `bcmsdh.c:869-887`, `sdio.c:1179`, `core.c:1201-1207`). Reprobe/reload may be needed, and **a driver reload rebooted the device** (`[doc]`). The auto-reset could trigger that reboot or leave wlan0 down until manual restart. Test only with the user present, BB10 deadman armed, battery-pull available.
- False positives: 5×2.5 s ≈ 12.5 s; a transient stall (PSK/GTK offload, suspend resume) could reset a chip that would recover. Streak clears on success; once-only limits repeats but also no second auto-reset.
- If the root cause is patch 02's stale RPM vote or a rail/voltage issue, `mmc_hw_reset`/power-cycle may not restore the NoC vote or PMIC rail, so recovery can fail or re-wedge. Treats symptom, not cause.
- Function-local statics assume one dongle (true here); an upstreamable form puts the streak in `struct brcmf_sdio`.

## 5) What to log next boot to separate the causes

1. **Patch 01 / L2:** `cat /proc/version`; cmdline `passport_l2.enable`; periodically and around 195 s log `/sys/module/passport_l2/parameters/{l2_khz,set_errors}`. A bad L2/OPP/rail transition would show `set_errors` or a rate/voltage anomaly near the first timeout. `[src]` patch 01.
2. **Patch 02 / RPM:** full dmesg for `qcom_icc_rpm_smd_send ... error` (`icc-rpm.c:284,297`), `-ENXIO`/ignore, RPM SMD/FIFO timeouts; ftrace `qcom_icc_rpm_set`/`icc_set_bw` and the new `rpm_bw_sent/valid` transitions. Confirm the README's "0 RPM timeouts" and capture the last SDHCI/icc vote before 195 s. `[src]`
3. **SDIO IRQ / runtime / system suspend:** dynamic debug for `sdhci-msm`, mmc core, brcmfmac; log `sdhci_msm_runtime_suspend/resume` (`2932,2951`), `dev_pm_opp_set_rate` votes (`392,2944,2973`), DLL restore (`2967`), tuning/signal-voltage, and any mmc timeout/CRC/reset; `/proc/interrupts` and `/sys/kernel/debug/gpio` for in-band SDIO IRQ and GPIO 77 host-wake counts; check whether a 50 ms autosuspend or full suspend/resume preceded the first timeout. `[src]`
4. **Firmware crash vs transport wedge:** exact order of first `resumed on timeout` (`sdio.c:3277`), txctl timeout (`2960`), `mailbox indicates firmware halted` (`1132`), `Firmware has halted or crashed` (`core.c:1463`), PSK/wsec error, scans `-110`; plus `logcat -b all`, `wpa_supplicant -dd`, and (DEBUG kernel only) `.../brcmfmac/*/counters` (`rx_ctlerrs,regfails,intrcount,lastintrs`) and `forensics` (`sdio.c:3228`). FWHALT/trap = firmware; no FWHALT with rising regfails/timeouts = transport/IRQ/vote. `[src]`
5. **Power/rail/thermal + surviving log:** vqmmc S3/vreg_wlan voltage/state, PMIC/BB10 reset reason, battery V/temp, CPU/L2 OPP and rail near 195 s; note microSD host `f98a4900` SDR104/1.8 V is separate but shares PMIC. This fault does not reset the phone (boot 98 was user-ended), so capture `dmesg`/pstore/ramoops (`ramoops@13fc000`, dts:150-157) or a live stream to the Mac; card logs lose the last seconds only on a reset. `[doc]` HANDOFF live-log/pstore notes.
6. **Controlled A/B:** repeat bv4, then `passport_l2.enable=0` (isolates patch 01), then a build without patch 02; explicitly exercise suspend/resume + scan and a connect/PSK cycle (boot 66 and the 195 s PSK failure both point there). Fall back to bv3 if it recurs, per the bv4 README. `[doc]`

Bottom line: neither patch is shown to cause it; patch 02 has a real but early-boot-only cache gap and no resume invalidation, while patch 01 has no source path to SDIO. The symptom matches a missed SDIO/wake IRQ or suspend-resume/vote failure better than the L2 change, and brcmfmac's automatic chip reset does **not** run for a control timeout in the production build — the draft reuses the existing debugfs/crash reset work but carries the same reload/reboot risk already seen on this phone.
