<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Part 08: launcher and installer — design

Date: 2026-12-10. Nothing here has run on a phone. Every BB10 behaviour below comes from reading upstream's
scripts and docs, not from a phone.

Short names: **PL** = `upstream/Blackberry-10-Linux-Passport` @ 015cc4b (`launcher/bb10-scripts/`, `launcher/mk-kit.sh`,
`launcher/stage.sh`, `launcher/docs/`, `launcher/bb10-app/launcher.c`, `launcher/loader/qload.c`). **B2D** =
`upstream/bb2droid` @ c9880b8 (`bb10/boot-chooser/`, ideas only). **P02** = `parts/02-boot-glue` (read, not edited).
**P03** = `parts/03-card-layout/DESIGN.md`.

## 0. What is in this folder

| File | What |
|---|---|
| `android-go.sh` | The Android launch on BB10, derived from PL `linux-go.sh` (section 3) |
| `linux-helper.sh`, `linux-helper.patch` | PL's helper adapted to serve both systems, and the exact diff against PL (section 2) |
| `android-install.sh` | Puts the Android kit onto a phone that already has Passport Linux (section 5) |
| `mk-android-kit.sh` | Builds the Android kit on the host, in the style of PL `mk-kit.sh` and `stage.sh` (section 6) |
| `test*.sh` | Host tests with fake BB10 commands and a fake root; `test.sh` runs them all |
| `removal.md` | How to take the Android part off again |

`qload`, `tzpatch`, `hcalc`, `tzpcap`, `fwcpio`, `linux-go.sh` and the app are PL's and are used unchanged.

## 1. A second staged set beside Debian's

Everything stays inside the three places PL already uses on the phone (`/var/rootdata/linux`,
`/var/addons/passport-linux`, `/accounts/1000/shared/misc/passport-linux`) plus the card's FAT partition.

| Path on BB10 | Debian (PL, unchanged) | Android (new) |
|---|---|---|
| `/var/rootdata/linux/` | `zImage`, `initrd.xz`, `linux.dtb`, `sums.txt`, `linux-go.sh`, run files `run.dtb`, `dry.txt`, `go.txt`, `go-last.log`, `q*`/`z*` copies | `android-go.sh`, `android-go-last.log` |
| `/var/rootdata/linux/android/` | — | `zImage` (Android-config kernel, part 01), `initrd.xz` (firmware archive + P02 initrd), `android.dtb` (P02 `mk-dtb-android.sh`), `sums.txt`; run files `run.dtb`, `dry.txt`, `go.txt`, `q*`/`z*`/`h*` copies |
| Shared, read by both | `qload`, `tzpatch`, `hcalc`, `tzpcap`, `fwcpio`, `get-p.sh`, `get-firmware.sh`, `P` | (the same files; never copied, never replaced) |
| `/var/addons/passport-linux/init/start.sh` | PL `linux-helper.sh` | replaced by this part's `linux-helper.sh`, which handles Debian's words exactly as PL (section 2) |
| Card FAT (`/accounts/1000/removable/sdcard`) | `passport-root.img.xz(.sha256)`, marker `passport-install`, `INSTALL-LOG.txt` | `android-system.img.xz(.sha256)`, `android-vendor.img.xz(.sha256)`, marker `android-install`, stamp `android-installed`, `passport-firmware/`, `android-logs/`, `ANDROID-BOOT-LOG.txt`, `ANDROID-INSTALL-LOG.txt` |

Why a subfolder: `android-go.sh` can `cd` into it and keep linux-go.sh's `check_staged` and its relative names
word for word; the Debian files keep their names, so PL's install, `stage.sh` and removal docs stay right. One `P`
and one copy of each tool: P is per phone, not per system, and two loader copies could drift.

The Android `initrd.xz` is built like Debian's: the kit's initrd is made with `PHONE_FW=1` (no files from a phone),
and `android-install.sh` puts this phone's Wi-Fi/Bluetooth firmware archive (`fwcpio`, fixed size `TOTAL` from PL
`fwcpio/fwcpio.c`) in front of it, so P02's `init-wrapper` finds the firmware when it loads `brcmfmac`. The dtb is
built against that length (section 6).

## 2. How the user chooses Debian or Android

### Request file

Unchanged mechanism (PL `linux-helper.sh`): the app writes `/accounts/1000/shared/misc/passport-linux/request` with
one line `<word> <unix-seconds>`; the root helper reads only the first word and matches it exactly.

| Word | Written by | Helper does |
|---|---|---|
| `launch` | "Launch Linux" (PL) | as PL: `rm passport-install`, run `linux-go.sh` |
| `install` | "Erase and install" in PL's dialog | as PL: image check or fetch, `touch passport-install`, run `linux-go.sh` |
| `launch-android` | "Launch Android" (new) | `rm android-install`, run `android-go.sh` |
| `install-android` | "Erase and install" in the new Android dialog | both images and their `.sha256` on the card (or fetched, see section 5), write `android-install` with the one line `erase-card-and-install-android v1`, run `android-go.sh` |
| anything else | — | `FAILED: ignored an unknown request` (as PL) |

An Android word with no Android set up (`android-go.sh` absent) changes nothing, not even a marker, and says
`FAILED: Android is not set up (android-install.sh)`. Each system reads only its own marker: PL's initrd reads only
`passport-install` (with `passport-root.img.xz`), the Android initrd only `android-install`, so neither installer can
be set off by the other system's request. Debian's branches are PL's line for line (test-helper.sh compares them with
the test prefix taken out); the logs keep PL's name `go-last.log` for Debian.

### The smallest change to `launcher/bb10-app/launcher.c` (described, not made: no BlackBerry NDK here)

The app already sends whatever `word` a button carries (`request()`, line 511, `send_request(b->word)`), and
`ACT_LAUNCH`/`ACT_INSTALL`/`ACT_CANCEL` are generic. So:

1. **Line 29** `SUBTITLE`: `"Debian or Android for the BlackBerry Passport"` (45 characters, fits at `SUB_SCALE` 3).
   **After line 30**: `#define A_CONFIRM_TITLE "Erase the card for Android?"`.
2. **Lines 155-156** `enum action`: add one value, `ACT_ASK_INSTALL_A`, at the end.
3. **Lines 168-171** `main_buttons[]`: four rows instead of two, Debian first so `main_buttons[0]` and `[1]` stay
   what PL's `host-test.c` expects. Rows 190 px high, 20 px apart, the last ending at y 1060, above `NOTE_Y` (1078):
   ```c
   { "Launch Linux",        120, 240, 1200, 190, CORNER_R, 6, C_LAUNCH, ACT_LAUNCH,        "launch"         },
   { "Install / Reinstall", 120, 450, 1200, 190, CORNER_R, 6, C_AMBER,  ACT_ASK_INSTALL,   NULL             },
   { "Launch Android",      120, 660, 1200, 190, CORNER_R, 6, C_LAUNCH, ACT_LAUNCH,        "launch-android" },
   { "Install Android",     120, 870, 1200, 190, CORNER_R, 6, C_AMBER,  ACT_ASK_INSTALL_A, NULL             },
   ```
   The longest label, 19 characters at scale 6, is 912 px + 2 × 40 ≤ 1200 (`host-test.c` line 269's rule).
4. **After line 175** (`confirm_buttons[]`): `android_confirm_buttons[]`, the same two rows with the second one's word
   `"install-android"`: `{ "Cancel", 80, 790, 420, 170, ..., ACT_CANCEL, NULL }`,
   `{ "Erase and install", 540, 790, 820, 170, ..., C_RED, ACT_INSTALL, "install-android" }`.
5. **After line 185** (`NBODY`): `android_confirm_body[]`: "Installing Android erases EVERYTHING on the memory
   card:", "photos, music, documents, and Debian if it is on this card.", "BlackBerry 10 on the phone itself is not
   touched.", "The phone restarts into the installer; it takes about 15 minutes." (the time is a guess until a phone
   measures it).
6. **Lines 355-359** `render_confirm()`: pick the tables by `which`: 2 setup, 3 Android, else Debian (the three
   `?:` become a small `if`).
7. **Line 488** `button_at()`: add `else if (confirm == 3) { t = android_confirm_buttons; n = COUNT(...); }`.
8. **After line 689** in `on_tap()` (the `ACT_ASK_INSTALL` case): `case ACT_ASK_INSTALL_A: confirm_open = 3; break;`.
9. **Lines 518 and 523** `request()`: the note and splash text name the system:
   `strstr(b->word, "-android") ? "Installing Android..." : "Installing Linux..."`, same for "Starting ...". The Tux
   splash stays (cosmetic; an Android artwork is optional).
10. `host-test.c`: extend checks 3 and 5 to the new rows and `android_confirm_buttons` (labels fit, the Android
    dialog's erase button sends `install-android`, Cancel sends nothing).

Nothing else in the app changes: `refresh()` already treats any `confirm_open` value generically, `FAILED_MARK` and
the status file are shared. The first-run Set up page (PL's kit) is unchanged; the Android kit is added afterwards
(section 5).

Until a rebuilt app exists, Android can be started from a root shell (Term49 after `u_root`) with
`echo launch-android > /accounts/1000/shared/misc/passport-linux/request`, which is exactly what the button will do.

## 3. How the launch differs for Android

`android-go.sh` is PL `linux-go.sh` with every step kept in place: heat gate (45.0 °C here, owner's decision of
2026-12-15; PL has 40.0 °C; 30 reads a minute apart), the re-check of `sums.txt` after the heat wait, `check_staged`,
fresh trusted copies of `qload` and `tzpatch` (and `hcalc`), the dry run, `SETTLE`, bide's pid and counter address,
`hcalc` when there is no P, `tzpatch`, USB controller stop with the survivor count and second slay, screen wake through
PPS, and the go.

Since 2026-12-24 the launch part follows PL v0.4.1 (3f5dde80). It corrects three faults that this phone had too
(HANDOFF.md, "Launch failures seen"):

| Fault | Cause (PL) | Now |
|---|---|---|
| "tight-park workers not ready" | BB10 switches CPUs 1 and 2 off while the chip is hot. The three busy loops that kept them on heat the chip | No busy loops. `cpus_on` waits up to 60 s for CPUs 1-3 with `on -C N`, and the go is repeated, up to 5 tries |
| "content mismatch" three times | A false mismatch while other programs are busy | Dry run: up to 5 tries, each with a new copy of `qload`. Go: up to 5 tries |
| `qload` or `tzpatch` exit 139 | BB10 can give a new file the inode of a deleted program and run the old one's pages | The launch deletes no copy. The helper deletes them once per start of BB10 (`sweep_copies`) |

`tzpatch` now also runs right before every go: with an old counter TrustZone refuses the first kick and resets the phone
minutes later. A line about a refusal that is tried again never holds the word FAIL, because the Mac's launch script
stops at it. Same `QOPTS`, same argument order, same `FAILED:` marker. BB10 limits kept:
no `head`, `awk` or `printf` in the code (checked by the test), no `case` inside `$( )`, `read` for "first line".

| Change | Why |
|---|---|
| `cd` into `/var/rootdata/linux/android`; `qload`, `tzpatch`, `hcalc` copied from `$L`; `tzpatch ... $L/P android.dtb run.dtb`; P computed into `$L/P` | Second staged set; shared tools and P (section 1) |
| The variable holding the counter address is `B` (PL: `A`) | `A` is the Android folder here |
| Refuses unless `QOPTS` holds `--fail-reset` and `--deadman`; `QOPTS` is a literal, never read from the environment | The always-armed recovery (section 4) |
| Refuses a staged dtb without `androidboot.hardware=passport`, or with `androidboot.passport.boot_budget=0` | Ensures the Android initrd (which arms the kernel deadman) and no endless ping (section 4) |
| Refuses with no card directory, or a card with neither `android-installed` (stamp of a good install) nor `android-install` (consent for this run's install) | A Debian card in the slot would otherwise boot into the initrd's failure path; this says so on BB10 instead |
| Status texts: "Starting Android (about 2 minutes)", prefix `android-go:` | Android boots longer than Debian (a guess, not measured) |
| `PASSPORT_TEST_ROOT` prefixes absolute paths | Host test only. The helper is started by btool and passes its environment on; nothing on the phone sets it |

## 4. The recovery is always armed; nothing asks for a key

This phone's power and volume keys are dead (HANDOFF.md). PL's own recovery from a silent hang is "hold the power
button for 30 seconds" (PL `docs/using.md`), and PL turns the kernel deadman **off** in normal boots. For Android
every layer below is on in every launch, and none needs a key:

| Stage | What resets to BB10 by itself | Set by | How this part enforces it |
|---|---|---|---|
| Before the go | Nothing has happened; BB10 runs on | — | every check fails before the loader runs (tests: changed file, too warm, dry run) |
| Park and hand-off | qload `--fail-reset` drops PS_HOLD on a QNX-visible failure; `--deadman` drops it if the hand-off has not started 6 s after the park (PL `qload.c`) | `QOPTS` in `android-go.sh` | literal `QOPTS`, checked for both options before anything runs; the test mutates the script and sees it refuse |
| Kernel to Android init | hand-off driver deadman, 180 s by default, armed in every boot; `mb-end` on any initrd failure | P02 `init-wrapper` | only the Android dtb is accepted (`androidboot.hardware=passport`); it is built with P02's initrd and the pair is checked on the host (initrd end, release; `mk-android-kit.sh`) |
| Android boot | `passport-alive` pings only until `boot_completed` or the boot budget (1200 s) runs out | P02 `passport-boot.sh`, `androidboot.passport.boot_budget` | `android-go.sh` refuses `boot_budget=0`; `mk-android-kit.sh` refuses to build it |
| Android running | a wedged init stops the pings (each ping goes through `setprop`); reboot and power-off end in `mb-end-android` | P02 | — |

The screen wake writes `bid_power::b_down`/`b_up` into BB10's PPS button service (PL): a software event, not a key
the user presses. No status line and no message of this part asks the user to press or hold anything (the test checks
the status lines of a full launch for "button", "press", "hold" and "key"). The one manual recovery that remains is
the battery disconnect HANDOFF.md names; nothing here depends on it.

## 5. Installing Android onto the card

Follows P03 sections 4 and 5 ("on the phone, in the initrd", target rules) and PL's own flow.

### On BB10 (this part, written and tested)

1. **Passport Linux first.** PL's `get-app.sh` and the app's Set up (PL `docs/install.md`): app, helper, loader,
   watchdog tools, P. Android does not repeat any of it.
2. **The Android kit.** Without a computer: open the kit's release link in the BB10 browser (it lands in
   Downloads), then in Term49:
   ```
   u_root
   cd /accounts/1000/removable/sdcard
   unzip -o /accounts/1000/shared/downloads/passport-android-kit.zip
   /proc/boot/pathtrust !/accounts/1000/removable/sdcard/passport-android-kit/android-install.sh
   sh /accounts/1000/removable/sdcard/passport-android-kit/android-install.sh
   ```
   (`unzip` on BB10: PL's Way B uses it.) `android-install.sh`: checks KIT-SUMS.txt and that PL is installed; copies
   this phone's firmware to the card's `passport-firmware/` (Android imports it at every boot, P02 `fw-import`); stages
   `/var/rootdata/linux/android` with the firmware archive in front of the initrd; writes `sums.txt`; installs
   `android-go.sh` and the two-system helper (new files renamed over the old, so a running `sh` keeps its file);
   stops the running helper and starts the new one with PL's Python fork, so the Android words work at once (a BB10
   restart needs a key this phone does not have). It refuses while a launch runs.
3. **The images on the card.** `android-system.img.xz`, `android-vendor.img.xz`, each with a three-line `.sha256`
   companion in PL's format (sha256 of the .xz, sha256 of the raw image, raw size; PL `initrd/install-card`). Copied
   to the card's top folder (BB10 browser downloads or a card reader). If the kit carries `android-fetch.py` and
   `images.conf`, the helper downloads them instead, as PL does for Debian; **that fetcher is not written yet** (it
   would be PL's `passport-fetch.py` with the image name taken from the config, run once per image).
4. **Consent.** "Install Android" → dialog → "Erase and install": request `install-android`. The helper checks the
   four files and writes the marker `android-install` = `erase-card-and-install-android v1`, then runs
   `android-go.sh`, which accepts a card without the stamp because the marker is there.

### In the Android initrd (requested from part 02; not written here)

5. After `sdhci-msm` and the 5 s wait, and **before** the partition checks (a blank card has no p2/p3/p5), the
   wrapper finds `mmcblk0`, checks P03's target rules (`device/type` SD, on `f98a4900.mmc`, never `f9824900`), mounts
   p1 read-only and looks for the marker with the exact line plus all four image files. Missing any: no install,
   normal boot (which then fails cleanly on a blank card).
6. The writer (`install-android`, modelled on PL `install-card`, P03 section 4): remove `android-installed` first and
   sync (a failed rewrite must never leave the stamp); keep p1 if PL-shaped, else copy the images to RAM; MBR + EBRs
   per `cardplan.py`; read back partition starts and sizes; stream `xzcat` into `mmcblk0p2`/`p3` only; zero 4 MiB of
   p5; sha256 readback against the companion. **Deadman:** the wrapper's 180 s interval is shorter than the write.
   The writer pings `alive` only when it has made progress (after each block written), never from a free-running
   background loop, so a stuck write still returns the phone to BB10.
7. On `INSTALL OK`: write `android-installed` (the two raw sha256 lines), delete `android-install`, sync, log to
   `ANDROID-INSTALL-LOG.txt`, then carry on into the normal checks and Android, as PL's install carries on into
   Debian. On failure: the reason in `ANDROID-INSTALL-LOG.txt`, then `mb-end`; the marker stays, the stamp is gone, so
   "Launch Android" refuses on BB10 ("not on this card") and "Install Android" retries.

The shared card (P03 option B) is not offered: the Android writer rewrites the whole table, which the dialog says.
A "Debian on p6" mode would need a second Debian installer; P03 recommends a card each for now.

## 6. Release kit

Made by `mk-android-kit.sh` (host). Inputs as P02's `mk-android-initrd.sh` and `mk-dtb-android.sh` take them, plus
the Android-config `zImage` and the PL checkout. It builds the initrd with `PHONE_FW=1`, builds the dtb against
`TOTAL` zero bytes + the initrd (PL `mk-kit.sh`'s stand-in), then checks before writing anything: dtb
`linux,initrd-end` = `INITRD_FINAL` + `TOTAL` + initrd size; one `lib/modules/<release>`, equal to MODROOT's (PL
`stage.sh`'s two checks); `androidboot.hardware=passport` present; `BOOTARGS_EXTRA` without `boot_budget=0`.

| Release file | Contents |
|---|---|
| `passport-android-kit.zip` | `passport-android-kit/`: `zImage`, `initrd.xz` (no phone files), `android.dtb`, `android-go.sh`, `linux-helper.sh`, `android-install.sh`, `KIT-SUMS.txt` (cksum of all but itself and the installer, as PL) |
| `android-system.img.xz`, `.sha256` | from part 04's build, ext4 4 GiB raw (P03) |
| `android-vendor.img.xz`, `.sha256` | from part 04's build, ext4 512 MiB raw (P03) |
| later: `Linux.bar` with the Android buttons | needs the NDK (section 2) |

Never in a kit: PL's loader and tools, `P`, the Wi-Fi/Bluetooth firmware, any blob, any key (AGENTS.md rule 5).
P03 noted that both images must fit the 1 GiB FAT; a system image with Google apps may not.

## 7. Removal

`removal.md`: what this part adds, where, and the commands to take it off while keeping Debian working.

## 8. From bb2droid's boot chooser (ideas only)

Taken: checksums of everything before a launch (PL already does it); a consent marker on the card; telling the user
on BB10 why nothing happened. Not taken, with the reason: the chooser at every BB10 boot (the app is enough, and an
automatic launch with dead keys is riskier); attempt and success tokens with a secret key (`B2DTRY`/`B2DOK`) — a
useful next step: the Android side could write a success marker at `boot_completed`, and the helper could refuse a
third launch after two that never reached it; the rehearsal mode `armed=0` (PL's `--dry` already gives a dry run).
