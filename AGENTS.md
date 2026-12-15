# Instructions for any agent (or person) working here

This file is the entry point. It is written so that any coding agent, or a human, can pick the
project up with no memory of earlier sessions. Read it, then `HANDOFF.md`, then the brief of the
part you are working on.

## What the project is

Android on the BlackBerry Passport (MSM8974 Pro, Adreno 330), started from running, rooted BB10
with nothing flashed and no eMMC swap. BB10 boots from internal storage; a loader stops QNX and
jumps into Linux; Android runs from the microSD card; any reset returns to BB10.

We do not write a new hand-off. We reuse the one that already boots Debian on the Passport and
replace only what runs after the kernel starts.

| Layer | Source | What we do |
|---|---|---|
| Hand-off loader (`qload`), TrustZone watchdog key tools, BB10 launcher app | `upstream/Blackberry-10-Linux-Passport/launcher` | Reuse unchanged; extend the launcher last (part 08) |
| Kernel: Linux 7.3.8 + 21 Passport commits, `passport_defconfig` | separate repo, `Blackberry-10-Linux-Passport-Kernel` on gitlab.com/blackberry-10-linux | Add an Android config fragment (part 01). No driver changes unless a part proves one is needed |
| Device tree | `upstream/Blackberry-10-Linux-Passport/launcher/dts` | Add Android boot arguments (part 02) |
| Initrd | `upstream/.../launcher/initrd` | Replace with an Android ramdisk that keeps the same hardware duties (part 02) |
| Root filesystem | Debian image | Replace with Android system/vendor/data on the card (parts 03, 04) |
| Android build, installer, card layout, key mapping ideas | `upstream/bb2droid` (BlackBerry Classic, MSM8960, LineageOS 19.1) | Reference and template only. Its 3.4 kernel, kgsl graphics and Classic values do not apply |

Target Android: LineageOS 19.1 (Android 12L, 32-bit ARM), chosen to reuse bb2droid's build
environment. Graphics will be Mesa freedreno + a gbm gralloc + drm_hwcomposer, not vendor blobs.

## Files

| Path | Purpose |
|---|---|
| `AGENTS.md` | This file: rules and map |
| `ROADMAP.md` | Parts, milestones, dependencies, exit criteria |
| `HANDOFF.md` | Current state: what is done, what is next, open questions. Update it when you finish a session |
| `docs/findings.md` | What was learned from reading the two upstream repos; facts every part relies on |
| `parts/NN-name/BRIEF.md` | The task for one part: goal, inputs, deliverables, definition of done |
| `parts/NN-name/REPORT.md` | Written by whoever worked the part: what was done, what was run, what was not verified |
| `parts/NN-name/*` | The part's deliverables |
| `upstream/` | Read-only clones of the reference repos, at the commits listed in `docs/findings.md` |

## Hard rules

1. **Never touch a phone unless the user asks for it in the current conversation.** No `ssh`, no
   `adb`, no `dd`, no `diskutil`, nothing under `/dev/`, no script that does these. Builds and
   host tests are fine.
2. **Never write code that can write the eMMC, the BB10 boot areas, or modem calibration data.**
   Linux on this phone never registers the eMMC; keep it that way. Keep the kernel's PMIC write
   gate as it is.
3. **Keep the hardware duties of the upstream initrd** (`launcher/initrd/init`): thermal module
   first, the 15-second wait before the SD host driver, the watchdog parameters, and the failure
   path back to BB10 (`mb-end`). Each exists because a boot failed without it. Changing one needs
   a reason written in the part's report.
4. **`upstream/` is read-only.** Copy what you adapt into your part's folder. Keep the SPDX
   header and notices of anything copied (Passport Linux is GPL-3.0-or-later, its modules and dts
   GPL-2.0; bb2droid is Apache-2.0, its kernel patches GPL-2.0-only).
5. **Never commit or paste** firmware, blobs, keys, the watchdog key `P`, serial numbers, IMEI,
   MAC addresses, or raw logs with key or touch events.
6. **Stay inside your part's folder** unless the brief says otherwise. Do not edit another part's
   deliverables; write what you need from it under "Requests" in your report.
7. **Do not weaken or delete a test to make it pass.**
8. **Say what you did not verify.** Nothing here has run on a phone until `HANDOFF.md` says so.
   A passing host test says nothing about the phone; state that plainly.
9. If an input is missing (a toolchain, a blob, a download), say so and stop that step. Do not
   stub it or fetch a substitute from somewhere else.

## How to work a part

1. Read `HANDOFF.md` for the current state and `ROADMAP.md` for where the part sits.
2. Read `docs/findings.md` and the part's `BRIEF.md`.
3. Do the work in `parts/NN-name/`.
4. Write `parts/NN-name/REPORT.md` with these headings: Summary, Deliverables, What was run (with
   results), Not verified, Open questions, Requests to other parts.
5. Update the part's row in `HANDOFF.md` (the coordinator does this when several agents run at
   once).

## Report template

```markdown
# Part NN: name — report
Date: YYYY-MM-DD   Worked by: <agent or person>

## Summary
## Deliverables
## What was run
## Not verified
## Open questions
## Requests to other parts
```
