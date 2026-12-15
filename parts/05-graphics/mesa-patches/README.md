# Mesa patches (Adreno 3xx)

Copied byte for byte from `upstream/Blackberry-10-Linux-Passport/image/src/mesa/patches/` at upstream commit
015cc4b487de1c87f841469780997000908d9fda (last change to that folder: 16c8947, 2026-12-08). The patch files keep
their own headers; they are not edited, so that they still apply and match upstream's sha256:

| File | sha256 | What it fixes |
|---|---|---|
| `0001-freedreno-a3xx-split-instanced-draws.patch` | e9ebfa9819fa7461ae4ff7eea8843bd18e573871972cb5b91cc2846fb37cfc89 | Draws with more than 256 instances were truncated (8-bit count in CP_DRAW_INDX); splits them. Upstream's own fix, not in Mesa |
| `0002-freedreno-a3xx-wfi-before-indirect-const-load.patch` | 75b0fda2c2a75505571be37e5b2542c5f34e49c49b010fba4c69959292326317 | Backport of Mesa !44653 + !44873: WFI before indirect const loads; fixes GPU hangcheck lockups (mesa#12634) |

Licence: the upstream repo is GPL-3.0-or-later; the code the patches change is Mesa's (MIT). The patches carry no
SPDX line of their own and none is added here, so that they stay identical to upstream's.

## Which Mesa they target

Upstream applies them to Debian's mesa **26.2.7-1** (`image/inputs.sha256` pins `mesa_26.2.7-1.dsc`;
`image/src/mesa/build-armhf.sh` applies them with a sentinel check: `FD3_MAX_INSTANCES` in `fd3_draw.c` and
`mesa!44653` in `fd3_emit.c` mean "already upstream").

## Do they apply to the chosen revision

Dry runs on the host, 2026-12-10, `patch -p1 --dry-run` on the three files the patches touch
(`src/gallium/drivers/freedreno/a3xx/fd3_draw.c`, `fd3_emit.c`, `fd3_emit.h`) downloaded from
gitlab.freedesktop.org at each tag:

| Mesa | 0001 | 0002 | Note |
|---|---|---|---|
| mesa-26.2.7 (chosen, `manifest-graphics.xml`) | applies | applies | neither sentinel present: both needed |
| mesa-26.2.8 | not tried | not tried | sentinel for 0002 absent |
| mesa-26.3.0, 26.3.1 | not tried | **already upstream** | `mesa!44653` comment is in `fd3_emit.c` |
| mesa-26.3.2 | applies | "applies" but **must not be used** | 0002 is upstream; `patch` still finds its context and would add a second WFI. aospext applies with `patch -f`, so it would not stop. Drop 0002 from this folder if the pin moves to 26.3 or later |
| AOSP external/mesa3d at android-12.1.0_r22 (Mesa 20.3.4) | fails | fails | too old (no `src_stride`, `MESA_PRIM_*`); one reason the tree's Mesa is replaced |

`check-graphics.py --mesa-src DIR` repeats this check against a full Mesa tree, with upstream's sentinel rule.
