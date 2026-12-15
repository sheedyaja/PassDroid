# Upstream Passport Linux v0.3, taken into the Android build

Source: kernel tag v0.3 (73b5b840), the seven Passport commits after e82b94ab (our base). All seven apply cleanly.

| Patch | What it gives Android |
|---|---|
| 01 clk rcg2 / mmcc GFX3D | GPU clock from the apps side, MMPLL2 kept on |
| 02 icc-rpm | stops re-sending rejected interconnect ids |
| 03 a3xx | GPU recovery power-cycle, real busy counter (devfreq) |
| 04 panel | panel re-init after sleep |
| 05 cpuidle | no RCU stall reports in system sleep |
| 06 spmi gate | lets passport-usbin turn charging ON (BB10 can hand over with it off) and RTC alarm |
| 07 sdhci-msm | only waits for a power irq when the 1.8 V bit changes (needed for SDR104) |

Built: zImage-5 (cksum 425406693, 8056928), build-m3 base (includes the spin-table highmem fix). Module CRCs unchanged.

Card speed (SDR104, 100 MHz) is in the device tree, not the kernel: fastsd.dtb = safe.dtb + two lines from v0.3's linux.dtb
(pm8941 l13 min 1.8 V; mmc@f98a4900 `no-1-8-v` replaced by `max-frequency = <100000000>`). cksum 2241834007 56773.

Not adopted: our own OPP table keeps higher CPU voltages than upstream (stability); v0.3's app/bootstrap (would replace our launcher).
Not tested on the phone yet (battery flat, 2026-12-12).

Charging note: passport-usbin must be loaded in Android with the gate patch, or a phone left on a cable can still drain.

## Charger module (v0.3 launcher/modules/passport-usbin)

Ours was read-only, so when BB10 hands over with charging off (seen upstream 2026-12-09) Android never charges: likely why
the battery ran flat overnight on a cable. v0.3's module writes BB10's own two values on a plug-in edge with charging off.
The writes only pass with patch 06 (zImage-5); on zImage-3 the gate refuses them and nothing changes. Built against build-m3,
same vermagic. Install in Android with usbin/usbin-install.sh (keeps the old one as .v02). Header path flattened in Makefile.

Ready set (not staged): zImage-5 425406693, fastsd.dtb 2241834007, passport-usbin.ko.
The ROM releases from nghoang (2026-12-08, v88): binaries only, no source; eMMC flash ROM, old vendor kernel. Not used.
