# Lune Pass (gitlab.com/nlunyev/bb-passport-debian-by-lune): what helps the Android port

This first study is incomplete. The full study of all 19 patches is in `lune-pass-detailed.md`.

Read 2026-12-21 at commit aa9851a4. Source reading only: nothing was run on our phone. Same phone model and same
7.3.8 base kernel. Its kernel patches are GPL-2.0.

| Their patch | What it does | Our state |
|---|---|---|
| 0007 passport-l2 | L2 clock follows the fastest CPU (vendor table) | Not in our kernel: the L2 stays at 1728 MHz while the shared rail goes down to 800 mV. They report two hangs on a pvs10 phone with an undervolt and a fixed L2, and call the L2 the likely cause |
| 0012 icc-rpm | Skips a bandwidth request that the RPM already holds | Not in our kernel. Without it their RPM stopped after about 25 sleep cycles and the phone reset |
| 0025 a3xx | GPU clamps to idle after 300 ms; bus vote falls 500 ms late | Same fault as our boot 91 hang. Our busvote3 removes the vote per frequency step; the 300 ms clamp is new for us |
| 0006 + CPU OPP bandwidth | CPU load raises the DDR rate (they measured memcpy 1.2 -> 1.9 GB/s) | Not in our kernel. More speed, more heat, more RPM requests: only after 0012 |
| 0011 brcmfmac | Wi-Fi stays associated in suspend, wake by GPIO 77 | Useful only when system suspend works for us |
| build/usb | DWC3 device mode as modules + device tree | Could give adb over USB |
| launcher | Waits 60 s after BB10 is up; 3 of 8 early launches reset | Cheap to copy. They say the cause is not proven |

Limits: our freezes of 2026-12-11 also happened with the rail fixed at 985 mV, so the L2 cannot explain all resets.
Their voltages are for pvs10 and ours are for pvs14: do not copy their voltage table.
Not useful: the modem notes (our modem already works), the Debian, Phosh and internal-storage parts (writes the eMMC).
