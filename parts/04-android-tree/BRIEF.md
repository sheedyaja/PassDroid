# Part 04: Android tree — brief

Depends on parts 01, 02, 03. Read their reports first.

## Goal
A LineageOS 19.1 (Android 12L, 32-bit ARM) build for `device/blackberry/passport` that boots headless to a shell on the Passport kernel: milestone M2.

## Inputs
- `upstream/bb2droid/android/` (Docker build environment, manifests, patches, `install-device-tree.sh`) and `upstream/bb2droid/devices/classic/android/` as the template. Drop everything tied to the 3.4 kernel: the LineageOS-UL manifest choice, kgsl, CAF HALs, Adreno blobs.
- `parts/02-boot-glue/` (init fragment, initrd builder, boot arguments), `parts/03-card-layout/` (fstab, layout), `parts/01-kernel-config/options-not-in-7.3.md` (for example memfd in place of ashmem).
- How mainline-kernel Android projects set up a generic 32-bit ARM device (look it up; cite sources).

## Deliverables
1. `build/`: Docker environment and sync, patch and build scripts, adapted from bb2droid.
2. `manifests/passport.xml`.
3. `device/`: BoardConfig, product makefiles, init scripts, fstab from part 03, SELinux permissive with the policy needed to boot, properties.
4. Headless bring-up: software rendering, Wi-Fi from a pre-seeded `wpa_supplicant.conf` supplied by the user at install time (never committed), adb over TCP started early, init progress copied to the kernel log.
5. `REPORT.md`, and a list of what parts 05 to 07 must replace.

## Constraints
The build needs about 200 GB of disk and hours; do not start a sync or build unless the user asks. Writing and static checks first.

## Done when
The tree passes its own static checks and a `lunch` in the build environment (if the user provided one); M2 itself needs the phone.
