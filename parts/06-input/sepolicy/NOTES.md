<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SELinux notes for part 06 (draft, not compiled)

`passport_input.te` and `file_contexts` give the two input daemons and the touchpad start script one vendor
domain, `passport_input`. Nothing here has been built with `m selinux_policy` or run.

| Need | Rule | Check in the LineageOS 19.1 tree |
|---|---|---|
| Read and grab `/dev/input/event*` | `input_device:chr_file rw_file_perms` | label of `/dev/input(/.*)?` is `input_device` in system/sepolicy `file_contexts` |
| Create uinput devices | `uhid_device:chr_file rw_file_perms` | that `/dev/uinput` is labelled `uhid_device` (believed so, from memory of system/sepolicy; not read for this part) |
| Find devices by name | `sysfs` dir/file/lnk_file read | `/sys/class/input/*/device/name` may carry a more specific sysfs label; `audit2allow` on the phone will say |
| Run the start script | `vendor_shell_exec`, `vendor_toolbox_exec` | `log` and `sleep` are toybox; `cat` too |
| Meta+m signal | `self:process signal`, `r_dir_file(passport_input, passport_input)`, `proc:dir r_dir_perms` | that listing `/proc` is not hit by a neverallow for vendor domains |
| Mode state file | `passport_input_data_file` under `/data/vendor/passport` | `data_file_type` attribute is enough for a vendor data dir |
| `vendor.passport.input.ready` | set by the module loader (su in bring-up) | a user build needs a `property_contexts` entry (`vendor_passport_input_prop`) and a `set_prop` rule |
| Module loader | runs as `u:r:su:s0` (bring-up, like part 02) | a user build needs a domain with `sys_module` and `vendor_file:system module_load`, or use `vendor_modprobe` |

Bring-up runs with `androidboot.selinux=permissive` (part 02 boot arguments), so a missing rule shows as an
`avc: denied ... permissive=1` line and does not stop anything. Collect those on the phone and fold them in.
