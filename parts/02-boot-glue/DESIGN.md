# Part 02: boot glue — design

Date: 2026-12-10. Nothing here has run on a phone. "Host-tested" means `test.sh` on macOS with fake commands
and a fake `/sys`; it says nothing about the phone.

## Sources

| Short name | What | How it was read |
|---|---|---|
| PL | `upstream/Blackberry-10-Linux-Passport` at 015cc4b4: `launcher/initrd/{init,mb-end,mk-initrd.sh,install-card,install-card-test.sh}`, `launcher/dts/{mk-dtb.sh,qcom-msm8974pro-blackberry-passport.dts,handoff-node.dtsi,passport-battery.dtsi}`, `launcher/docs/{how-it-works,debugging,using,install,status}.md`, `launcher/bb10-scripts/linux-go.sh`, `image/files/usr/lib/systemd/system-shutdown/50-passport-mb-end` | read in full |
| HO | `drivers/soc/qcom/passport-handoff.c` of `Blackberry-10-Linux-Passport-Kernel`, branch `main`, fetched raw from gitlab.com on 2026-12-10 (part 01's clone was not there yet; **commit not recorded**, re-check against part 01's pinned commit) | read in full |
| AOSP | `platform/system/core`, branch `android12L-release`, fetched from android.googlesource.com on 2026-12-10: `init/{first_stage_init,first_stage_main,first_stage_mount,switch_root,devices,block_dev_initializer,init,service,builtins,reboot,reboot_utils,util,property_service,selinux}.cpp`, `fs_mgr/{fs_mgr_fstab,fs_mgr_boot_config}.cpp`, `toolbox/modprobe.cpp` | the functions named below were read |
| B2D | `upstream/bb2droid` at c9880b87: `android/ramdisk/mk-q20-ramdisk.py`, `devices/classic/android/device/rootdir/etc/{init.classic.rc,fstab.classic,fstab.classic.ram}` | reference only |
| P03 | `parts/03-card-layout/{REPORT,DESIGN}.md`, `fstab.passport` (finished during this session) | its requests are taken in |
| MEM | **From memory, not checked against source in this session**: Linux kernel behaviour of `orderly_reboot`/`hw_protection`, `panic()`, `msm-poweroff`, SysRq `u`, `firmware_class.path`, `COMMAND_LINE_SIZE` | marked "(MEM)" where used |

## Hard constraint: dead power and volume buttons (user, 2026-12-10)

This phone's power button and volume buttons do not work. Upstream's only recovery from a silent hang is "hold
the power button for 30 seconds" (PL `docs/debugging.md` "Reading a failed launch" item 11, `docs/using.md`
"When it does not come up"), and upstream turns the hand-off driver's deadman and maxrun off in normal boots
for that reason (PL `initrd/init` line 69, `docs/debugging.md` "Test-boot mode"). On this phone that recovery
does not exist. Consequences, all in this part:

1. **The deadman stays armed in every boot.** `init-wrapper` writes `deadman=180`, never 0. This is the written
   reason AGENTS.md rule 3 asks for: the upstream duty "set the watchdog parameters" is kept, the normal-boot
   value changes from 0 to 180 s.
2. **Someone always writes `alive`**: the wrapper while it runs (each loop turn, after each modprobe, last just
   before the exec), then the Android service `passport-alive` (`passport-boot.sh alive-loop`, started at
   `early-init`).
3. **Nothing waits for a key.** No "press power to continue" anywhere. Note for parts 06 and 07: screen wake and
   power-off need another trigger (a keyboard key for wake, a menu or `adb` for power-off); `kpwr-poll` is no use
   on this phone.
4. A **power-off must never leave the phone off**: with no power key it could not be switched on again (charger
   insertion may power it on, unverified). So Android's own power-off syscall is never reached (question 4).

### Driver semantics the intervals are based on (HO)

- `alive` (write-only, 0200): any write sets `ph_alive = jiffies` (`ph_alive_set`).
- `deadman` (0644, default 600): checked once a second by the pet work and by the `ph_watch` kthread
  (`ph_dead`): when `jiffies > ph_alive + deadman*HZ` the pets stop, **latched** (`static bool dead`: a later
  alive write cannot restart them), and the PMIC watchdog returns the phone to BB10 "about 100 s later". `0` = off.
  The clock starts at probe (`ph_probe` writes `ph_alive`).
- `maxrun` (0644, default 0): seconds since probe, same latch. `0` = no limit.
- The driver has **no `.shutdown` callback and no reboot notifier**; nothing in it reacts to `reboot()`.
- A wedged kernel stops the pets by itself (the pet work and the watcher are both kernel threads/work items).

### Intervals

| Setting | Value | Reasoning |
|---|---|---|
| `deadman`, every boot | 180 s (`kx.deadman=N` overrides, 60..3600, development only; out-of-range values, `0` included, are ignored) | The longest gap the wrapper leaves is one `modprobe`; the longest gap overall is from the wrapper's last ping to `passport-alive`'s first: first stage (module scan, first-stage mount of two ext4 partitions on the card), SELinux setup, second stage up to `early-init`. Unmeasured; should be seconds. 180 s is a wide margin and still means a hung boot is back in BB10 in about 5 minutes |
| ping period (Android) | 15 s | 12 missed pings before the deadman fires: a long I/O stall on the card does not reset the phone |
| boot budget | 1200 s of uptime (`androidboot.passport.boot_budget`, `0` = none, development only) | Until `sys.boot_completed=1` the pings continue only within the budget, so a boot that loops (zygote, system_server) without ever completing still returns to BB10 by itself. bb2droid measured a first boot where the system_server fork alone took 343 s on one core (B2D `init.classic.rc`); the Passport has four cores, but the first boot also runs dex2oat from a microSD card. 1200 s is a guess to be measured at M2 |
| `maxrun` | 0 in normal boots; 2400 s with `kx.test=1` (as upstream) | With pings tied to init's health and a boot budget, every hang that stops progress is covered. A hard run-time cap would end normal long use of Android. The case maxrun still covers is "init and the pinger alive but the system useless after boot completed" (e.g. system_server wedged but not killed by its own watchdog): for unattended development boots, `kx.test=1` keeps upstream's 40 minutes |

What each ping proves: the pinger is scheduled, and `setprop vendor.passport.alive` went through init's property
service (`setprop` waits for init's reply), so a wedged init stops the pings too. It does not prove that
system_server or the UI work after boot completed; Android's own system_server watchdog and init's
critical-service rule cover those (see question 4).

## 1. Who is PID 1

The wrapper (`init-wrapper`, busybox sh) is `/init` and PID 1. It does upstream's hardware duties in upstream's
order, then `exec`s Android's first-stage init, which `mk-android-initrd.sh` keeps as `/android-init`. `exec`
keeps PID 1.

What 12L's first-stage init needs, from AOSP `first_stage_init.cpp` `FirstStageMain`:

- It mounts **its own** tmpfs on `/dev`, devpts, `proc` (hidepid=2), `sysfs`, `selinuxfs` on
  `/sys/fs/selinux`, tmpfs on `/mnt`, `/debug_ramdisk`, `/second_stage_resources`, and makes `/dev/kmsg`,
  `/dev/null` and friends with mknod. Every one of these is a `CHECKCALL`: any failure is `LOG(FATAL)`.
  Consequences: the ramdisk needs those directories (`cpio-merge.py` checks them); **`selinuxfs` must mount, so
  the kernel needs SELinux** (request to part 01); nothing the wrapper creates in `/dev` survives (P03 request 4).
- It calls `clearenv()` and resets stdio to `/dev/null`: nothing the wrapper leaves in the environment matters.
- `LoadKernelModules` loads what `/lib/modules/<major.minor*>/modules.load` lists. The initrd has no
  `modules.load` (the builder refuses one), so first stage loads nothing and the wrapper's order stands.
- `DoFirstStageMount` reads the fstab (below), mounts `/system` and `/vendor`, and for system-as-root calls
  `SwitchRoot("/system")` (`first_stage_mount.cpp` `TrySwitchSystemAsRoot`). `switch_root.cpp` `SwitchRoot`
  moves **every mount** listed in `/proc/mounts` (except `/`) under the new root, `mkdir`ing the target first, and
  `PLOG(FATAL)`s if the move fails. On a read-only ext4 `/system` a leftover `/tmp` or `/fat` mount would be
  fatal. **So the wrapper unmounts everything it mounted before the exec**: the FAT and pstore mounts, `/tmp`
  (failure ends the boot via mb-end), then `/dev`, `/proc`, `/sys` (plain, then lazy).
- `FreeRamdisk` then deletes every file of the old root (the initrd): busybox, `mb-end`, the modules and the
  firmware in the initrd are gone once Android runs. Everything Android needs later lives on `/vendor` or in a
  tmpfs Android fills (questions 2, 3, 4).
- It then execs `/system/bin/init selinux_setup` from the system partition.

Nothing in first stage checks how it was started beyond the above; being exec'ed by a shell that has undone its
mounts looks the same as being started by the kernel. (Not run: no Android ramdisk was built in this session.)

**fstab and `androidboot.*`.** `ReadFirstStageFstab` tries the device-tree fstab
(`/proc/device-tree/firmware/android/fstab`, only with `compatible = "android,fstab"`), else `ReadDefaultFstab` →
`GetFstabPath`, which tries `fstab.<fstab_suffix|hardware|hardware.platform>` in `/odm/etc`, `/vendor/etc`,
`/system/etc`, `/first_stage_ramdisk/system/etc`, `/`, `/first_stage_ramdisk/` (`fs_mgr_fstab.cpp`). The values
come from `fs_mgr_get_boot_config` (`fs_mgr_boot_config.cpp`): device tree `/firmware/android/<key>` (only if
`compatible = "android,firmware"`), then the `ro.boot.<key>` property, then `/proc/bootconfig`, then the kernel
command line `androidboot.<key>=`. Second stage imports the same three sources into `ro.boot.*`
(`property_service.cpp` `ProcessKernelDt`, `ProcessKernelCmdline`, `ProcessBootconfig`). We use the **kernel
command line** only: the dtb's `bootargs` is already the one place the boot pipeline edits, and bootconfig would
need `CONFIG_BOOT_CONFIG` and a trailer appended to the initrd. With `androidboot.hardware=passport` first stage
finds part 03's `/fstab.passport` in the ramdisk.

**Device names.** Part 03's fstab says `/dev/block/mmcblk0pN`. First stage matches the basename of each
first-stage entry against block uevent names (P03, `first_stage_mount.cpp`, `block_dev_initializer.cpp`);
`devices.cpp` `GetBlockDeviceSymlinks` makes `by-name` links only from `PARTNAME`, which an MBR does not have, and
no `by-num` links. So the dtb gets `aliases { mmc0 = &sdhc_2; mmc1 = &sdhc_3; }` (`mk-dtb-android.sh`, P03
request 1) and the wrapper refuses to hand over unless `/sys/block/mmcblk0` is type `SD`, resolves under
`/f98a4900.mmc/` and not `f9824900`, and has `p2`, `p3`, `p5` (P03 request 3). First stage would otherwise wait
about 10 s and die with `LOG(FATAL)`, leaving no reason anywhere readable.

## 2. Kernel modules

The wrapper loads them from the initrd as upstream does, in upstream's order: `bb10_spf2` first, the 15 s wait,
`sdhci-msm`, 5 s, `brcmfmac`, then `qcom-spmi-vadc` (with `kx.vadc=1`), `thermal-generic-adc`, `hci_uart` and
`rfcomm`. After the hand-over these files are deleted (`FreeRamdisk`), and `/proc/sys/kernel/modprobe` still
names `/bin/modprobe`, which no longer exists.

Must also be reachable later, from `/vendor/lib/modules` (part 04 installs them with a `modules.dep` that
Android's libmodprobe reads):

| Module | Why later |
|---|---|
| `brcmfmac`, `brcmfmac-wcc`, `brcmutil`, `cfg80211` deps | the kernel's `request_module` (brcmfmac asks for `brcmfmac-wcc` at probe: PL init comment) if the SDIO card probes or re-probes after the hand-over; a Wi-Fi HAL that unloads/reloads the driver (part 07 should avoid that) |
| `hci_uart`, `btbcm`, `rfcomm`, `bnep` | Bluetooth service start and restart (part 07) |
| `kpwr-poll`, `passport-usbin` | loaded by Debian from its root (`/etc/modules-load.d`), not by the initrd: under Android, part 06/07 load them from vendor (`kpwr-poll` is useless on this phone, see above) |
| `qcom-spmi-vadc`, `thermal-generic-adc` | only if the wrapper's load failed; keeps a retry possible |
| `bb10_spf2` | **stays in the initrd** and is loaded first, before anything else; a vendor copy is only for diagnosis |
| anything ueventd autoloads by modalias | Android 12 ueventd can load by modalias from its module dirs (MEM; check `ueventd.cpp` in part 04) |

`init.passport.boot.rc` sets `/proc/sys/kernel/modprobe` to `/vendor/bin/passport-modprobe`, which runs
`/system/bin/modprobe -d /vendor/lib/modules "$@"`: Android's modprobe requires `-d` and accepts `-q`
(AOSP `toolbox/modprobe.cpp`). Not run.

## 3. Wi-Fi firmware

Today the three files from the user's own BB10 (`brcm/brcmfmac4339-sdio.bin`, `.txt`, `BCM4335C0.hcd`) live only
in the initrd: built in by `mk-initrd.sh`, or, for release kits (`PHONE_FW=1`), added on the phone as a second
archive in front of the initrd (PL `mk-initrd.sh`, `fwcpio`). `mk-android-initrd.sh` keeps both ways.

- **During the wrapper**: unchanged. The wrapper holds the hand-over until `wlan0` exists (up to 30 s), so the
  normal first firmware load comes from the initrd's `/lib/firmware`, exactly as under Debian. M2 needs nothing
  more.
- **After the hand-over** the initrd copy is gone. Requests that come later: a brcmfmac re-probe or chip
  recovery, every Bluetooth power-up (hci_bcm loads the patch at setup), and the **Adreno microcode, which msm
  loads at the first GPU open** — always after the hand-over (by SurfaceFlinger/Mesa, part 05).
- Design: kernel argument `firmware_class.path=/mnt/vendor/passport-fw`. The kernel's direct loader tries that
  path first and then its built-in `/lib/firmware` paths (MEM), so the wrapper phase still finds the initrd's
  files and Android finds the tmpfs. At `post-fs` (before any HAL or SurfaceFlinger) `passport-boot.sh fw-import`
  fills the tmpfs from `/vendor/firmware` (redistributable: `qcom/a330_*.fw` from linux-firmware,
  `regulatory.db*`; part 04 ships them) and from the card's FAT partition, folder `passport-firmware/`, for the
  three phone files (no image may carry them, AGENTS.md rule 5). The tmpfs is then remounted read-only.
  Part 08's BB10-side installer has to put the three files there (BB10 sees the FAT partition).
- A tmpfs filled by the wrapper cannot survive: first stage's `SwitchRoot` would try to move it and the ramdisk
  is freed. That is why the copy is made from Android, not from the initrd.

## 4. Back to BB10

Every way out ends in the hand-off driver's own exit (deadman latch + unbind, then the PMIC watchdog), as
upstream insists ("the only safe way back to BB10 is the hand-off driver's own exit", PL `50-passport-mb-end`).
The kernel's own `reboot()`/power-off path is avoided wherever we can intercept it: with `POWER_RESET_MSM=y`
(snapshot defconfig) it drops PS_HOLD (MEM). The same PS_HOLD drop is what `qload --fail-reset` uses to get
back into BB10 (PL `debugging.md`), which suggests a restart lands in BB10 too, but no Linux run has shown it, and
a **power-off** that really powered off would strand a phone with a dead power key.

| Event | Path | Ends in |
|---|---|---|
| Failure in the wrapper (no card, wrong card, missing partition, sdhci-msm/brcmfmac fails, `/tmp` busy, no `/android-init`) | `die` → reason to kmsg and to `ANDROID-BOOT-LOG.txt` on FAT → `/sbin/mb-end` (upstream's, unchanged, in the initrd) → wait | PMIC reset (host-tested: mb-end called) |
| Signal to PID 1 while the wrapper runs (busybox `reboot`, the kernel's `hw_protection`) | upstream's `trap` → mb-end | same |
| Wrapper hangs (e.g. a modprobe that never returns) | no more pings → deadman (180 s) | same (host-tested: deadman stays armed, pings stop) |
| Android reboot or power-off (`sys.powerctl`, any reason, Android's thermal shutdown included) | `init.passport.boot.rc` `on shutdown` → `exec mb-end-android`. AOSP `reboot.cpp` `HandlePowerctlMessage` queues the `shutdown` trigger, then the built-in `shutdown_done` that calls `DoReboot`; init runs no further command while an exec service runs (`init.cpp` main loop, `Service::is_exec_service_running`), so `DoReboot` and the syscall are never reached. mb-end-android: log, sync, SysRq `u` (emergency remount read-only of every file system, MEM), sync, `deadman=1`, unbind, hold 120 s | PMIC reset. Because init never unmounts, the read-only remount is what keeps ext4 clean (host-tested: the writes happen; the kernel effect is not) |
| Boot never completes (zygote/system_server loop, headless) | pings stop at the boot budget → deadman | same (host-tested) |
| init wedged | `setprop` fails → no ping → deadman | same (host-tested with a failing fake setprop) |
| init `LOG(FATAL)` (first stage cannot mount, critical service crashed 4 times before boot completed: `service.cpp`) | `InitAborter` → `InitFatalReboot` (`util.cpp`, `reboot_utils.cpp`). With `androidboot.init_fatal_panic=true` it writes `c` to `/proc/sysrq-trigger` → kernel panic; if that fails, `_exit` → PID 1 dies → kernel panic. With `panic=0` the kernel stays in `panic()` with interrupts off and the other CPUs stopped (MEM) → no pets | PMIC reset. Without the flag init would call `reboot(RESTART2, "bootloader")`: the PS_HOLD path we avoid |
| init itself dies | kernel panics ("Attempted to kill init") → as above | same |
| Kernel panic or wedge | pets stop (pet work and watcher cannot run) | same; pstore keeps the panic log |
| Kernel critical thermal trip (`hw_protection=reboot`, PL mk-dtb.sh) | the kernel runs `/sbin/reboot` as a usermode helper; if it cannot, it calls `kernel_restart` itself (MEM). Android's system root has no `/sbin`: **part 04 provides `/sbin/reboot` and `/sbin/poweroff` that run `mb-end-android "kernel hw_protection"`** (e.g. a root-directory symlink `/sbin` → a vendor folder; mechanism for part 04 to choose). Until then the fallback is the PS_HOLD restart. The kernel also arms a forced emergency restart after a delay (MEM), which can race mb-end | mb-end, or PS_HOLD (unproven) |
| `mb-end-android` returns (no reset within 120 s) | init goes on into `DoReboot` → syscall → PS_HOLD | unproven, logged |

A cleaner long-term option (not proposed for now, because AGENTS.md wants no driver change unless proven
needed): a reboot notifier / sys-off handler in `passport-handoff` that latches `dead` and waits, so that every
syscall path ends in the driver's exit and Android's `DoReboot` could unmount normally first. If M2 shows the
SysRq-`u` path leaves file systems dirty, that is the proof that would justify it.

`passport-alive` stops pinging as soon as `sys.powerctl` is set, so the `deadman=1` latch cannot be undone by a
late ping (it could not anyway: the driver latches).

## 5. Logs without USB

Three layers, all readable from BB10 afterwards on the card's FAT partition (BB10 mounts it):

1. **pstore** (PL dts: `ramoops@13fc000`, 16 KiB, console 8 KiB, oops record 4 KiB, pmsg 4 KiB; "the only RAM
   known to survive the reset back into BB10"). The kernel console (every `init:` line of the wrapper, Android
   init's kmsg lines) and a panic record survive the reset. `printk.devkmsg=on` keeps userspace kmsg lines from
   being rate-limited away. Android's logd can also write `/dev/pmsg0` (4 KiB only). At the **next** Linux boot
   the wrapper mounts pstore and copies it to `android-logs/boot-N/pstore-of-previous-boot/` on FAT, before
   Android starts (host-tested with a fake pstore file). 8 KiB of console is small: the wrapper's and init's
   lines fit, a full Android boot log does not.
2. **The card's FAT partition, live**: the wrapper appends a line per boot and every failure reason to
   `ANDROID-BOOT-LOG.txt`, keeps the last five `android-logs/boot-N/` folders, and writes its own `init:` lines
   to `boot-N/initrd.txt` just before the hand-over. Android mounts FAT at `post-fs`
   (`/mnt/vendor/passport-fat`, root:system 0770) and `passport-boot.sh mark` appends milestones (`post-fs`,
   `post-fs-data`, `boot_completed`, "boot budget exceeded") to `boot-N/android.txt`, synced each time.
   `mb-end-android` appends the shutdown reason to `ANDROID-BOOT-LOG.txt` before it remounts read-only.
3. Once Wi-Fi works, `adb` over TCP (part 04).

Risk: a PMIC reset with FAT mounted read-write can leave the FAT dirty; the read-only remount in
`mb-end-android` covers the clean path, the deadman paths are not covered. Writes are small and synced.

## 6. Boot arguments

`mk-dtb-android.sh` copies upstream's `launcher/dts` and `loader/qload_layout.h` to a temporary tree, appends the
`/aliases` node to the copied board file, and runs **upstream's `mk-dtb.sh` unchanged** with `BOOTARGS_EXTRA`
set. mk-dtb.sh puts `BOOTARGS_EXTRA` at the front of `bootargs`; the length-sensitive `kx.tzc=` / `kx.tzp=`
placeholders keep their text and length, and tzpatch finds them by name (PL `debugging.md`: tzpatch exit 4 is
about their spelling and count). The script refuses arguments that set `kx.tzc`, `kx.tzp` or `kx.spin`, and
characters that would break mk-dtb.sh's sed. Detail per argument: `dtb-android.md`.

Added: `androidboot.hardware=passport androidboot.selinux=permissive androidboot.init_fatal_panic=true
androidboot.passport.boot_budget=1200 firmware_class.path=/mnt/vendor/passport-fw printk.devkmsg=on panic=0`.
Kept from upstream: `rdinit=/init` (now the wrapper), `kx.vadc=1`, `hw_protection=reboot`, the watchdog
placeholders. Development additions through `BOOTARGS_EXTRA`: `kx.test=1`, `kx.deadman=N`,
`androidboot.passport.boot_budget=0`. The resulting command line, computed from upstream's template, is checked
to stay under 1024 bytes (`COMMAND_LINE_SIZE` on ARM, MEM).

## Conflicts with part 03 / what was not followed

- None of P03's requests conflict with the AOSP source read here. The wrapper does the checks of P03 request 3,
  the dtb gets the aliases of request 1 and the argument of request 2.
- P03 request 3 says to write the reason to `INSTALL-LOG.txt`; the wrapper writes it to `ANDROID-BOOT-LOG.txt`
  on the same partition (`INSTALL-LOG.txt` stays the installer's file, as upstream uses it).
- P03 request 5 (an install hook in the wrapper): not done in this part. Card writing needs its own brief
  (part 03 design §4 and part 08); the wrapper has a clear place for it (after the card checks are possible,
  before the partition checks) and the busybox applet check in `mk-android-initrd.sh` would grow by `dd`,
  `xzcat`, `sha256sum`, `blockdev`, `mkdosfs`.
