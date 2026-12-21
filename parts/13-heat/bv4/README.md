# bv4 test kernel: bv3 + two patches from Lune Pass

Source: gitlab.com/nlunyev/bb-passport-debian-by-lune, commit aa9851a4, build/kernel/patches 0007 and 0012 (GPL-2.0),
unchanged. Goal: fewer silent resets. It is not a heat fix: L2 at 1728 or 384 MHz made no difference to our heat before.

- 01: the L2 clock follows the fastest CPU. Needs CONFIG_PASSPORT_L2_SCALE=y. Off switch on the kernel command line:
  `passport_l2.enable=0`. Current rate: /sys/module/passport_l2/parameters/l2_khz, errors: set_errors.
- 02: the bus driver does not resend a bandwidth value that the RPM already holds. A failed send is sent again.

Built 2026-12-21, zImage-bv4 cksum 347930580, 8062424 bytes, release 7.3.8-passport-m3-ge82b94abbad0 (same modules).
Not staged and not tested on the phone yet.

Review by Command Code (source only, 2026-12-21): no serious fault. Checked: L2 clock index, sleeping context, lock
order, L2 rates (300 MHz becomes 307.2 MHz), resend after a failed RPM request. Three low risks, all theoretical:
a failed CPU speed-up can raise the L2 for a moment; a failed L2 change cannot stop the CPU voltage from going down;
a core that never changed its clock keeps the L2 at 1728 MHz (safe, but no gain). Watch set_errors in the test.

## First phone run (boot 98, 2026-12-21)

- bv4 boots; L2 scaling is on. 0 RPM timeouts, 0 GPU lockups in 10309 s (2 h 52 min).
- Wi-Fi stopped at 195 s: `brcmf_sdio_bus_rxctl: resumed on timeout`, then every scan fails with -110 until the end.
  Boots 94-97 (bv3) do not show it. The only earlier case came right after a suspend test (boot 66). One bv4 boot is
  not enough to blame bv4: repeat it, and go back to bv3 if it happens again.
- How the last boots ended: 94 and 97 clean shutdowns (97 at 0 %); 95 without a shutdown line at 89 %, 3.93 V, 1909 s
  (a silent reset); 96 without one at 9 %, but the cell was at 2.97 V under a 1 A load, so probably an empty battery;
  98 was ended by the user, so it is not a reset.

Second run (boot 99): 840 s, ended by a battery pull. Wi-Fi connected, no rxctl timeout, no RPM timeout. So the Wi-Fi
stop is not permanent with bv4: one of two starts. One kernel warning at 285 s, `spurious spmi irq received for
apid=40`, in the charger input poll; the phone went on. The PMIC interrupt is masked by the gate, not part of bv4.

Third start (2026-12-21 14:26): hand-off at 14:26:09, then BB10 started again at 14:27:46. No boot folder on the card, so
the kernel reset before the initrd wrote its first log (inside about the first 26 s). BB10 had been up for more than
three minutes, so waiting longer after BB10 starts does not prevent it. bv4 so far: 3 starts, 2 ran, 1 early reset.
Lune Pass reports early resets too (3 of 8 starts) with a different kernel.

Fourth start (2026-12-21 14:54, card folder boot-100): reset without any error at 88 s, while Android was starting.
Battery 86 % at 3.99 V, on USB power. So bv4: 4 starts, 2 ran, 2 resets in the first 90 s. The four bv3 starts before it
had no reset in the first 90 s. The sample is small, but bv4 looks worse, not better. Next: bv3 again as the control,
then one patch at a time (the L2 patch is the first suspect: many CPU speed changes while Android starts).

L2 patch off (2026-12-21 16:55, `passport_l2.enable=0` in the device tree, RPM patch still on, launched by hand): first
start good. Up more than 15 min, 600 of 600 pings answered in 10 min, no Wi-Fi, RPM or GPU timeout, one kernel WARNING.
One start proves nothing yet: with the L2 patch on, 2 of 4 starts were good. More starts are needed.

Second start with the L2 patch off (2026-12-21 17:34, launched from the Mac, probably without a battery pull): good.
600 of 600 pings answered in 10 min, no Wi-Fi, RPM or GPU timeout, no kernel WARNING. The first start ended cleanly
after 33 min. Score: L2 patch on, 2 of 4 starts good; L2 patch off, 2 of 2 good.

Third start with the L2 patch off (2026-12-21 18:12, launched from the Mac after a new BB10 start): good. 600 of 600
pings answered in 10 min, no Wi-Fi, RPM or GPU timeout, no kernel WARNING.

Result: L2 patch on, 2 of 4 starts good; L2 patch off, 3 of 3 good. The L2 patch is the likely cause of the early resets,
but the sample is small (three good starts in a row have a chance of 1 in 8 at a 50 % failure rate). Setting for daily
use: bv4 with `passport_l2.enable=0`, so only the RPM message patch is active. Older silent resets on bv3 (for example
boot 95, 89 % battery, 1909 s) are a separate open fault.

One-hour YouTube test on the same start (2026-12-21 18:27 to 19:28, L2 patch off, cable in, battery full): stable, but
too hot. No reset, no Wi-Fi, RPM, GPU or display timeout; one "spurious spmi irq" WARNING (apid 43).

| Minutes since the test start | Chip | Battery sensor | CPU limit |
|---|---|---|---|
| 2 | 74 C | 40.8 C | 1728 MHz |
| 11 | 81 C | 45.3 C | 960 MHz |
| 16 | 76 C | 46.6 C | 384 MHz |
| 32 | 78 C | 48.2 C | 384 MHz |
| 59 | 83 C | 50.3 C | 384 MHz |

The limits (CPU 384 MHz, GPU 100 to 200 MHz) do not stop the rise. The earlier 14-minute test (boot 94) was too short to
show this. The fuel gauge reports 34.0 C while the battery thermistor (PMIC ADC `batt_therm`, the input that the vendor
protection uses) reports 50 C. The gauge shows only whole values (25.0, 30.0, 34.0), so do not trust it. Android uses the
gauge value, so Android does not see a hot battery. The user reports smooth video at the 384 MHz limit. The L2 clock
stays at 1728 MHz with the patch off, which may add heat; not measured. Video decoding is in software.

360p against the hour test (2026-12-21 20:25, 15 min, same boot, cable in, same screen brightness): no useful difference.
The quality of the hour test was asked as 480p but not checked.

| Minutes | 360p: chip, battery, limit | Hour test: chip, battery, limit |
|---|---|---|
| 0 | 78 C, 40.7 C, 1574 MHz | 72 C, 40.5 C, 1728 MHz |
| 6 | 80 C, 44.1 C, 960 MHz | 78 C, 43.5 C, 1267 MHz |
| 12 | 78 C, 46.4 C, 384 MHz | 78 C, 45.9 C, 384 MHz |
| 15 | 77 C, 46.6 C, 384 MHz | 76 C, 46.3 C, 384 MHz |

So a lower video quality does not fix the heat. The decoder used 42 to 65 % of a core at 960 MHz or more, and 163 to 174 %
at the 384 MHz limit: the same work takes longer at a lower clock. Next: battery current with the cable out, per part.

Battery power per state (2026-12-21 21:00 to 21:13, cable out, L2 patch off, 100 s settle time, 80 s average):

| State | Current | Power | CPU use | Chip |
|---|---|---|---|---|
| Screen off | 360 mA | 1.5 W | 3 % | 51 C |
| Home screen, normal light | 536 mA | 2.2 W | 5 % | 53 C |
| Video, normal light | 966 mA | 3.9 W | 44 % | 72 C |
| Video, low light | 930 mA | 3.7 W | 44 % | 77 C |

The screen light costs about 0.15 W. The video adds 1.7 W to the home screen. The idle floor of 1.5 W has the CPU almost
stopped (no deep sleep). The gauge current is a slow average: wait at least 90 s after a change of state.

CPU limit test (2026-12-21 21:14 to 21:36, same video, cable out, normal light, start at 42 C or less): a lower limit
gives no saving that this test can show.

| Limit | Power | CPU use | Chip at the end |
|---|---|---|---|
| 960 MHz | 3.5 W | 56 % | 67 C |
| 576 MHz (the driver used 384) | 3.6 W | 82 % | 65 C |
| 1728 MHz | 3.4 W | 44 % | 73 C |
| 1728 MHz, run at 21:09 | 3.9 W | 44 % | 72 C |

Two runs of the same setting differ by 0.5 W, so smaller savings stay hidden. The chip was 6 to 8 C cooler with a limit.

Idea for the next kernel, not tested: one fixed, low L2 rate, set once at start. The L2 stays at 1728 MHz now while the
shared CPU rail goes down to 800 mV; the vendor table pairs that voltage with an L2 of 576 MHz or less. A fixed low L2 is
inside the voltage limit at every CPU speed, and it avoids the many L2 changes of patch 01. It could help the silent
resets and the heat. Against it: the resets of 2026-12-11 also came with the rail fixed at 985 mV, and memory-heavy work
gets slower.
