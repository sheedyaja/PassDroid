# Part 05: graphics — report
Date: 2026-12-10   Worked by: coding agent, a side session of the project's coordinating session

## Summary

The graphics stack for LineageOS 19.1 on the Passport is designed and written as fragments for part 04. Nothing
was built and nothing ran on a phone. The milestone M3 criterion (launcher drawn by the GPU, no GPU faults over ten
app launches) is untouched and needs M2 first.

Chosen stack (DESIGN.md has the reasons and sources):

- **Mesa 26.2.7** freedreno, the release upstream made and tested both Adreno 3xx patches against. It is built in
  the tree with GloDroid's **aospext** (meson). The tree's Mesa 20.3.4 is removed: neither patch applies to it.
- **minigbm with the gbm_mesa backend** for gralloc: allocator 4.0 (binderized) and mapper 4.0 (passthrough). It
  is built the way GloDroid master builds it: AOSP minigbm dd9c864 plus 13 GloDroid patches, through aospext.
  Rejected: gbm_gralloc (gralloc0 only, unmaintained). Also rejected: AOSP minigbm's `msm` backend (64-byte pitch
  and UBWC; freedreno a3xx refuses such imports).
- **drm_hwcomposer** from the tree (android-12.1.0_r22, `hwcomposer.drm`), behind the HIDL **composer 2.4**
  passthrough service. This is what GloDroid's Android-12-era release (0.7.6) shipped. Overlay planes are off for
  bring-up.
- EGL `mesa`, GLES 3.0 (`196608`), Skia GL for HWUI and RenderEngine, **no Vulkan**. Density **480** for a
  452.5 ppi panel (480 dp wide).
- `libdrm` moves to android-13.0.0_r1 (2.4.109), because Mesa 26.2.7 needs at least 2.4.109.
- Screen-off: Android must not blank the panel during bring-up. The overlay sets the longest timeout and no lock
  screen, and the experiments to run once a picture exists are listed.

Choices the build host may overturn: whether Mesa 26 compiles with Android 12's clang, whether aospext main works
on SDK 31, whether libdrm 2.4.109 builds in 12L, and whether GloDroid's Android-13 minigbm patches build against
12L's gralloc4 libraries. DESIGN.md section 4 gives a fallback for each.

An earlier agent had started this part. Only `BRIEF.md` was in the folder (no other files, no hidden files), so
there was nothing to keep or replace.

## Deliverables

| File | What |
|---|---|
| `DESIGN.md` | The stack, why, how each piece builds in a 12L tree, risks, M3 bring-up order, sources (each claim marked read / host-checked / memory / open) |
| `manifest-graphics.xml` | Local manifest: Mesa 26.2.7, minigbm dd9c864, aospext 8c3075f, libdrm android-13.0.0_r1; removes AOSP mesa3d and libdrm. Status header marks each revision confirmed or unconfirmed |
| `BoardConfigGraphics.mk` | aospext switches for Mesa (freedreno, libgbm, patch dir) and minigbm, VINTF fragments, sepolicy dir |
| `device-graphics.mk` | Packages, firmware copy (build stops if the files are missing), properties (density, EGL, HWUI, SurfaceFlinger, gralloc backend, overlay planes off), overlay |
| `mesa-patches/` | The two upstream patches, byte-identical (sha256 checked), plus `README.md`: target Mesa 26.2.7, the dry-run table per Mesa version |
| `minigbm-patches/` | GloDroid's 13 minigbm patches (Apache-2.0, unchanged), `SHA256SUMS`, `README.md` |
| `init/` | Allocator service `.rc` (from GloDroid), `init.passport.graphics.rc` (`FD_MESA_DEBUG=inorder`, as upstream) |
| `vintf/` | allocator 4.0, mapper 4.0, composer 2.4 fragments |
| `sepolicy/file_contexts` | Labels for `/dev/dri`, Mesa and minigbm files (bring-up is permissive) |
| `overlay/` | SettingsProvider defaults: longest screen-off timeout, no lock screen |
| `firmware.md` | Adreno 330 microcode: names, sizes, sha256, licence, where it goes, how the kernel finds it (`request_firmware_direct` + part 02's `firmware_class.path`) |
| `screen-off.md` | Why blanking is off during bring-up, the DRM call chain, recovery over adb, three experiments for M3 |
| `kernel-requests.md` | For parts 01 and 02: no driver change, nothing new; "keep as is" items and one config check |
| `check-graphics.py` | Offline checker with `--selftest`, `--mesa-src`, `--firmware-dir` and `logscan` (the M3 fault check on a saved kernel log) |

## What was run

All on this Mac, 2026-12-10. No phone, no Android sync, no build.

- `git ls-remote` and gitiles/GitHub reads (DESIGN.md "Sources") to pin every revision in the manifest.
- Mesa patch dry runs (`patch -p1 --dry-run`) on the touched files downloaded at each tag: both apply to
  mesa-26.2.7. 0002 is already upstream in 26.3.0, 26.3.1 and 26.3.2, and on 26.3.2 `patch` would apply it again.
  Neither applies to AOSP's 20.3.4.
- `check-graphics.py --mesa-src` on the same file sets, with fuzz off (`-F0`) and upstream's sentinel rule:
  26.2.7 both "applies"; 26.3.2 0001 "applies", 0002 "already upstream" (reported as a failure, as intended);
  AOSP 20.3.4 both "does not apply".
- GloDroid's 13 minigbm patches applied in order with `patch -p1 -f` to an export of AOSP minigbm dd9c864: all
  apply; the result has `meson.build` and `gbm_mesa_driver/`, and no `Android.bp`/`Android.mk` anywhere.
- Mesa 26.2.7 tree listing (blobless clone): the only `Android.mk`/`Android.bp` is `android/Android.mk`, gated by
  `BOARD_MESA3D_USES_MESON_BUILD`.
- libdrm: `meson.build` version 2.4.104 at android-12.1.0_r22, 2.4.109 at android-13.0.0_r1; top-level `Android.bp`
  identical (diff empty).
- linux-firmware `qcom/a330_pm4.fw` and `a330_pfp.fw` downloaded to a temporary folder only to record size and
  sha256, then deleted.
- `python3 -I check-graphics.py`: 187 passed, 0 failed.
- `python3 -I check-graphics.py --selftest`: PASSED. The real files pass, and each of 20 broken copies is caught by
  the check meant for it. The patch rule (applies / already upstream / does not apply / missing file), the
  firmware-dir check and logscan (clean log: 0 hits; a log with 7 fault lines: all 7, each in its category) pass
  their synthetic cases. The first run had one failing case. The test edit itself was wrong: it left an unclosed
  XML comment, so the manifest failed to parse before the check under test ran. The case was corrected, and a
  separate "manifest not XML" case was added. No check was changed.
- `python3 -I check-graphics.py logscan /dev/null`: 0 hits, exit 0.

A slip during the work: one `curl` loop briefly wrote the minigbm patches into `upstream/Blackberry-10-Linux-Passport/`
(working-directory error). The folder was new and untracked; it was moved to this part at once, and
`git status` in that clone is clean again.

## Not verified

- Nothing here was built. In particular, nobody has run these on Android 12: Mesa 26.2.7 under aospext, aospext
  main itself, libdrm 2.4.109 in the 12L tree, or GloDroid's minigbm patches. They are marked UNCONFIRMED in the
  manifest.
- Nothing ran on a phone: firmware loading order, EGL start, gralloc backend choice, drm_hwcomposer on the MDP5
  command-mode panel, vsync, density look, screen-off behaviour, GPU faults.
- Statements marked [memory] in DESIGN.md were not re-read: AOSP init `export` semantics and rc ordering, Android 12
  HWUI/RenderEngine/SurfaceFlinger property names and defaults, SettingsProvider resource names, Mesa's a3xx feature
  level, ueventd's default `/dev/dri` permissions, the Soong-cannot-depend-on-Make rule.
- The sepolicy labels were not compiled; the VINTF fragments were not run through `assemble_vintf`.
- `check-graphics.py` passing says the files agree with each other and with the pinned sums. It says nothing about
  a build or the phone.
- The logscan patterns come from the kernel source strings; real logs may phrase faults that the list misses.

## Open questions

1. Can the build host's clang (Android 12: clang-r416183b) build Mesa 26.2.7? If not: a newer prebuilt clang for
   aospext, or an older Mesa with the patches rebased (user or part 04 decides).
2. Is `FD_MESA_DEBUG=inorder` needed on Android? Upstream needed it for GTK4. Test with and without at M3.
3. Overlay planes: keep them off for good, or measure MDP5 bandwidth with them on after M3?
4. Screen-off: DPMS off/on on the phone decides between normal screen-off, the doze knob service, or backlight only.
5. Density 480 vs 440: a look on the real screen decides; it is one property.

## Requests to other parts

- **Part 01**: none new. Keep the DRM/MSM/panel/WLED/IOMMU/interconnect options, `SYNC_FILE` and `DEBUG_FS`. Check
  that `CONFIG_FW_LOADER=y` in the merged config, and do not build the Adreno files into the kernel
  (`kernel-requests.md`).
- **Part 02**: none new. Keep `firmware_class.path=/mnt/vendor/passport-fw` and `fw-import` in `on post-fs`, before
  any HAL starts (`kernel-requests.md`, `firmware.md`).
- **Part 04**:
  - Copy this folder to `device/blackberry/passport/graphics/`. Add `manifest-graphics.xml` to the local manifests.
    Include `BoardConfigGraphics.mk` and `device-graphics.mk` for the M3 build; leave them out of the headless M2
    build.
  - On the build host, put the two firmware files in `vendor/passport-firmware/qcom/`
    (`check-graphics.py --firmware-dir` checks them). Install host tools: meson >= 1.4.0, ninja, python3 mako and
    pyyaml, bison, flex, rsync.
  - Check the SettingsProvider overlay names against the tree.
  - The device manifest must set the target level; the composer fragment does not.
  - Report back if anything in DESIGN.md section 4 happens.
- **Part 06**: during bring-up, map no key to `POWER` or `SLEEP` (`screen-off.md`).
- **Part 07**: owns the doze-knob screen-off service if DPMS off/on fails on the phone (`screen-off.md`,
  experiment 2).
- **Coordinator**: update the part 05 row in `HANDOFF.md` (this session stayed inside `parts/05-graphics/`).
