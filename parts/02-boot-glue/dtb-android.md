# The Android dtb

`mk-dtb-android.sh` builds `android.dtb` with upstream's `launcher/dts/mk-dtb.sh` **unchanged**: it copies
upstream's `launcher/dts` and `launcher/loader/qload_layout.h` to a temporary tree (upstream stays read-only),
appends one node to the copied board file, and passes the Android arguments through mk-dtb.sh's own
`BOOTARGS_EXTRA`.

```sh
UPSTREAM=.../upstream/Blackberry-10-Linux-Passport KSRC=/path/to/linux DTC=/path/to/dtc \
  sh mk-dtb-android.sh initrd.xz android.dtb          # INITRD = the output of mk-android-initrd.sh
sh mk-dtb-android.sh --print-args                     # show what is added, build nothing
BOOTARGS_EXTRA='kx.test=1 androidboot.passport.boot_budget=0' ... sh mk-dtb-android.sh ...   # development boot
```

Needs a Linux host like upstream (`stat -c`, `cpp`, the kernel tree in `KSRC`). Not run in this session: no
kernel tree. `test.sh` checks the arguments against upstream's template and compiles the alias node with dtc
against a stand-in board file.

## Arguments added (front of `bootargs`)

| Argument | Read by | Why |
|---|---|---|
| `androidboot.hardware=passport` | `fs_mgr_get_boot_config("hardware")` → `GetFstabPath` (first stage finds `/fstab.passport`); `ro.boot.hardware` → `ro.hardware` (second stage imports `init.passport.rc`) | part 03 request 2 |
| `androidboot.selinux=permissive` | `selinux.cpp` `IsEnforcing` (only when the build allows permissive: userdebug/eng) | bring-up; drop it for a user build |
| `androidboot.init_fatal_panic=true` | `reboot_utils.cpp` `SetFatalRebootTarget` / `InitFatalReboot` | a fatal init error panics the kernel instead of calling `reboot(RESTART2, "bootloader")`; with `panic=0` the pets stop and the PMIC watchdog returns the phone to BB10 (DESIGN.md question 4) |
| `androidboot.passport.boot_budget=1200` | `passport-boot.sh alive-loop` (`ro.boot.passport.boot_budget`) | how long the boot may take before the pings stop; `0` = no budget (development only) |
| `firmware_class.path=/mnt/vendor/passport-fw` | the kernel's firmware loader | firmware requests after the ramdisk is gone (DESIGN.md question 3) |
| `printk.devkmsg=on` | the kernel | userspace lines to `/dev/kmsg` (wrapper, Android init, passport-boot.sh) are not rate-limited away; they are what pstore keeps |
| `panic=0` | the kernel | never auto-restart after a panic (that would be the PS_HOLD path); stay halted so the pets stop. 0 is the kernel default unless `CONFIG_PANIC_TIMEOUT` says otherwise; written out so a config change cannot alter it |

Upstream's own edits stay: `kx.user=1 kx.vadc=1` in front, `hw_protection=reboot` at the end, `cpuidle.off=1`
removed, the `/memreserve/` entries, `linux,initrd-end` from the initrd's size. `rdinit=/init` now starts the
wrapper. Resulting command line from upstream's template: 425 bytes (limit 1024, `COMMAND_LINE_SIZE` on ARM).

Refused by the script: `kx.tzc`, `kx.tzp`, `kx.spin` (filled by tzpatch / qload on the phone), and `"`, `&`, `\`
(they would break mk-dtb.sh's `sed` replacement). `/` is escaped for that sed.

## Node added

```dts
/ {
	aliases {
		mmc0 = &sdhc_2;   /* microSD, f98a4900: always mmcblk0 */
		mmc1 = &sdhc_3;   /* Wi-Fi SDIO (the address does not matter here) */
	};
};
```

Part 03 request 1. Mainline takes the MMC host index from the `mmc` alias, and the disk name from the host index
(part 03 DESIGN.md; to be confirmed in the 7.3.8 tree by part 01). The board file has no `aliases` today; the
script stops if one appears, so the two never merge silently. `&sdhc_1` (eMMC) stays `status = "disabled"`.

## The length-sensitive placeholders

`kx.tzc=0x00000000` and `kx.tzp=<64 zeros>` keep their spelling and length; only their offset in the string
moves, as it already does with upstream's own `kx.user=1 kx.vadc=1` prefix. tzpatch finds them by name and
fails with exit 4 on a spelling or count problem (PL `debugging.md`). `test.sh` checks that both tokens are
unchanged after all of mk-dtb.sh's edits are applied to the template line.

## dts patches (fixes tested live)

`mk-dtb-android.sh` applies `dts-patches/*.patch` in name order to its copy of upstream's `launcher/dts`
(`patch -p1` from the upstream root; upstream stays read-only). A patch that does not apply stops the build.

| Patch | What | Live test |
|---|---|---|
| `01-cpu-opp-pvs14.patch` | `opp-microvolt-speed1-pvs14-v1` on every CPU OPP (this phone's fused grade): 800 mV at 300 MHz up to 985 mV at 2188.8 MHz. Other grades keep the plain 985 mV | cool50/cool51.dtb, boots 30-31 (parts/16-heat) |
| `02-modem-protected-clocks.patch` | `&gcc { protected-clocks = <GCC_MSS_CFG_AHB_CLK>, <GCC_MSS_Q6_BIMC_AXI_CLK>; }` | cool51.dtb, boot 31 (parts/12-volte/FINDINGS.md) |
| `03-gpu-578mhz.patch` | GPU OPP 578 MHz (memory bandwidth vote only) | every Android dtb since 2026-12-11 |

`parts/16-heat/compare-dtb.py LIVE.dtb BUILT.dtb` checks a built dtb against a live one (INTEGRATION.md there).
