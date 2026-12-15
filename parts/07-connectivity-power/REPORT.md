# Part 07: connectivity and power — report
Date: 2026-12-10   Worked by: coding agent, side session of the coordinator

## Summary

Design and files for Wi-Fi, Bluetooth, battery/charger, thermal and the shutdown path, for part 04 to include.
Decisions, each with its source in `DESIGN.md`:

- **Wi-Fi:** mainline brcmfmac over nl80211 with the **supplicant HAL only, no vendor Wi-Fi HAL**. The framework
  then uses `wifi.interface` (`wlan0`). Supplicant overlays are adapted from bb2droid.
- **Firmware after the ramdisk:** part 02's tmpfs (`firmware_class.path=/mnt/vendor/passport-fw`) stays.
  `passport-fw.sh` adds checks before a file from the card is placed: size, kind, and the `cksum` lines that
  `get-firmware.sh` already prints.
- **Headless bring-up:** `passport-network/wifi.txt` on the FAT partition is read by `passport-net.sh`. It runs
  its own supplicant, busybox `udhcpc` or a static address, and adb over TCP with keys taken from the card. A
  priority-9000 ip rule gets around netd's policy routing. At `boot_completed` the network is handed to the
  framework through `cmd wifi`, or the headless connection stays (`handover=headless`).
- **Bluetooth:** the kernel's hci0 (hci_uart + hci_bcm) through AOSP's `btlinux` HAL on the HCI user channel.
  The Bluetooth address is an open phone check: a HAL addition is designed but not written. The address file
  script is adapted from bb2droid.
- **Battery and charger:** load `max17042_battery`, then `passport-usbin`; use the default health HAL 2.1. A
  plausibility check flags a bogus gauge temperature, which would otherwise make Android shut down. Linux writes
  nothing to the charger.
- **Thermal:** nothing changes. `bb10_spf2` stays first (part 02) and Android gets no thermal HAL yet.
- **Reboot and power-off:** entirely part 02's path. This part never writes the hand-off driver's parameters
  (the tests check it) and keeps every `exec` short.

No earlier files existed in this folder apart from `BRIEF.md`; the stopped agent left nothing else.

## Deliverables

| File | What |
|---|---|
| `DESIGN.md` | the design, sources, and what is from memory |
| `bin/passport-net.sh` | headless Wi-Fi: prepare, run, udhcpc events, hand-over |
| `bin/passport-fw.sh` | firmware `check DIR` and `import` |
| `bin/passport-hw.sh` | `power-modules`, `battery-check`, `bt-rfkill` |
| `bin/passport-bt-addr.sh` | Bluetooth address file (Apache-2.0, adapted from bb2droid `q20-bt-addr.sh`) |
| `init/init.passport.connectivity.rc` | init fragment |
| `wifi/wpa_supplicant_overlay.conf`, `wifi/p2p_supplicant_overlay.conf` | supplicant overlays (Apache-2.0, from bb2droid) |
| `wifi/wifi.txt.example` | network file, placeholders only |
| `device-connectivity.mk`, `BoardConfig-connectivity.mk` | makefile fragments |
| `manifest_wifi.xml`, `manifest_bluetooth.xml`, `manifest_health.xml` | VINTF fragments |
| `overlay/…/SettingsProvider/…/defaults.xml`, `rro/PassportWifiOverlay/` | Wi-Fi off on fresh data; MAC randomisation off |
| `sepolicy/SELINUX.md`, `sepolicy/file_contexts` | notes and a draft (not enabled) |
| `tests/test.sh` | host tests |
| `kernel-requests.md` | requests to parts 01 and 02 |

## What was run

- `sh tests/test.sh` on this Mac: **456 passed, 0 failed** under `/bin/sh`, `dash` and `bash` (Homebrew), run
  several times. It covers every script and action with fake trees and stand-ins:
  - **Firmware:** good, missing, truncated, wrong kind and changed files; `CKSUMS` with tabs or CRLF; the FAT
    partition left unchanged; a stale bad copy removed.
  - **Network file:** 19 kinds of malformed files refused without leaking the passphrase; exact passphrase bytes
    (spaces, `#`, `"`); CRLF; wpa2, wpa3, open, hidden and `psk_hex`.
  - **adb keys:** installed once each, with junk lines ignored.
  - **Headless run:** the wait for `wlan0`, a stable MAC that is locally administered, per card and never logged,
    static and DHCP addressing, the ip rule and its removal, and the adb properties.
  - **Hand-over:** framework and headless modes, `add-network` with a `connect-network` fallback, the `-h` flag,
    the country forced on every boot, the network given only once, `remove_after_import`, and a failed add retried.
  - **Bluetooth address:** made once and kept; the group bit cleared; reserved LAP addresses never used;
    `androidboot.btmacaddr`.
  - **Power:** module order, missing modules, temperature bounds; the rfkill node chosen by type.
  - **Static checks:** SPDX headers and bb2droid notices; nothing writes `passport_handoff` or a power_supply
    node; no `dd`, `adb`, `ssh` or `diskutil` run by a script; no firmware files in the folder; every rc script
    exists; no `$` variables in the rc; the XML is well-formed; every makefile source exists.
- `SHELLS=/bin/ksh sh tests/test.sh`: 168 passed, 12 failed. All 12 are in one test case, the wait for `wlan0`.
  ksh93's built-in `sleep` bypasses the stand-in that makes `wlan0` appear, so ksh93 is not in the default list.
  This is a limit of the test harness, not a finding about the script.
- AOSP (android12L-release) and mainline-kernel sources were fetched and read for the claims marked with them in
  `DESIGN.md`. Three earlier assumptions were corrected from them:
  - btlinux writes the rfkill `state` in sysfs, not `/dev/rfkill`.
  - The kernel can program a DT `local-bd-address` for some Broadcom chips.
  - `cmd wifi` has `-h` for hidden networks.

## Not verified

- **Nothing has run on a phone or in an Android build.** A passing host test says nothing about the phone.
- **Shells and build:** the scripts were not run under **mksh**, Android's shell (not installed here), or with
  toybox. No `.mk`, manifest, overlay or RRO has been through the Android build: module names (`wpa_supplicant.conf`),
  resource names (`def_wifi_on`, `def_wifi_scan_always_available`,
  `config_wifi_connected_mac_randomization_supported`), duplicate VINTF fragments and the RRO are unchecked.
- **Framework Wi-Fi:** that it runs on brcmfmac with no vendor Wi-Fi HAL has been read from the source, never seen
  running.
- **Headless routing:** the rule at priority 9000 (start after netd, survive until the hand-over) and adbd
  answering over it.
- **Two supplicants:** whether our headless supplicant registers the supplicant HIDL service, and whether it
  overlaps the framework's at `boot_completed`.
- **Phone facts never read:**
  - the Bluetooth address the BCM4339 reports;
  - the MAX17047 `temp` value;
  - the sysfs paths of the gauge and `passport-usbin` (needed for SELinux labels);
  - the NVRAM's `macaddr=`.
- **Bluetooth:** that a `Write_BD_ADDR` survives the stack's `HCI_Reset` (from memory).
- **Shutdown path:** Android 12's Quick Settings power button and `ctl.restart` starting a stopped service are from
  memory.
- **Firmware checks:** the size bounds in `passport-fw.sh` are loose guesses, not the measured sizes of the
  10.3.3.3216 files.

## Open questions

1. **Bluetooth address (DESIGN.md §4):** check under Debian what `btmgmt info` shows against BB10's Bluetooth
   address. Nothing to do if it is the phone's own address; otherwise part 04 adds the `0xFC01` write to a copy of
   the btlinux HAL. That decision waits for the check.
2. **Gauge temperature:** sane under Debian? If not, part 04 needs a device health implementation that reads the
   `battery-thermal` zone.
3. **`passport-busybox` in vendor:** the same static busybox as the initrd (GPL-2.0, source offer in the release
   kit), or no DHCP in headless mode (static `ip=` only)? The design ships it if `PASSPORT_BUSYBOX` is set.
4. **Wi-Fi network file:** kept in plain text on the card by default. Should part 08's installer write it from the
   BB10 app (with `remove_after_import=yes` as the default)?
5. **Firmware import:** one implementation, part 02's or this part's (request 1 to part 02).

## Requests to other parts

- **Parts 01 and 02:** see `kernel-requests.md`.
  - Part 02 is asked to call `passport-fw.sh import` at post-fs and to keep the firmware, `hci_uart` and the
    `wlan0` wait in the initrd.
  - Part 01 is asked to keep the Wi-Fi, Bluetooth, rfkill, gauge and ip-rule options; nothing new is needed.
- **Part 04:**
  - **Include and install:** include `device-connectivity.mk` and `BoardConfig-connectivity.mk` with this folder
    at `device/blackberry/passport/connectivity/`, and import `init.passport.connectivity.rc` after
    `init.passport.boot.rc`.
  - **Modules:** put `max17042_battery.ko` and `passport-usbin.ko` with their `modules.dep` in
    `/vendor/lib/modules`.
  - **Firmware in the image:** ship `regulatory.db` and `.p7s` in `/vendor/firmware`.
  - **Variants:** install `passport-net.sh` only in userdebug and eng builds.
  - **Bluetooth address:** if open question 1 needs it, add the address write to a device copy of the btlinux HAL.
  - **First build:** report back any module or resource name from the "Not verified" list that the build rejects.
- **Part 06:** a key or gesture for the power menu. Power-off has no hardware button on this phone.
- **Part 08:**
  - **Firmware checksums:** save `get-firmware.sh`'s three `cksum` lines as `passport-firmware/CKSUMS` on the FAT.
  - **Installer:** consider writing `passport-network/wifi.txt` and `adb_keys` from the BB10 app.
  - **Bluetooth address:** optionally pass BB10's Bluetooth address as `androidboot.btmacaddr` (only if open
    question 1 says it is needed).
- **Part 00 / M1, on the phone under Debian:**
  - `btmgmt info`;
  - `cat /sys/class/power_supply/max170xx_battery/temp`;
  - `readlink -f /sys/class/power_supply/*`;
  - `readlink -f /sys/class/rfkill/*`;
  - `grep macaddr` in the NVRAM file;
  - the sizes of the three firmware files.
