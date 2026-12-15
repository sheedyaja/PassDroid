# Part 08: launcher and installer — brief

Depends on milestone M4.

## Goal
Start Android from the BB10 "Linux" app and install it without a computer.

## Inputs
`upstream/Blackberry-10-Linux-Passport/launcher/bb10-app/`, `bb10-scripts/` (`linux-go.sh`, `linux-helper.sh`, `install.sh`, `get-app.sh`), `launcher/mk-kit.sh`, `launcher/stage.sh`; `upstream/bb2droid/bb10/boot-chooser*` and `installer/` for ideas (rehearsal runs, hash checks, attempt markers on the FAT partition).

## Deliverables
A second staged set (zImage, initrd, dtb) for Android beside the Debian one, a choice in the app, the install flow for the Android card, a release kit script, removal instructions, `REPORT.md`.

## Constraints
Building the BB10 side needs the BlackBerry NDK 2012 toolchain, which this project cannot supply. `qload` and the watchdog tools stay unchanged.

## Done when
A user with a rooted Passport and an empty card reaches the Android launcher using only the phone.
