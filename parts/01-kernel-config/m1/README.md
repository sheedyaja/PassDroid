# M1: Debian on the Android-config kernel (prepared 2026-12-10)

Kernel: `android.config` + `android-ipv6.config` (user decision 2026-12-10: IPv6 on; USB gadget half
stays off) on `passport_defconfig`, commit e82b94ab, clang 19, `make LOCALVERSION=-m1` so the release is
`7.3.8-passport-m1-ge82b94abbad0` and never collides with the v0.2 kit's `7.3.8-passport-ge82b94abbad0`
(Debian on the card has modules under that name, built for the old config).
Checker: `check-android-config.py --ipv6` PASS (269 required, 304 defconfig options, only CONFIG_IPV6 differs);
self-test 30/30. Build: 0 warnings; 3 out-of-tree modules built with the same vermagic.

Files (on the user's Mac, ~/passport-root/m1; not committed):
| File | Size | SHA-256 |
|---|---|---|
| zImage-m1 | 8021480 | 200aae2725ff161335bd5a62c89c655b744dd11b4077f7211cf3462caa29a2b8 |
| initrd-m1.xz | 2198836 | a7c04a981c4423e1b1c71fb4fe9e08a4ee200976362d592334b51c8439eb247f |
| linux-m1.dtb | 56432 | 8619c164ffe5567de637c3a41ec584c2b394518ec81df362cf046e60fa4e2662 |

- initrd-m1.xz = the v0.2 kit's initrd with only `lib/modules` replaced (57 modules incl. the 3 Passport ones,
  depmod run); every other file name identical to the kit's.
- linux-m1.dtb = the v0.2 kit's linux.dtb with only `linux,initrd-end` changed (0x12000000 + 1 MiB firmware
  archive + 2198836 = 0x12318d34); `dtc` diff shows that single line.
- Decompressed kernel ends at phys ~0x01d6e984, below KERNEL_FINAL 0x05000000 and BB10's reservations.

On the phone (BB10, root, files copied to /var/tmp/m1): `sh m1-install.sh` backs up zImage, initrd.xz,
linux.dtb, sums.txt to /var/rootdata/linux/backup-v0.2 once, keeps the phone's own 1 MiB firmware archive
(it never leaves the phone), appends the new initrd, rewrites sums.txt. `sh m1-restore.sh` undoes it.
Both tested on the Mac against a fake folder (swap, rerun, restore). Not run on the phone yet.

Expected on the first boot: Debian has no /lib/modules/7.3.8-passport-m1-*, so modules Debian itself loads
after switch_root (beyond what the initrd loads) are missing until they are installed into Debian.

## First M1 boot, 2026-12-10
- Swapped in over USB; checksums matched; backup in /var/rootdata/linux/backup-v0.2.
- Launch log normal (loader ready, watchdog handover ready, "Starting Linux"). Debian came up.
- Debian showed NetworkManager's Wi-Fi password prompt (so brcmfmac found networks), then the whole UI froze:
  no typing into the prompt, no swipe home. User pulled the battery; no self-reset was observed, so it is not
  known whether the kernel or only the desktop/input stopped. No log reached the FAT partition (upstream initrd
  writes none there) and BB10 cannot read Debian's ext4, so the cause is unknown.
- `uname -r` was not captured, so it is not proven that the -m1 kernel was the one running (very likely: the
  staged files and sums were the m1 ones).
- Restored v0.2 files from the backup (sums match the originals). Note: BB10 clears /var/tmp at boot, so the
  staged scripts there were gone; restore was done by copying from backup-v0.2 directly.
- Suspects (unverified): Debian has no /lib/modules/7.3.8-passport-m1-*; SELinux/audit/cgroup controllers now
  built in; IPv6 now on (NetworkManager). Next: get logs (persistent journal in Debian, read under v0.2).

## Cause of the "freeze" (found 2026-12-10, from Debian's persistent journal, read under v0.2 over Wi-Fi SSH)
Boot -1 ran `7.3.8-passport-m1-ge82b94abbad0`. Debian's `passport-late-input.service` loads the keyboard
(`qcom-spmi-keypad`) 30 s and the touch driver (`rmi_i2c`) 40 s after start; both failed with
"Module ... not found in directory /lib/modules/7.3.8-passport-m1-...". No input = looked frozen. The kernel
kept running (journal continues). The spmi-pmic-arb "unowned apid" / "unexpected IRQ trap" warnings also appear
509 times in a normal v0.2 boot: noise, not the cause.
Fix applied: `modules-m1.tar.gz` (SHA-256 263b2912…, the -m1 modules_install tree + the 3 Passport modules in
extra/) unpacked to Debian's /lib/modules next to the v0.2 tree, `depmod 7.3.8-passport-m1-ge82b94abbad0`
(57 modules). The v0.2 module tree is untouched. Debian keeps journals in /var/log/journal (persistent).
Debian access: `ssh -F ~/passport-root/ssh_config passport-debian` (Wi-Fi, key auth, user passport).

## Second M1 boot, 2026-12-10: M1 reached
Checked over Wi-Fi SSH (Debian took a new DHCP address, <lan-ip>; ssh_config uses HostKeyAlias):
- `uname -r` = 7.3.8-passport-m1-ge82b94abbad0; IPv6 on (wlan0 has a link-local address; the home router
  hands out no global IPv6, so no IPv6 internet; IPv4 internet works).
- Wi-Fi connected (brcmfmac); keypad, rmi_i2c/rmi_core, bb10_spf2 loaded; passport-late-input and touchpadd active.
- cgroup v2 controllers: cpuset cpu memory pids. No failed systemd units.
- Error-level log lines identical to the v0.2 boot (Bluetooth RFCOMM, brcmfmac country setting, arp table).
The v0.2 files stay in /var/rootdata/linux/backup-v0.2 on the phone; restore = copy them back (see above).
- User confirmed on the phone: typing and swiping work on the -m1 kernel (2026-12-10).

## m2 kernel (2026-12-11)
`7.3.8-passport-m2-ge82b94abbad0`: BPF_JIT_ALWAYS_ON off (arm32 JIT has no atomics; bpfloader failure reboots), and
CPUSETS_V1, MEMCG_V1, BLK_CGROUP on (Android 12 mounts these as cgroup v1). In volume passport-kbuild: build-m2,
modroot-m2; on the Mac ~/passport-root/m2. Not booted yet. vendor.img still holds the m1 modules (MODVERSIONS): its
late modules (keypad, touch, gauge, charger) may refuse to load until vendor.img is refreshed.
