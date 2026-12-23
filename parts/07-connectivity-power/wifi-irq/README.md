# Wi-Fi host-wake interrupt: level high

State: on the phone since 2026-12-22 (device tree only). No fault since then. The fault is rare, so this is good
evidence and not proof.

## Fault

The Wi-Fi chip stops to answer: `brcmf_sdio_bus_rxctl: resumed on timeout`, then each command fails with -110 until
the phone restarts. Seen in 3 starts, at 195 s, 219 s and 449 s, each time near a new connection, a scan or a wake-up.

## Probable cause

The chip tells the kernel on GPIO 77 that it has data. The device tree had `IRQ_TYPE_EDGE_FALLING`, copied from a
watch and marked UNVERIFIED. The brcmfmac handler is written for a level ("out-of-band interrupt is level-triggered").
With an edge, one missed edge can stop the driver for good.

Evidence for level high:

- Measured with the old setting: the line was low in 150 of 150 samples while 216 interrupts came. Idle is low.
- The Lune Pass device tree for the same phone uses `IRQ_TYPE_LEVEL_HIGH` on GPIO 77.
- `qcom-msm8974pro-samsung-klte-common.dtsi` (same SoC family) uses a high level.

## Results (kernel bv4, L2 patch off)

| Check | Result |
|---|---|
| Interrupt type | Level, 9 to 79 interrupts/s, no storm |
| Run time | 17 h 46 min, no reset, 0 rxctl timeouts in the full card log |
| Reconnect test, 10 min: Wi-Fi off, on, scan | 28 cycles, 0 timeouts, 0 brcmfmac errors |
| 15 MB of random data to the phone | 20 s, checksum correct |

In 7 of the 28 cycles the phone had no address after 30 s. wpa_supplicant logged ASSOC-REJECT status 16
(authentication timeout). The signal was -81 to -86 dBm on 5 GHz, so the weak signal is the probable reason; it was not
tested nearer to the router.

The old setting had no such test, so there is no direct comparison. It also had long runs without the fault.
