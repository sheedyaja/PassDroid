<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 07: requests to part 01 (kernel config) and part 02 (boot glue)

From the design in `DESIGN.md`. Each line says why. None asks for a driver change.

## Part 01: kernel config fragment

| Option | Want | Why |
|---|---|---|
| `CONFIG_CFG80211` | `y` (as now) | Built in, so `regulatory.db` loads from the initrd at boot |
| `CONFIG_CFG80211_REQUIRE_SIGNED_REGDB`, `CONFIG_CFG80211_USE_KERNEL_REGDB_KEYS` | as in `passport_defconfig` today; confirm | The `regulatory.db.p7s` in the initrd must verify, or cfg80211 stays at world regulatory |
| `CONFIG_BRCMFMAC`, `CONFIG_BRCMFMAC_SDIO` | `m` (as now) | Loaded by the initrd in upstream's order |
| `CONFIG_BT`, `CONFIG_BT_HCIUART`, `CONFIG_BT_HCIUART_BCM`, `CONFIG_BT_HCIUART_SERDEV` | `m`, `m`, `y`, `y` | Kernel hci0 for the btlinux HAL. The HCI user channel is part of the Bluetooth core (no option) |
| `CONFIG_BT_RFCOMM`, `BNEP`, `HIDP` | may stay; unused | Android's stack is in user space; harmless |
| `CONFIG_RFKILL` | `y` (as now) | btlinux writes `/sys/class/rfkill/rfkillN/state` |
| `CONFIG_BATTERY_MAX17042` | `m` (as now) or `y` | Fuel gauge; if `m`, its `.ko` goes to `/vendor/lib/modules` (part 04) |
| `CONFIG_POWER_SUPPLY` | `y` | health HAL reads `/sys/class/power_supply` |
| `CONFIG_FW_LOADER` | `y`; `CONFIG_FW_LOADER_USER_HELPER` not needed | Direct loading from `firmware_class.path` (part 02's tmpfs) |
| `CONFIG_PACKET`, `CONFIG_UNIX`, `CONFIG_INET`, `CONFIG_IP_MULTIPLE_TABLES`, `CONFIG_IP_ADVANCED_ROUTER`, `CONFIG_FIB_RULES` | `y` | DHCP (`udhcpc` uses packet sockets), ip rules for the headless route and for netd |
| `CONFIG_NETFILTER_XT_MATCH_QUOTA2`, `…_OWNER`, `…_BPF` etc. | Android's usual netd set (part 01's own list) | netd must start, or nothing routes after the hand-over |
| `CONFIG_THERMAL_GOV_STEP_WISE`, `CONFIG_GENERIC_ADC_THERMAL` (`m`), `CONFIG_QCOM_SPMI_VADC` (`m`) | as now | Battery zone and case estimate; Android adds no thermal policy |
| Conditional: a btbcm default-address entry for the BCM4339 | only if the phone check in DESIGN.md §4 shows a shared default **and** the HAL route is rejected | Would let `local-bd-address` in a per-phone dtb set the address. Not requested now |

Also: confirm on the Passport kernel the lines this design relies on from mainline master (DESIGN.md "LNX"):
brcmfmac's random-MAC replacement (`common.c`), btbcm's firmware names and default-address list (`btbcm.c`),
hci_bcm's `USE_BDADDR_PROPERTY` (`hci_bcm.c`).

## Part 02: boot glue

1. **Firmware import with checks.** `init.passport.boot.rc` fills `/mnt/vendor/passport-fw` with
   `passport-boot.sh fw-import`. Please make that step run `/system/bin/sh /vendor/bin/passport-fw.sh import`
   (or have `fw_import` call it), so files from the card are checked (size, kind, optional `CKSUMS`) before the
   kernel can load them. Same source and destination as today; adds `vendor.passport.fw.{wifi,nvram,bt}`.
   Keep a single implementation, whichever part holds it.
2. **Keep in the initrd:** `brcm/brcmfmac4339-sdio.{bin,txt}`, `brcm/BCM4335C0.hcd` and `brcm/BCM.hcd`,
   `regulatory.db` and `.p7s` (as `mk-android-initrd.sh` does now), and the 30-second wait for `wlan0` before
   the hand-over.
3. **`hci_uart` before the hand-over** when the dts has `PASSPORT_BT` (as now). The btlinux HAL needs hci0 to exist
   and be patched; it does not load modules. `rfcomm` is not needed by Android; loading it is harmless.
4. **FAT mount at post-fs** (as now): `passport-net.sh prepare` (post-fs-data) reads `passport-network/` there,
   and the hand-over may delete `passport-network/wifi.txt` (`remove_after_import=yes`), so the mount must stay
   read-write.
5. **`passport-modprobe`** must accept module names with `-` (`passport-usbin`); Android's `modprobe -d` looks them
   up in `modules.dep` (part 04 installs `passport-usbin.ko` there).
6. **Boot budget.** A headless M2 boot without graphics never reaches `boot_completed`; the 1200 s budget then
   returns to BB10. Fine; worth one line in part 02's docs that `androidboot.passport.boot_budget=0` is the
   development switch for long headless sessions.
7. **`alive`:** this part never writes the hand-off driver's parameters and bounds every `exec` it adds to ≤ 30 s
   of waiting. If part 02 changes `passport-alive`'s rules (for example, ping only after boot_completed), tell
   part 07: the headless Wi-Fi assumes pings continue during a long boot within the budget.
