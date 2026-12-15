<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 06: requests to the kernel and boot parts (01, 02)

No kernel driver change is requested. Everything below is configuration or packaging.

## Part 01 (kernel config)

| Option | Want | Why | State in `passport_defconfig` snapshot |
|---|---|---|---|
| `CONFIG_INPUT_UINPUT` | `y` (or `m` loaded before the daemons) | passport-keysd and passport-touchpadd create their devices through `/dev/uinput` | `y` |
| `CONFIG_INPUT_EVDEV` | `y` | Android and the daemons read `/dev/input/event*` | `y` |
| `CONFIG_KEYBOARD_QCOM_SPMI` | `m` (keep a module) | loaded late, as upstream (below) | `m` |
| `CONFIG_RMI4_CORE`, `CONFIG_RMI4_I2C` | `m` (keep modules) | loaded late; `rmi_i2c` carries both the display touch and the keyboard surface | `m`, `m` |
| `CONFIG_RMI4_F11`, `CONFIG_RMI4_F12` | `y` | the surface may be F11 or F12 (dts has both nodes) | `y`, `y` |
| `CONFIG_INPUT_PM8941_PWRKEY` | no change | not used (upstream uses `kpwr-poll`) | `m` |

Please keep these as they are when the Android fragment is merged, and have the checker flag them if a fragment
changes them. Also build the out-of-tree `launcher/modules/kpwr-poll` against the Android-config kernel.

## Part 02 (boot glue) and part 04 (where modules are installed)

1. **Do not load `qcom-spmi-keypad` or `rmi_i2c` (or `rmi_core`) from the ramdisk or at coldplug.** Upstream
   blacklists both for coldplug and loads them 30 s and 40 s after reaching multi-user, because "a boot-time load
   reset the phone" (`image/files/etc/modprobe.d/`, `etc/systemd/system/passport-late-input.service`). Part 06's
   `passport-input-modules.sh` does that load after `sys.boot_completed`. If Android's first stage or ueventd
   would load modules by alias from `/vendor/lib/modules` (for example a `modules.load` list or
   `ueventd` module autoloading via `modalias`), these three must be left out of it. Part 02 owns the module
   helper (`passport-modprobe`), so please confirm which path would load them early, if any.
2. Install `qcom-spmi-keypad.ko`, `rmi_core.ko`, `rmi_i2c.ko` and `kpwr-poll.ko`, with `modules.dep`, in
   `/vendor/lib/modules`, where `/system/bin/modprobe -d /vendor/lib/modules` finds them.
3. `/dev/uinput` must exist with mode 0660 group `uhid` (AOSP `ueventd.rc` does this; check that the Passport
   `ueventd.passport.rc` does not override it).
4. The input daemons start only after boot is complete and the modules are loaded, so the deadman/alive work of
   part 02 does not depend on them, and nothing in boot waits for a key (part 02 DESIGN rule 3).
