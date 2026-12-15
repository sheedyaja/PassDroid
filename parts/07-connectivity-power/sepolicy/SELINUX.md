<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 07: SELinux notes

The bring-up build is `userdebug` with `androidboot.selinux=permissive` (part 02's dtb arguments), and every
script of this part runs as `u:r:su:s0`, as part 02's scripts and bb2droid's do. Nothing in this folder is needed
until the project moves to enforcing. `file_contexts` here is a draft; no `.te` file is shipped yet because an
untested `.te` breaks the build (neverallow checks) for no gain while permissive. Collect real denials on the
phone first (`dmesg | grep avc` while permissive logs them all), then write the `.te` files from this list.

| Who | Needs | AOSP already allows? |
|---|---|---|
| supplicant (`hal_wifi_supplicant_default`) | `/vendor/etc/wifi/*_overlay.conf`, nl80211 sockets, `/data/vendor/wifi/wpa` | yes (system/sepolicy `hal_wifi_supplicant.te`, `vendor_configs_file`) |
| btlinux HAL (`hal_bluetooth_default`) | `bluetooth` socket family with HCI user channel (`capability net_admin`), write the rfkill `state` of hci0 | socket and net_admin: check (`hal_bluetooth.te` was written for UART HALs); rfkill state: label it `sysfs_bluetooth_writable` with a `genfscon`/file_contexts line for the real `/sys/devices/.../rfkill/rfkillN/state` path (as bb2droid `bluetooth/sepolicy/file_contexts` does) |
| btlinux HAL, address addition (part 04) | read `/data/vendor/bluetooth/bdaddr` | yes (`bluetooth_data_file`) |
| health HAL (`hal_health_default`) | read `/sys/class/power_supply/*` | yes once the real device directories are labelled `sysfs_batteryinfo`: add `genfscon sysfs` lines for the gauge (`.../f9925000.i2c/i2c-N/N-0036/power_supply/max170xx_battery`, I2C bus number to read on the phone) and for `passport-usbin` (under the SPMI SID0 device). Paths not yet known: read them under Debian with `readlink -f /sys/class/power_supply/*` |
| `passport_hw` (new, from `passport-hw.sh`) | load modules (`sys_module`, `vendor_kernel_modules` read), read power_supply, chown/chmod one rfkill `state`, `setprop vendor.passport.power.*` | no: new domain |
| `passport_bt_addr` (new) | as bb2droid's `q20_bt_addr` (its `q20_bluetooth.te`): read `ro.boot.btmacaddr`, write `/data/vendor/bluetooth`, read `/dev/urandom` | no: new domain, copy bb2droid's rules |
| `passport_net` (new) | read the FAT mount (part 02's label for `/mnt/vendor/passport-fat`), write `/data/vendor/wifi/passport`, run `wpa_supplicant` and busybox `udhcpc`, `ip` (netlink route, `net_admin`), set `service.adb.tcp.port` and `ctl.restart` for adbd, append to `/data/misc/adb/adb_keys`, run `cmd wifi` (binder to `wifi` service) | no. Several of these are things only `su`/system may do (adb keys, `ctl.*`, `cmd wifi`): for a `user` build the headless path should simply not exist. Recommendation: keep `passport-net.sh` userdebug-only (part 04: install it only when `TARGET_BUILD_VARIANT != user`) |
| everyone | must **not** write `/sys/module/passport_handoff/parameters/*` or `/sys/module/bb10_spf2/parameters/*` | part 02's domain only; add `neverallow` lines once these sysfs nodes have their own type |
