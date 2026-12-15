# Part 09: later hardware — brief

Depends on milestone M4. None of this works under Debian upstream either, so each item starts with kernel work on the Passport kernel, not Android work.

| Item | Starting point |
|---|---|
| USB | Upstream stops BB10's USB controller before the hand-off and nothing brings it back; one test boot had a USB serial console (`launcher/docs/status.md`, `debugging.md`). Would give adb over USB |
| Suspend, screen blank and wake | Broken upstream; watchdog pets run on CPU0 and must continue |
| Audio | Untested upstream; codec and DSP path unknown on mainline for this board |
| Sensors | Untested; expect IIO drivers and an IIO sensors HAL |
| Cameras | Untested |
| Modem, calls, SMS, GPS | Untested; BB10 starts the modem and Linux does not talk to it |
| Keyboard backlight, notification LED, vibration | Untested |

One sub-part per item, each with its own brief when it is started. `REPORT.md` per item.
