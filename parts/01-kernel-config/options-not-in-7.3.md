# Android options that are missing, renamed or held back in the Passport 7.3.8 tree

Sources compared: AOSP `kernel/configs` at main@bd79f38 (2025-03-27) — `s/android-5.10/android-base.config`,
`s/android-5.10/android-recommended.config`, `s/android-5.10/android-recommended-arm.config`,
`c/android-6.12/android-base.config` and the `CONFIG_ARM` group of both `android-base-conditional.xml`.
Tree: `Blackberry-10-Linux-Passport-Kernel` main@e82b94abbad06d39715a977ca63c55db3f255ffb
(Linux 7.3.8). "Missing" means no `config` entry for the symbol in any `Kconfig*` file of
that tree (checked with grep over the tree in the build container). "Forced off" was seen in a
real `merge_config.sh` + `make ARCH=arm LLVM=1 olddefconfig` run.

Nothing here was checked on a phone. What Android userspace does without an option is from
reading AOSP and from general knowledge, and is marked as expectation, not observation.

## 1. Not in this tree (removed from mainline, or only in Android Common Kernels)

| Option (AOSP fragment) | Status in 7.3.8 | What replaces it / what to do |
|---|---|---|
| `ANDROID` (S-base) | Removed from mainline | Nothing needed; binder no longer depends on it |
| `ASHMEM` (S-base, C-base) | Removed from staging in 5.18 | memfd (`MEMFD_CREATE=y`, default). Part 04 must set `sys.use_memfd=true` so libcutils uses memfd instead of `/dev/ashmem` |
| `ION` (S-rec) | Removed in 5.11 | dma-buf heaps: `DMABUF_HEAPS`, `DMABUF_HEAPS_SYSTEM`, `DMABUF_HEAPS_CMA` (in `android.config`) |
| `ANDROID_LOW_MEMORY_KILLER` (wanted off) | Removed | Already absent; lmkd uses PSI (`PSI=y`) |
| `ANDROID_PARANOID_NETWORK` (wanted off) | Never in mainline | Already absent. Effect: the kernel does not restrict socket creation to the `inet` group; Android's permission checks in system_server still apply |
| `CPU_FREQ_TIMES` (C-base) | ACK only | `CPU_FREQ_STAT=y`; Android 12 reads per-uid times through the time_in_state BPF programs (needs `BPF_SYSCALL`, tracepoints) |
| `UID_SYS_STATS` (S-base, C-base) | ACK only | None. Expect storaged to log that `/proc/uid_io` is missing; per-uid I/O stats are absent. Not a boot blocker (expectation) |
| `NETFILTER_XT_MATCH_QUOTA2`, `..._QUOTA2_LOG` (S-base, C-base) | ACK only | `NETFILTER_XT_MATCH_QUOTA` is set; netd's BandwidthController uses quota2 for interface quotas and alerts. Expect errors from those rules at boot and no data-usage alerts. If netd turns out to abort on it (to see at M2), the fix is carrying the ACK `xt_quota2.c` patch, which is a kernel source change and needs its own decision |
| `DM_DEFAULT_KEY` (C-base), `DM_BOW` (S-rec) | ACK only | Not needed: no metadata encryption and no checkpointing on the card layout |
| `SDCARD_FS` (S-rec) | ACK only, deprecated | Android 12 uses FUSE (`FUSE_FS=y`, already set) for emulated storage. Part 04 must not enable sdcardfs props |
| `USB_CONFIGFS_F_ACC`, `USB_CONFIGFS_F_AUDIO_SRC`, `USB_CONFIGFS_UEVENT` (S-base) | ACK only | Not needed for adb/MTP over configfs; USB is off anyway (section 3) |
| `NF_CT_PROTO_DCCP`, `NF_CT_PROTO_UDPLITE` (S-base, C-base) | Removed as options | UDP-Lite tracking is part of the UDP tracker; DCCP was removed from the kernel. Nothing to do |
| `BPFILTER` (wanted off) | Removed | Already absent |
| `USELIB` (wanted off), `DEVKMEM` (cond, wanted off) | Removed | Already absent |
| `EMBEDDED` (S-base) | Replaced | `EXPERT=y`, already in passport_defconfig |
| `REFCOUNT_FULL` (S-rec) | Removed; full refcount checking is always on | Nothing to do |
| `SCHED_DEBUG` (C-base) | Removed; its files are always built | Nothing to do |
| `ARM_CRYPTO` (S-rec arm) | Menu removed | Arch crypto symbols are selected directly |
| `CRYPTO_SHA2_ARM_CE` (S-rec arm) | Moved into the SHA-2 library | Krait (ARMv7) has no ARMv8 crypto extensions, so the CE code would not run on the Passport anyway. `KERNEL_MODE_NEON=y` is set |
| `BACKLIGHT_LCD_SUPPORT` (S-rec) | Removed | `BACKLIGHT_CLASS_DEVICE=y` already in passport_defconfig |
| `TABLET_USB_GTCO` (S-rec) | Removed | Not wanted (USB tablets) |

## 2. Renamed or with a new dependency in this tree

| Wanted | In 7.3.8 | What `android.config` does |
|---|---|---|
| `IP_NF_FILTER`, `IP_NF_MANGLE`, `IP_NF_RAW`, `IP_NF_NAT`, `IP_NF_SECURITY`, `IP_NF_TARGET_*`, `IP_NF_ARPTABLES`, `IP_NF_ARPFILTER`, `IP_NF_ARP_MANGLE` | Depend on the new `NETFILTER_XTABLES_LEGACY` and `IP_NF_IPTABLES_LEGACY` (legacy sockopt tables). Without them the first merge silently dropped all of these | Sets `NETFILTER_XTABLES_LEGACY=y`, `IP_NF_IPTABLES_LEGACY=y`. Android 12's `iptables` is the legacy binary |
| `IP6_NF_*` | Same, behind `IP6_NF_IPTABLES_LEGACY` | `android-optin.config` sets `IP6_NF_IPTABLES_LEGACY=y` |
| `IFB` | Needs `NET_ACT_MIRRED` (or `NFT_FWD_NETDEV`) | Sets `NET_ACT_MIRRED=y` |
| `XFRM_INTERFACE` | Needs `IPV6` | Moved to `android-optin.config` |
| `NETFILTER_XT_TARGET_TRACE` | Needs `IP_NF_RAW` or `IP6_NF_RAW` | Satisfied through the legacy tables above |
| `DEFAULT_SECURITY_SELINUX` | Still a choice, but it only sets the default `CONFIG_LSM` order | Merged `CONFIG_LSM="landlock,lockdown,yama,loadpin,safesetid,selinux,smack,tomoyo,apparmor,ipe,bpf"`; only built LSMs are active, and the only one built is SELinux (plus the always-on capability module) |

## 3. Held back because passport_defconfig sets the opposite value

The brief and AGENTS.md require every option set in `passport_defconfig` to keep its value. These
AOSP requirements conflict and are therefore NOT in `android.config`. The two that Android
functionally needs are in `android-optin.config`, waiting for a decision.

| passport_defconfig | AOSP wants | Kept | Consequence (expectation) | Where |
|---|---|---|---|---|
| `# CONFIG_IPV6 is not set` | `IPV6=y` + 16 IPv6 options, `XFRM_INTERFACE` | off | netd, clatd, the DNS resolver and tethering assume IPv6 sockets; netd programs ip6tables at start. Expect errors at boot; whether netd keeps running on 12L without IPv6 is unknown. Since adb over Wi-Fi is the M2 debug path, this should be decided before M2 | `android-optin.config` |
| `# CONFIG_USB_SUPPORT is not set` | `USB_SUPPORT`, `USB`, `USB_GADGET`, `USB_CONFIGFS`, `USB_CONFIGFS_F_FS`, `USB_CONFIGFS_F_MIDI` | off | No adb/MTP over USB. USB does not work under Linux on this phone anyway; part 09 | `android-optin.config` |
| `CONFIG_BLK_DEV_DM=m` | `BLK_DEV_DM=y` (S-rec), `DM_VERITY=y`, `DM_SNAPSHOT=y` (base) | m | dm-verity/snapshot/crypt can only be modules. First-stage init cannot use dm before modules are loaded, so no AVB/verity, no dynamic partitions, no metadata encryption. Fine for plain card partitions (part 03); part 04 must disable verity in fstab | `android.config` sets them `=m` |
| `CONFIG_SYSVIPC=y` | off | y | None for Android userspace (bionic does not use SysV IPC). VTS would flag it | checker warning |
| `CONFIG_MODULE_FORCE_UNLOAD=y` | off | y | None functional | checker warning |
| `CONFIG_NFS_FS=y` | off | y | None functional | checker warning |
| `CONFIG_PANIC_TIMEOUT=10` | 5 (S-rec) | 10 | None | — |

## 4. Not applied on purpose (would change the Debian kernel, or not needed for M2)

| Option | AOSP | Why not applied |
|---|---|---|
| `STATIC_USERMODEHELPER=y` | S/C-base | Routes every kernel usermode-helper call (including `request_module`) through one fixed binary. Debian has none, so kernel module autoloading and other helpers would stop working under Debian (M1). Hardening only |
| `# CONFIG_FHANDLE is not set` | S/C-base | systemd needs `name_to_handle_at`; turning it off would break Debian |
| `# CONFIG_DEVMEM`, `# CONFIG_FW_CACHE` | S/C-base | Hardening/policy only; left at tree defaults (on) |
| `HARDENED_USERCOPY`, `BUG_ON_DATA_CORRUPTION` | S/C-base | Hardening only; the second can turn a recoverable bug into a panic (and a reset to BB10). Left off |
| `STRICT_KERNEL_RWX`, `STRICT_MODULE_RWX`, `STACKPROTECTOR_STRONG`, `VMAP_STACK`, `INIT_STACK_ALL_ZERO`, `SECCOMP_FILTER` | base / cond | Already on by default in this tree; unchanged |
| `# CONFIG_VT`, `# CONFIG_INPUT_MOUSE` | S-rec | Debian uses the VT console and the touchpad path; recommended only |
| `HID_SONY`, `SONY_FF`, `HID_PLAYSTATION`, `PLAYSTATION_FF`, `JOYSTICK_XPAD`, and the ~50 HID/tablet drivers in S-rec | base / rec | Game-controller and USB HID drivers. No USB, and Bluetooth HID (`BT_HIDP`) is not built; no use before M6 |
| `PPP`, `PPPOL2TP`, `PPTP`, `L2TP`, `PPP_*` | S-base only (dropped from C-base) | Legacy VPN types, dropped by AOSP itself in newer bases |
| `DEBUG_LIST` | S-base only | Debug-only, dropped by AOSP in newer bases |
| `FS_VERITY_BUILTIN_SIGNATURES` | S-base only | Dropped in newer bases; `FS_VERITY=y` is set |
| `F2FS_FS`, `OVERLAY_FS`, `MSDOS_FS`, `ZRAM` | S-rec / common | Card layout is ext4 (part 03); no overlays; zram optional. Part 04 can ask for them |
| `ENERGY_MODEL`, `SCHEDSTATS` | S-rec | Scheduler extras; not needed to boot |
| `FUNCTION_TRACER` | (implied by S-rec `FTRACE`) | `FTRACE=y` with only the event tracers; the function tracer would change kernel text for Debian |
| `HID_*`, `USB_*`, `TABLET_*` host drivers, `USB_RTL8152`, `USB_USBNET` | S-rec | Need USB |
| `CRYPTO_AES_ARM_CE` | S-rec arm | Krait has no ARMv8 CE |
| `SND_*` drivers | — | Only the ALSA core (`SND`, `SOUND`) is enabled, as base requires; audio is part 09 |

## 5. Toolchain options

`CC_IS_CLANG`, `LD_IS_LLD`, `AS_IS_LLVM` (C-base) are facts about the compiler, not settable
options. They hold when the kernel is built with `LLVM=1`, which is how the Passport release
kernel is built (`README.passport.md` in the kernel repo). The checker requires them, so a
GCC-built config fails the check on purpose.
