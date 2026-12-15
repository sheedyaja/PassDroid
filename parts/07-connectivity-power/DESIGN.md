<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 07: connectivity and power — design

Date: 2026-12-10. Nothing here has been built or run on a phone. Host tests only (`tests/test.sh`).

## Sources

| Short name | What | How it was read |
|---|---|---|
| PL | `upstream/Blackberry-10-Linux-Passport` @ 015cc4b | local clone: `launcher/initrd/init`, `launcher/bb10-scripts/get-firmware.sh`, `launcher/fwcpio/fwcpio.c`, `launcher/dts/qcom-msm8974pro-blackberry-passport.dts`, `passport-battery.dtsi`, `passport-thermistors.dtsi`, `launcher/modules/passport-usbin/passport-usbin.c`, `launcher/docs/{status,debugging,how-it-works}`, `image/files/…` (NetworkManager, `passport-wifi-country`, `modules-load.d`, `50-passport-mb-end`) |
| B2D | `upstream/bb2droid` @ c9880b8 | local clone: `devices/classic/android/device/wifi/*`, `bluetooth/*` (incl. `q20-bt-addr.sh`, `sepolicy/`), `rootdir/bin/q20-boot.sh` (`wifi-mac`, `firmware-import`), `rootdir/etc/init.classic.rc` |
| CFG | `upstream/passport_defconfig.snapshot` | local: `CONFIG_CFG80211=y`, `MAC80211=m`, `BRCMFMAC=m`, `BT=m`, `BT_HCIUART=m`, `BT_HCIUART_BCM=y`, `RFKILL=y`, `BATTERY_MAX17042=m`, `GENERIC_ADC_THERMAL=m`, `MAGIC_SYSRQ=y`, `PASSPORT_HANDOFF=y` |
| P02 | `parts/02-boot-glue/` as of 2026-12-10 (in progress, read only) | `init-wrapper`, `init.passport.boot.rc`, `passport-boot.sh`, `mb-end-android`, `passport-modprobe`, `mk-android-initrd.sh`, `mk-dtb-android.sh` |
| AOSP | android.googlesource.com, branch `android12L-release` | fetched 2026-12-10 and read line by line (by a helper agent, base64 `?format=TEXT`): `packages/modules/Wifi` `WifiNative.java`, `WifiShellCommand.java`; `external/wpa_supplicant_8` `wpa_supplicant/hidl/1.4/supplicant.cpp`, `wpa_supplicant/Android.mk`, `wpa_supplicant/config.c`; `system/bt` `vendor_libs/linux/interface/*`; `frameworks/opt/net/wifi` `libwifi_hal/Android.mk`; `system/netd` `server/RouteController.{h,cpp}`; `system/core` `init/ueventd_parser.cpp`, `init/ueventd.cpp`, `healthd/BatteryMonitor.cpp` |
| LNX | mainline Linux, torvalds/linux master at 07aa4b02beee (2026-12-10) | fetched: `net/bluetooth/hci_sync.c`, `drivers/bluetooth/hci_bcm.c`, `drivers/bluetooth/btbcm.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/common.c`. **Not** the Passport kernel (7.3.8 + 21 commits); part 01 should confirm the same lines there |

Anything marked **(memory)** was not read in a source during this work and must be checked at the first build
or on the phone.

## 1. Wi-Fi

### Driver and interface

BCM4339 on `sdhc_3` (SDIO), `brcm,bcm4339-fmac`, out-of-band host-wake on TLMM 77, `brcm,ccode-map-trivial`
(PL dts). `brcmfmac` is a module loaded by the initrd after `sdhci-msm` (PL `init`, kept by P02 `init-wrapper`).
`cfg80211` is built in (CFG). The interface is `wlan0`; no `p2p-dev-wlan0` (brcmfmac's `p2pon` parameter is not set).

### Which HAL and supplicant

**Supplicant HAL only, no vendor Wi-Fi HAL.**

- Every `BOARD_WLAN_DEVICE` value selects a vendor `libwifi-hal` written for a vendor driver (`bcmdhd` →
  `libwifi-hal-bcm`, `qcwcn`, …); with none, `libwifi-hal-fallback`, whose function-table init returns
  `WIFI_ERROR_NOT_SUPPORTED` (AOSP `libwifi_hal/Android.mk`). `libwifi-hal-bcm` speaks bcmdhd's private
  nl80211 vendor commands and the `firmware_path` module parameter, which brcmfmac does not have.
- Without `android.hardware.wifi` in the manifest, the framework skips interface creation through the HAL and
  uses the interface named by the property `wifi.interface`, default `wlan0` (AOSP `WifiNative.java`
  `createStaIface` → `handleIfaceCreationWhenVendorHalNotSupported`). So: no `android.hardware.wifi@1.x-service`
  in the build, `wifi.interface=wlan0` set explicitly.
- `wpa_supplicant` from `external/wpa_supplicant_8` with `BOARD_WPA_SUPPLICANT_DRIVER := NL80211`, HIDL 1.4
  (the only version on the branch), unified rc (`BoardConfig-connectivity.mk`). No
  `BOARD_WPA_SUPPLICANT_PRIVATE_LIB`: with it empty the build defines `ANDROID_LIB_STUB` (AOSP
  `wpa_supplicant/Android.mk` l.59-60), right for a driver without vendor driver commands.
- Lost without a vendor HAL: link-layer statistics, firmware logging, connected-MAC randomisation (it sets the
  MAC through the vendor HAL), SoftAP interface creation. The overlay turns MAC randomisation off
  (`rro/PassportWifiOverlay`, resource name **(memory)**). Hotspot is out of scope.
- Alternative if the framework turns out to need a vendor HAL: `BOARD_WLAN_DEVICE := emulator`
  (`libwifi-hal-emu`, goldfish's generic nl80211 HAL; AOSP `Android.mk` lists it). Not chosen first: it was
  written for `mac80211_hwsim` and its behaviour on brcmfmac is unknown.

### Supplicant configuration

The supplicant HAL builds `/data/vendor/wifi/wpa/wpa_supplicant.conf` from the template
`/vendor/etc/wifi/wpa_supplicant.conf` (or `/system/etc/wifi/…` if the vendor copy fails) and attaches
`/vendor/etc/wifi/wpa_supplicant_overlay.conf` when readable; likewise `p2p_supplicant_overlay.conf` (AOSP
`hidl/1.4/supplicant.cpp` `kStaIfaceConfPath`, `kVendorTemplateConfPath`, `kSystemTemplateConfPath`,
`kStaIfaceConfOverlayPath`, `kP2pIfaceConfOverlayPath`). The template comes from the package
`wpa_supplicant.conf` **(memory: module name)**. Overlays (`wifi/`): `disable_scan_offload=1` (no
vendor PNO), `p2p_disabled=1`; adapted from B2D, Apache-2.0 notice kept.

### Regulatory and country

`cfg80211` is built in, so it requests `regulatory.db` (and `.p7s`) at boot, from the initrd's `/lib/firmware`
(P02 `mk-android-initrd.sh` packs both). Later requests (`iw reg reload`, none expected) go through
`firmware_class.path`. brcmfmac offers 5 GHz only after a country is set (PL `passport-wifi-country`); the dts's
`brcm,ccode-map-trivial` lets a cfg80211 country reach the firmware. The phone has no modem to tell Android its
country, so `country=` from the network file goes into the headless supplicant file and, at the framework
hand-over, `cmd wifi force-country-code enabled XX` on every boot (AOSP `WifiShellCommand.java` l.493). Whether
that setting survives a reboot was not checked; it is re-applied anyway.

### MAC address

brcmfmac replaces the Broadcom default `00:90:4c:c5:12:38` from the firmware with a random address at each load
(LNX `brcmfmac/common.c` l.291). PL's NetworkManager config keeps that per-boot address. A new address every
boot gives a new DHCP lease every boot, which makes headless `adb connect` guesswork. `passport-net.sh run` sets a
locally administered address derived from SHA-256 of a tag and the card's CID (B2D `q20-boot.sh wifi-mac`, its
tmpfs rule) while `wlan0` is down (`mac=keep` in the file turns this off). The framework keeps it, since without a
vendor HAL it does not set MACs. The address is never logged and never stored. Which NVRAM `macaddr=` the
Passport's BB10 file carries was not checked; the Debian image's note that brcmfmac randomises the MAC at load
(PL `image/files/etc/NetworkManager/conf.d/10-passport.conf`) suggests the Broadcom placeholder.

## 2. Firmware once the ramdisk is gone

| File (kernel request name) | From | Initrd | After the hand-over |
|---|---|---|---|
| `brcm/brcmfmac4339-sdio.bin`, `.txt` (NVRAM) | the user's BB10 (`get-firmware.sh`) | yes (P02, or upstream `fwcpio` prepended on the phone) | `/mnt/vendor/passport-fw/brcm/` |
| `brcm/BCM4335C0.hcd`, `brcm/BCM.hcd` | the user's BB10 | yes | same |
| `regulatory.db`, `.p7s` | wireless-regdb (redistributable) | yes | `/vendor/firmware` → tmpfs |
| `qcom/a330_*.fw` | linux-firmware | yes | `/vendor/firmware` → tmpfs (part 05) |

How the user's files reach the phone: under BB10, `get-firmware.sh` copies `/base/lib/firmware/bcm/firmware_bcm4339.bin`,
`bcm_cfg_bcm4339_windermere3row_11.ini` and `/base/lib/firmware/bluetooth/BCM_BCM4339_Windermere.hcd` to
`passport-firmware/brcm/` on the card's FAT partition and prints a `cksum` line for each (PL). The initrd gets
them either built in (development) or, for release kits, from `fwcpio` on the phone: a fixed 1 MiB newc archive
put in front of the xz initrd, so `linux,initrd-end` stays valid (PL `fwcpio.c`). Both are P02/part 08 matters.

After the hand-over Android's first stage frees the ramdisk. Every later request (brcmfmac reload or firmware
crash recovery, hci reset with re-patch, the GPU's first open) needs another place. P02's design: a tmpfs at
`/mnt/vendor/passport-fw`, named by `firmware_class.path=` on the command line (the kernel's direct loader looks
there first), filled at `post-fs` from `/vendor/firmware` and the FAT, then remounted read-only. This part keeps
that and supplies **`bin/passport-fw.sh import`**, which checks every BB10 file before placing it: size bounds,
NVRAM must be `key=value` text, firmware and patch must be binary, and, if part 08 saves `get-firmware.sh`'s
three `cksum` lines as `passport-firmware/CKSUMS`, an exact match. A failing file is not placed (a stale copy is
removed); `vendor.passport.fw.{wifi,nvram,bt}` say `ok`, `missing` or `bad`. It is the same job as P02's
`passport-boot.sh fw-import` plus the checks: one of the two should call the other (REPORT, requests to part 02).
`passport-fw.sh check DIR` is the same check for the BB10 installer or a person. ueventd's `firmware_directories`
is not needed: it serves only the user-mode helper, and the kernel's direct loader reads `firmware_class.path`.

## 3. Headless Wi-Fi and adb before any screen

Goal (ROADMAP M2): Wi-Fi and `adb` over TCP work although no display, no keyboard and no Settings app work.

**The file.** `passport-network/wifi.txt` on the FAT partition (BB10: `/accounts/1000/removable/sdcard/…`), format
in `wifi/wifi.txt.example` (placeholders only). Keys: `ssid`, `security` (wpa2|wpa3|open), `psk` or `psk_hex`,
`country`, `ip` (dhcp or ADDRESS/PREFIX) and `gateway`, `hidden`, `adb` (tcp|off), `adb_port`, `handover`
(framework|headless), `mac` (card|keep), `remove_after_import`. Optional `passport-network/adb_keys`: the
user's adb public key, appended once to `/data/misc/adb/adb_keys` so no "Allow USB debugging?" dialog is needed.
Strict parsing: unknown or repeated keys, out-of-range values, a non-printable passphrase are refused with the
reason in the boot log (never the value). SSID goes to the supplicant as hex; the passphrase in quotes, which is
safe for embedded `"` because the supplicant ends a quoted value at the last `"` (AOSP `config.c`
`wpa_config_parse_psk`, `os_strrchr`).

**Flow** (`init/init.passport.connectivity.rc`, `bin/passport-net.sh`):

1. `post-fs-data`: `passport-net.sh prepare` checks the file, writes `/data/vendor/wifi/passport/wpa.conf`
   (0600 root), installs adb keys, sets `vendor.passport.net.state` = none | bad | ready.
2. `ready` and `init.svc.netd=running` start `passport-wifi` (`passport-net.sh run`): wait ≤ 30 s for `wlan0`,
   stable MAC, `wlan0` up, `/vendor/bin/hw/wpa_supplicant -i wlan0 -D nl80211 -c …` (its own instance, no
   control socket), then DHCP through busybox `udhcpc` (static armhf busybox shipped as
   `/vendor/bin/busybox-passport`; Android 12 has no DHCP client outside the Java NetworkStack) or the static
   address. adb: `service.adb.tcp.port`, then `ctl.restart adbd` **(memory: `ctl.restart` starts a stopped
   service)**.
3. `sys.boot_completed=1` with `handover=framework`: init stops `passport-wifi` (its process group, i.e. the
   supplicant and udhcpc) and `passport-net.sh handover` removes the address and rule, deletes `wpa.conf`, runs
   `cmd wifi set-wifi-enabled enabled`, forces the country, and once per file content `cmd wifi add-network`
   (or `connect-network` if absent) `<ssid> wpa2|wpa3|open <passphrase> [-h]` (AOSP `WifiShellCommand.java`
   l.525, 591, 613; `-h` = hidden, l.1068). The network then lives in the framework's store and shows in
   Settings. `remove_after_import=yes` deletes the file from the card afterwards. `psk_hex` cannot be handed over
   (the shell command quotes a passphrase); the log says to add the network in Settings.
4. `handover=headless`: the headless connection stays for the whole boot; the framework's Wi-Fi must stay off
   (development).

**Routing before the framework.** netd flushes all ip rules when it starts and installs its own; none of them
looks up the `main` table, and everything unclaimed hits `unreachable` at priority 32000 (AOSP
`RouteController`: lowest netd priority is `VPN_OVERRIDE_SYSTEM` 10000; `Init()` calls `flushRules()`). A plain
`ip addr add` would therefore not let adb answer. The headless script adds `from <our address> lookup main` at
priority **9000** (below all of netd's) and puts its default route in `main`; the rule is removed on DHCP
deconfig, when the supplicant ends, and at the hand-over. Because netd's `Init` flushes rules, the service starts
only after `init.svc.netd=running`.

**Races and limits.**

- Default Settings: `def_wifi_on=false` and background scanning off on a fresh `/data` (SettingsProvider
  overlay; names **(memory)**), so the framework does not start its own supplicant on `wlan0` while ours runs.
  After a framework hand-over, `wifi_on` is 1 and the framework starts Wi-Fi itself at the next boot's
  `boot_completed`, while ours is being stopped by the same event: a short overlap is possible. To check on the
  phone (`logcat -b all | grep -i supplicant` around boot_completed).
- Our supplicant may register the supplicant HIDL service while it runs **(memory: whether
  `wpas_hidl_init` runs without `-O`/`-g`)**; it disappears when the instance is stopped.
- A boot that never completes (M2 without graphics) is ended by part 02's boot budget (1200 s default,
  `androidboot.passport.boot_budget=0` for development) — headless Wi-Fi does not keep the phone alive.
- The passphrase is in plain text on the card's FAT, readable from BB10 or any computer. `remove_after_import`
  limits that to the first boot.
- userdebug only: `adb_keys`, `ctl.restart`, `cmd wifi` from a vendor script are not things a user build should
  allow (sepolicy/SELINUX.md).

## 4. Bluetooth

**Kernel side.** With `-DPASSPORT_BT` the dts puts `brcm,bcm43438-bt` (hci_bcm, serdev) on `blsp2_uart1`
(0xf995d000), 3 Mbaud, `shutdown-gpios` TLMM 89 (PL dts). P02's init-wrapper loads `hci_uart` (and `rfcomm`)
when that node exists; `hci0` registers, btbcm downloads the patch from the initrd. btbcm asks for
`brcm/<hw_name>.<board>.hcd`, `brcm/<hw_name>.hcd`, `brcm/BCM.<board>.hcd`, `brcm/BCM.hcd` (UART: no postfix;
`<board>` = the first root compatible with `/` → `-`) (LNX `btbcm.c`). Both plain names are provided; upstream
status: "driver and patch load, controller registers, day-to-day use not proven" (PL `status.md`).

**HAL.** `android.hardware.bluetooth@1.1-service.btlinux` (AOSP `system/bt/vendor_libs/linux/interface`): finds
the rfkill whose `/sys/class/rfkill/rfkillN/type` is `bluetooth` and writes its `state`; waits for the index on
the mgmt control channel; binds `HCI_CHANNEL_USER` on **hci0** (hard-coded); runs as `bluetooth` with
`net_admin net_bt_admin`, capability `NET_ADMIN`. This is the AOSP HAL made for a kernel HCI device; the
UART HAL with `libbt-vendor` (B2D) would need the UART without the kernel's hci_uart. `passport-hw.sh bt-rfkill`
makes that one `state` node writable by group `bluetooth` (B2D did the same by fixed name). The kernel's
`rfcomm`, which P02 loads, is unused by Android (its stack is in user space) but harmless.

**Bluetooth address.** btlinux sets no address (AOSP: nothing in the directory reads or writes one); the stack
uses what the controller reports. The kernel programs an address only if btbcm judges the chip's default
invalid: its list has `BCM4334B0`, `BCM4345C5`, `BCM43430A0`, … but no BCM4335/4339 entry (LNX `btbcm.c`
`btbcm_check_bdaddr`); then hci_bcm sets `HCI_QUIRK_USE_BDADDR_PROPERTY` and `hci_dev_setup_sync` programs
`local-bd-address` from the DT (LNX `hci_bcm.c` l.646, `hci_sync.c`). So the outcome depends on what this chip
reports, which nobody has looked at:

1. **Check first (under Debian, part 00/M1):** `btmgmt info` (or `hciconfig -a`). If the address equals the one
   BB10 shows in its Bluetooth settings, it is in the chip's OTP: nothing to do.
2. If it is a shared default (like the Classic's NVRAM placeholder, B2D): a ~40-line addition to a device-local
   copy of the btlinux HAL (Apache-2.0) — after binding the user channel, send Broadcom `Write_BD_ADDR`
   (opcode `0xFC01`, 6 bytes little-endian) with the address from `/data/vendor/bluetooth/bdaddr` and wait for
   Command Complete. `bin/passport-bt-addr.sh` (adapted from B2D, Apache-2.0) maintains that file: `androidboot.btmacaddr`
   if part 08 passes BB10's address, else a locally administered address drawn once. That the address survives
   the stack's `HCI_Reset` on this chip is **(memory)**; the HAL change is part 04's code, not written here.
3. Kernel alternative, only if 2 is rejected: a btbcm default-address entry for this chip plus a per-phone
   `local-bd-address` in the dtb (built per phone by part 08). Listed in `kernel-requests.md` as conditional.

## 5. Battery and charger

**Kernel side (all read-only).** MAX17047 fuel gauge at 0x36 on `blsp1_i2c3`, `max17042_battery` (module),
power supply `max170xx_battery`. The PM8941 charger keeps charging with BB10's settings; the PMIC write gate
refuses charger writes, so `qcom_smbb` is disabled (PL dts). `passport-usbin` (out-of-tree, read-only, polls the
charger's USB/DC valid bits once a second) registers `passport-usbin`, type `USB`, property `online`, and names
the gauge as its supplicant, so the gauge reports Charging / Discharging / Full itself (PL module header).
Debian loads `passport-usbin` from `modules-load.d` and the gauge by modalias. Android loads neither on its own,
so `passport-hw.sh power-modules` loads the gauge, then `passport-usbin` (in that order: the module calls
`power_supply_changed()` once at load for the already registered gauge), through P02's
`/vendor/bin/passport-modprobe` (modules in `/vendor/lib/modules`, part 04). (ueventd's `modalias_handling`
would load the gauge from `/vendor/lib/modules` too — AOSP `ueventd.cpp` l.308 — but not the out-of-tree
module, which has no modalias; explicit loading keeps the order.)

**Health HAL.** `android.hardware.health@2.1-service` with the default implementation: healthd's
`BatteryMonitor` classifies `/sys/class/power_supply/*/type`: `Battery` → the battery, `USB` → a USB charger
(counted only if `online` is readable); it reads `status`, `health`, `present`, `capacity`, `voltage_now`,
`current_now`, `charge_counter`, `charge_full`, `cycle_count`, `temp`, `technology` (AOSP `BatteryMonitor.cpp`).
No device-specific health code is needed if the gauge's values are sane.

**The temperature risk.** `temp` is passed through as tenths of a degree, and Android's BatteryService shuts the
phone down above `config_shutdownBatteryTemperature` (68 °C **(memory)**). The MAX17047 reads its own thermistor
input; whether that input carries the Passport's pack thermistor is unknown (the vendor protection reads the
PMIC VADC `batt_therm` instead, PL `passport-battery.dtsi`). A bogus high value would shut Android down at every
boot — harmless (it returns to BB10 by part 02's shutdown path) but useless. `passport-hw.sh battery-check` flags
a value outside −20…60 °C (`vendor.passport.power.temp=suspect`, reason in the card log). Fix if suspect: a small
device health implementation (`healthd_board_init` / override of `UpdateHealthInfo`) that takes the temperature
from the `battery-thermal` zone (milli-°C, divide by 100). Check under Debian first:
`cat /sys/class/power_supply/max170xx_battery/temp`.

**Low battery.** BatteryService powers off at 0 % unplugged; that goes through `on shutdown` → part 02's
`mb-end-android` → BB10, which then handles a flat battery as it always does.

## 6. Thermal

Unchanged from upstream and part 02: `bb10_spf2` (BB10's thermal policy as a kernel module) is the first module
the initrd loads, before the 15-second wait; the dtb's CPU trips and the battery zone (`passport-battery.dtsi`:
77 °C passive → 300 MHz, 80 °C critical → `hw_protection` reboot) stay in the kernel. Android adds **no** thermal
HAL at first: `ThermalManagerService` runs without one, and AOSP's default thermal HAL 2.0 implementation reports
fixed fake values **(memory)**, which would be worse than none. Nothing in Android writes
`/sys/module/bb10_spf2/parameters/*` or thermal-zone policies; the SELinux notes keep it so. A real thermal HAL
reading the existing zones (for throttling status in Settings and apps) is a later improvement, not needed for M4.
The kernel's `hw_protection` reboot runs `/sbin/reboot` as a usermode helper; P02 owns making that path end in
BB10 under Android.

## 7. Reboot, power-off and the hand-off driver

All owned by part 02; this part only fits in:

- Reboot, power-off, low-battery and over-temperature shutdowns all set `sys.powerctl`; init queues the
  `shutdown` trigger, where P02's `exec … mb-end-android` syncs, remounts read-only, sets `deadman=1`, unbinds the
  hand-off driver and waits; the PMIC watchdog resets the phone into BB10 about 100 s later (P02 rc and script).
  Init stops `passport-wifi` with the other services; nothing of this part needs to run at shutdown (the radios are
  reset with the SoC).
- Without a power button, power-off is reached from software: the power menu (part 06 maps a key to it),
  Android 12's Quick Settings power button **(memory)**, or `adb reboot -p`. A dead button does not block any of
  these.
- `alive`: **this part never writes `/sys/module/passport_handoff/parameters/*`** (checked by the tests). P02's
  `passport-alive` is the only writer, so there is one place that decides whether the phone is healthy. What this
  part must respect: every `exec` it adds is bounded (each wait in its scripts is ≤ 30 s), because an `exec` holds
  init's command queue; long-running work (`passport-wifi`) is a service, and the hand-over uses
  `exec_background`.
- Not done here: no `reboot`-reason handling (every reason ends in BB10), no charger mode (`androidboot.mode`
  is never `charger`; BB10 handles charging while off).

## 8. Files

| File | Installed as | Notes |
|---|---|---|
| `init/init.passport.connectivity.rc` | `/vendor/etc/init/hw/` | imported after P02's rc |
| `bin/passport-net.sh` | `/vendor/bin/` | headless Wi-Fi, udhcpc script, hand-over |
| `bin/passport-fw.sh` | `/vendor/bin/` | firmware checks and import (to be called by P02's post-fs step) |
| `bin/passport-hw.sh` | `/vendor/bin/` | power modules, battery check, rfkill permissions |
| `bin/passport-bt-addr.sh` | `/vendor/bin/` | Bluetooth address file (Apache-2.0, from B2D) |
| `wifi/*_overlay.conf` | `/vendor/etc/wifi/` | Apache-2.0, from B2D |
| `wifi/wifi.txt.example` | not installed | the user copies it to the card |
| `device-connectivity.mk`, `BoardConfig-connectivity.mk` | part 04 includes them | assume this folder at `device/blackberry/passport/connectivity/` |
| `manifest_{wifi,bluetooth,health}.xml` | `DEVICE_MANIFEST_FILE` | drop one if its module ships its own fragment |
| `overlay/…/SettingsProvider/…/defaults.xml` | static overlay | Wi-Fi off on fresh data |
| `rro/PassportWifiOverlay/` | RRO on `com.android.wifi.resources` | MAC randomisation off |
| `sepolicy/` | not enabled yet | notes and a draft `file_contexts` |
| `tests/test.sh` | not installed | host tests |
