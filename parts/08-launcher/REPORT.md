# Part 08: launcher and installer — report
Date: 2026-12-10   Worked by: coding agent, side session of the coordinator

## Summary
- **Second staged set.** Android has its own staged set in `/var/rootdata/linux/android` (kernel, initrd, dtb, `sums.txt`). It shares Passport Linux's loader, watchdog tools and `P`, which are never copied or replaced.
- **Choosing the system.** The user picks Debian or Android with two new request words, `launch-android` and `install-android`. The words `launch` and `install` stay as they were.
- **One helper for both.** One adapted helper serves both systems. Its Debian branches are upstream's, line for line.
- **App change.** The change to `launcher.c` is described with exact line numbers in DESIGN.md section 2, but not made: there is no BlackBerry NDK here.
- **`android-go.sh`** is upstream's `linux-go.sh` with every safety step and its comment kept. It also refuses to launch unless both self-resets are in the loader options and the staged dtb is the Android one without `boot_budget=0`, which makes the recovery always armed. No status line asks for a key press.
- **Install flow.** The flow is designed: download to the FAT, a consent marker, the writer inside the initrd. The BB10 half is written and tested. The initrd writer is requested from part 02 and is not written.
- **Kit tools.** `android-install.sh` puts the kit on a phone that already has Passport Linux, and `mk-android-kit.sh` builds the kit.
- **Tests.** Host tests: 189 checks, all passing under sh and dash.

The earlier agent left only `BRIEF.md` in this folder. There was nothing else to keep or replace.

## Deliverables
- `DESIGN.md`: the staged set, the choice (request words plus the `launcher.c` change by line), how the launch differs, the always-armed recovery and how it is enforced, the card install flow, kit contents, and ideas from bb2droid.
- `android-go.sh`: the Android launch, derived from PL `linux-go.sh`, GPL-3.0-or-later header.
- `linux-helper.sh`: an adapted copy that serves both systems. `linux-helper.patch` is its exact diff against upstream.
- `android-install.sh`: BB10-side installer of the Android kit, derived from PL `install.sh`. It takes the kit check, the firmware archive and the helper start from there.
- `mk-android-kit.sh`: the host kit builder, in the style of PL `mk-kit.sh` and `stage.sh`. It calls part 02's `mk-android-initrd.sh` and `mk-dtb-android.sh` without changing them.
- Host tests:
  - `test-android-go.sh`
  - `test-helper.sh`
  - `test-android-install.sh`
  - `test-mk-android-kit.sh`
  - `test.sh`, which runs them all.
- `removal.md`.
- `REPORT.md`: this file.

## Update 2026-12-24: launch corrections from upstream v0.4.1

The launch now waits for CPUs 1-3 without making load, repeats a refused start, patches the watchdog counter right
before every go, and never deletes a program copy (the helper does that once per start of BB10). The heat gate is
45.0 °C, as on the phone since 2026-12-15. Reasons and causes: DESIGN.md section 3.

Host tests only: `test-android-go.sh` 89/89, `test-helper.sh` 47/47, `test-android-install.sh` 42/42 (each under sh and
dash), `test-mk-android-kit.sh` 37/37. The new checks fail on the old scripts (16 and 2).

On the phone (BB10 10.3.3.3216):

- `on -C 0` to `on -C 3`, `/dev/thermal/tsens5` and `/dev/shmem` work. The dry run passed at the first try, in 2 s.
- After a BB10 start, the helper had deleted the old program copies.
- Run 112: the go was refused two times (`verify initrd ... content mismatch`), BB10 stayed alive, and the third try
  started Android's kernel and services. CPUs 1-3 were on each time. The chip was at 49-56 °C.
- Run 112 then reset at 54 s, and run 113 (also two refusals, then started) stopped at 139 s. The launcher's work was
  complete before that, but an effect is not excluded (parts/13-heat/RESETS.md, sections 1.4 and 1.5).
- Run 114, a control start with the old launch script (15 December), was good. So the old script is back on the phone
  since 2026-12-24, and the new one is kept there as `android-go.sh.v041`. The new helper stays in use.

The numbers below are from the first version.

## What was run
All of this ran on this Mac. Nothing contacted a phone or opened a device. `sh test.sh` printed `ALL PASSED` in about 30 s:
- `sh -n` and `dash -n` on the four scripts: pass.
- **`test-android-go.sh`: 79/79 under sh and under dash.** It uses a fake root with:
  - fake `pidin`, `slay`, `cksum` (logging, then the host's POSIX cksum) and `sleep` on PATH;
  - a fake `/proc/boot/pathtrust`;
  - fake PPS battery, backlight and button objects;
  - logging stand-ins for `qload`, `tzpatch` and `hcalc`.

  Cases covered:
  - A normal launch reaches `qload --go --fail-reset --safe-park --deadman --tight-park zImage initrd.xz run.dtb`. Before that come the dry run, then `tzpatch` with bide's pid, the counter address, the shared P and `android.dtb`. The run also uses fresh trusted copies, stops USB, and wakes the screen through PPS (down, then up).
  - Each changed staged file, or a missing `sums.txt`, stops it before the loader.
  - Too warm (42.1 °C) makes 30 one-minute waits, then `FAILED: too warm`, with no loader. An unreadable temperature counts as too warm, and exactly 40.0 °C passes.
  - A dry-run failure stops it before `tzpatch` and USB. A "content mismatch" is retried 3 times, and one that passes on the repeat goes on. `--dry` stops after "Loader ready".
  - `tzpatch` rc 3 is retried 5 times; rc 1 fails at once.
  - These are refused before the loader:
    - a Debian dtb in the Android set;
    - `boot_budget=0`;
    - a copy of the script without `--deadman` or without `--fail-reset`;
    - no card;
    - a card without Android;
    - Android not set up;
    - a restage during the heat wait.
  - `QOPTS` from the environment is ignored.
  - Upstream's comment lines are present in both files, and the code has no `head`, `awk` or `printf`.
- **`test-helper.sh`: 41/41 under sh and dash.**
  - `launch` runs `linux-go.sh` and removes only `passport-install`, with the log in `go-last.log`.
  - `install` behaves as upstream.
  - `launch-android` runs `android-go.sh` and removes only `android-install`.
  - `install-android` writes the consent line and runs `android-go.sh`. With a missing `.sha256` it writes no marker and runs nothing. The fetcher path and a failed fetch are covered too.
  - Android words without Android set up change nothing.
  - Six malformed words are ignored.
  - The Debian `launch)` and `install)` branches equal upstream's once the test prefix is taken out, and `linux-helper.patch` matches the current diff.
- **`test-android-install.sh`: 32/32 under sh and dash.**
  - The set is staged.
  - The initrd is the firmware archive followed by the kit initrd.
  - `sums.txt` verifies.
  - The firmware is on the card.
  - The helper is replaced (with no `.new` leftovers), the old helper process is stopped, and the new one is started.
  - Debian's staged set, `linux-go.sh`, the tools and `P` are byte-identical before and after.
  - A rerun gives the same result.
  - A damaged kit, a missing KIT-SUMS, a missing Passport Linux, a running launch and no card each stop the install with nothing staged.
- **`test-mk-android-kit.sh`: 37/37.** It uses stub part 02 builders that produce a real xz cpio and a real dtb (dtc). The real upstream `fwcpio.c` and `qload_layout.h` are read.
  - The kit has the right files and nothing shared or per-phone.
  - The initrd was built with `PHONE_FW=1`.
  - KIT-SUMS is correct.
  - `initrd-end` covers the firmware archive plus the initrd.
  - The zip is written.
  - A wrong `initrd-end`, a release mismatch, a missing `androidboot.hardware` and `boot_budget=0` each fail with no kit written.
- **Debian path unchanged.** Covered by the helper branch comparison and the "Debian files byte-identical" install check. Upstream's `linux-go.sh` itself is not copied or edited: the Android kit does not carry it.

## Not verified
- **Nothing has run on a phone.** A passing host test says nothing about the phone; the fakes only mimic upstream's own use of `pidin`, `slay`, PPS and `pathtrust`.
- **BB10's `sh` was not used.** It is a pdksh-family shell. ksh93 (macOS `/bin/ksh`) was not usable: its builtin `sleep` bypasses the fake, so the heat gate really waits 30 minutes and the helper loop never ends. The scripts keep upstream's constructs, but only sh (bash in POSIX mode) and dash ran them.
- These BB10 behaviours are unknown:
  - whether BB10's `grep` reads the binary dtb as text (`android-go.sh` greps `android.dtb` for the boot arguments);
  - whether `/accounts/1000/removable/sdcard` is absent when no card is in;
  - whether `tzpatch` accepts P by an absolute path (upstream passes `P` relative);
  - whether `kill` from a root shell stops the helper started by btool.
- `android-install.sh` restarting the helper with upstream's Python fork is copied from upstream's install, but not run here; the test records the call instead.
- The `launcher.c` change is described, not compiled. Its layout numbers were checked by hand against `host-test.c`'s label rule.
- The initrd-side card writer does not exist. Neither does the image fetcher `android-fetch.py`. So "Install Android" works only after part 02 adds the hook, and only with images copied to the card by hand.
- Timings in texts ("about 2 minutes", "about 15 minutes") are guesses.
- The brief's done criterion, a user reaching the Android launcher using only the phone, is **not met**. It needs M4, the app rebuilt with the NDK, the initrd writer, and part 04's images.

## Open questions
- For the user: is it acceptable that the Android kit needs Passport Linux's set-up first? It shares the app, loader, tools and P. The alternative is a standalone Android kit that carries copies of the loader and tools.
- For the user: a card each (part 03's recommendation, which this design assumes), or a shared card later? A shared card needs a "Debian on p6" installer.
- Should the helper refuse a third Android launch after two that never reached `boot_completed`? This would follow bb2droid's attempt and success markers (DESIGN.md section 8). It needs a success marker written by Android.
- The 1 GiB FAT may not hold both images if the system image grows with Google apps (part 03's question).

## Requests to other parts
**Part 02 (boot glue):**
1. Add the install hook to `init-wrapper` as DESIGN.md section 5, steps 5 to 7. It runs after `sdhci-msm` and the 5 s wait, before the partition checks. It needs:
   - the exact marker line `erase-card-and-install-android v1` in `android-install`, plus the four image files on p1;
   - part 03's target rules;
   - the stamp `android-installed` removed first and written only on `INSTALL OK`;
   - `android-install` deleted on success;
   - `ANDROID-INSTALL-LOG.txt` on p1;
   - alive pings only on writer progress.
2. Keep `androidboot.hardware=passport` in the Android dtb. `android-go.sh` and `mk-android-kit.sh` use it to tell the Android dtb from Debian's.
3. Keep the default `boot_budget` non-zero. `android-go.sh` refuses `boot_budget=0`.
4. `mk-android-initrd.sh` must keep producing an initrd without phone files when `PHONE_FW=1` is set, because `android-install.sh` puts the firmware archive in front of it.

**Part 04 (Android tree):** Deliver `android-system.img.xz` and `android-vendor.img.xz` with three-line `.sha256` companions in PL's format: sha256 of the .xz, sha256 of the raw image, raw size.

**Whoever has the BlackBerry NDK:** make the `launcher.c` change in DESIGN.md section 2 and extend `host-test.c`.

**Later in part 08:** write `android-fetch.py` (PL `passport-fetch.py` with the image name from the config), and test the flow on a phone once M4 is reached.
