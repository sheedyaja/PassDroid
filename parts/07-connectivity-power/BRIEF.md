# Part 07: connectivity and power — brief

Depends on part 04 and milestone M2.

## Goal
Wi-Fi and Bluetooth through Android settings, battery and charger state in the status bar, thermal policy kept, clean reboot and power-off back to BB10.

## Inputs
- `upstream/.../launcher/initrd/init` (load order of `brcmfmac`, `hci_uart`; firmware only in the initrd), `launcher/bb10-scripts/get-firmware.sh` and `launcher/fwcpio/` (how firmware is copied from the user's own BB10), `launcher/modules/bb10_spf2` and `passport-usbin`, dts battery and thermistor files.
- `parts/02-boot-glue/DESIGN.md` for the shutdown path.
- `upstream/bb2droid/devices/classic/android/device/wifi/` and `bluetooth/` for how the Classic imports firmware from the card and sets the Bluetooth address.

## Deliverables
Wi-Fi HAL and supplicant configuration for brcmfmac (nl80211), Bluetooth HAL for a kernel HCI device, health HAL reading the fuel gauge and charger-present module, firmware import at boot, `REPORT.md`.

## Constraints
Linux does not control the charger; keep the PMIC write gate. Firmware is never committed.

## Done when
Join a network from Settings, pair a Bluetooth device, battery percentage and charging state shown, reboot and power-off return to BB10, all on the phone.
