# Part 01: kernel Android config — brief

## Goal

A config fragment that, merged onto `passport_defconfig`, gives the Passport's Linux 7.3.8 kernel
what Android 12L needs, without changing any driver and without breaking the Debian boot.

## Inputs

- Kernel repo: `https://gitlab.com/blackberry-10-linux/Blackberry-10-Linux-Passport-Kernel`,
  branch `main`. Clone it shallow (`--depth 1`) into `upstream/passport-kernel`. Record the commit
  in your report.
- `upstream/passport_defconfig.snapshot`: the defconfig as of 2026-12-10.
- `docs/findings.md`, section "Kernel".
- Reference for required options: AOSP `kernel/configs` (`android-base.config` and the
  recommended fragment for Android 12 / S and for the newest kernel branch it lists), and how
  mainline-kernel Android projects configure 32-bit ARM. Look these up; do not work from memory
  alone, and say in the report which source each group of options came from.
- `upstream/bb2droid/kernel/msm8960/check-android-config.py` as a model for a checker (the option
  list there is for a 3.4 kernel and does not carry over).

## Deliverables (all in `parts/01-kernel-config/`)

1. `android.config`: the fragment, grouped and commented by purpose (binder, SELinux and audit,
   BPF, cgroups, PSI, memory, networking, filesystems, graphics buffers, input, USB gadget for
   later, debugging). Each group says why Android needs it.
2. `check-android-config.py`: reads a `.config` and fails with a clear list if a required option
   is missing or has the wrong value. It has a `selftest` mode that needs no kernel tree.
3. `build.md`: the exact commands to produce the merged config and, if you got that far, a
   zImage and modules.
4. `options-not-in-7.3.md`: every option you wanted that does not exist, was renamed, or was
   forced off by a dependency in this tree, and what replaces it (for example ashmem is gone from
   mainline; Android then needs memfd and a property set in part 04).
5. `REPORT.md` (template in `AGENTS.md`).

## What to check

- Merge with the kernel's own `scripts/kconfig/merge_config.sh` and `make ARCH=arm olddefconfig`,
  then run your checker against the result. The kernel's host tools may not build directly on
  macOS; a Linux container (Docker) is the expected way. If neither works on this machine, say so
  and deliver the fragment with the checker's self-test only.
- Confirm that every option in `passport_defconfig` still has its original value after the merge.
  The Debian boot depends on them.
- Options that change kernel behaviour for Debian (SELinux as a default LSM, cgroup layout) must
  be listed in the report with what they change, because milestone M1 boots Debian on this kernel.
- A full zImage build is wanted if a cross toolchain is available in a container, but optional.
  The three out-of-tree modules in `upstream/Blackberry-10-Linux-Passport/launcher/modules` must
  still build against the new config; try it if you built the kernel.

## Out of scope

Driver changes, device tree changes, the ramdisk, anything on a phone.

## Done when

The fragment merges cleanly, the checker passes on the merged config and its self-test passes,
the four documents exist, and the report says exactly what was and was not run.
