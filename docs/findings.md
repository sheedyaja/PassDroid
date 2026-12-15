# Findings from the upstream repos

Facts every part relies on. Read from the sources on 2026-12-10; none was checked on a phone by
this project.

## Upstream commits

| Clone | Commit |
|---|---|
| `upstream/bb2droid` (github.com/meowingwhitey/bb2droid) | c9880b87d12b30ebd355d13002b9189dcc1b62b9 |
| `upstream/Blackberry-10-Linux-Passport` (gitlab.com/blackberry-10-linux) | 015cc4b487de1c87f841469780997000908d9fda |
| Kernel repo `Blackberry-10-Linux-Passport-Kernel`, branch `main` | not cloned at the start; part 01 clones it. `upstream/passport_defconfig.snapshot` is its `arch/arm/configs/passport_defconfig` as fetched on 2026-12-10 |

## The Passport hand-off (Passport Linux)

- Requires BB10 10.3.3.3216 rooted with AutoRoot v4. `qload` has procnto addresses for that build
  hard-coded (`launcher/loader/qload.c`: kernel-call table, slot 105).
- `qload` stages zImage, initrd and dtb in contiguous RAM, parks CPUs 1-3 on a spin table in one
  page, masks interrupts, quiets the watchdog and GIC, turns the MMU off, copies the blobs to
  their final addresses and enters the zImage.
- Final addresses (`launcher/loader/qload_layout.h`): kernel `0x05000000`, initrd `0x12000000`,
  dtb at the first 1 MiB boundary after the initrd. Initrd plus dtb must end below `0x2C000000`
  (about 415 MB of initrd).
- The kernel gets a device tree, not ATAGs. `linux,initrd-end` in the dtb must match the exact
  initrd file; `launcher/dts/mk-dtb.sh` rewrites it.
- Boot arguments today: `maxcpus=4 rdinit=/init loglevel=7 pd_ignore_unused cpuidle.off=1
  kx.wifi=1 kx.spin=… kx.tzwd=240 kx.tzc=… kx.tzp=…`. `kx.tzc` and `kx.tzp` are placeholders that
  `tzpatch` fills on the phone before each launch; their length must not change.
- RAM given to Linux is listed in the dts `memory@0` node; RAM starts at `0x01800000`.
- `launcher/bb10-scripts/linux-go.sh` is the launch sequence on BB10: heat gate at 40 °C, checksum
  check of staged files, loader dry run, `tzpatch`, stop BB10's USB controller, go.

## Rooting and firmware version

AutoRoot v4 (bb10.root.sx/blog/autoroot-v4, read 2026-12-10) does not root the installed OS in
place. `bb10mt batch -i <autoloader>.exe -s patch.txt -o <dir>` patches a stock autoloader (it
runs on Windows, Linux and macOS) and produces `_os.exe` and `_radio.exe`, Windows programs that
flash the phone over USB: `_os.exe` first (it ends with an error the page calls normal), then
`_radio.exe`. The phone ends on the autoloader's build. Upstream used the Passport 10.3.3.3216
autoloader, had been on build 2205 before, and reports that build 2163 was ruled out for this
root. The kit ships default SSH keys that must be replaced before patching
(`upstream/Blackberry-10-Linux-Passport/launcher/README.md`).

## Recovery from a hang

Upstream turns the deadman and maxrun off in normal boots and relies on a 30-second power-button
hold for a silent hang (`launcher/docs/using.md`, "When it does not come up"). `kx.test=1` keeps
the deadman at 600 s and sets maxrun to 2400 s. A kernel that stops entirely is reset by the
watchdogs; a hang with a live kernel is not.

## Watchdogs

- TrustZone watchdog: BB10's `bide-msm8x60` kicks it every 8 minutes; unkicked, the phone resets
  2 to 10 minutes after the hand-off. The kernel's `passport-handoff` driver kicks it using the
  counter and key from the boot arguments.
- PMIC watchdog: petted by the same driver. Stopping the pets is how Linux returns to BB10:
  reboot and power-off end with the driver unbound, and BB10 is back about 100 seconds later.
- Driver parameters under `/sys/module/passport_handoff/parameters`: `deadman` (default 600 s),
  `maxrun` (default 0), `alive`. Normal boots set `deadman` and `maxrun` to 0.

## The upstream initrd's duties (`launcher/initrd/init`)

In order: install busybox; mount proc, sys, dev; set `/proc/sys/kernel/modprobe`; set the watchdog
parameters; `modprobe bb10_spf2` (thermal policy, first); wait until uptime is 15 s;
`modprobe sdhci-msm`; sleep 5; `modprobe brcmfmac`; optional ADC and battery thermal modules;
`hci_uart` for Bluetooth; mount the card root; wait up to 30 s for `wlan0` (the Wi-Fi firmware is
only in the initrd); `switch_root`. Any failure calls `/sbin/mb-end`, which returns to BB10.
The SD card is found by card type `SD` in sysfs, never the eMMC.

Three out-of-tree modules: `bb10_spf2` (thermal), `kpwr-poll` (power key), `passport-usbin`
(charger present).

## Kernel

- Linux 7.3.8 plus 21 commits. Config `passport_defconfig`.
- The snapshot config has none of: Android binder, SELinux, audit, BPF syscall, PSI, USB gadget,
  sound. It has cgroups, namespaces, netfilter basics, ext4 with security labels, FUSE, pstore
  RAM console, DRM MSM with the Passport panel, uinput, TUN, loop, modules.
- Drivers the hardware needs are partly modules loaded by the initrd (`sdhci-msm`, `brcmfmac`,
  `hci_uart`, the three out-of-tree modules).
- A PMIC write gate refuses writes outside an allow-list. Linux does not control charging.

## State under Debian (upstream's own status)

Works: display, backlight, GPU (freedreno), touch, physical keyboard, Wi-Fi, battery indicator,
return to BB10. Partly: boot (some boots hang), keyboard touchpad, Bluetooth, video.
Not working: USB, suspend, screen blank and wake. Not tested: audio, modem, GPS, cameras, sensors,
keyboard backlight. The eMMC is left off.

## bb2droid (Classic), as a reference

- LineageOS 19.1, 32-bit, built in Docker from the LineageOS-UL manifest (chosen there because a
  3.4 kernel has no eBPF; that reason does not apply to a 7.x kernel).
- Card layout: MBR with a fixed disk signature; partition 1 FAT32 256 MiB (BB10 must see it),
  2 ext4 3 GiB system, 3 ext4 256 MiB vendor, 4 ext4 data.
- Useful templates: `android/build/` (Docker environment), `android/manifests/`,
  `android/ramdisk/mk-q20-ramdisk.py`, `installer/sdcard/`, `devices/classic/android/device/`
  (init scripts, key layouts, key-mapping app, overlays), `devices/_template/`,
  `docs/porting.md`.
- Not applicable: `kernel/msm8960`, kgsl and Adreno blob graphics, ATAG boot parameters, every
  address under `devices/classic/bb10`.
