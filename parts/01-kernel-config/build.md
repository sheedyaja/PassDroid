# Part 01: producing the merged config, zImage and modules

All commands run on the host (macOS here) with Docker. Nothing touches a phone.

Paths: `$PA` is the project folder (`passport-android`), `$P` is `$PA/parts/01-kernel-config`.
Quote them; the path has spaces.

## 0. Why a container and a Docker volume

- The kernel's host tools (kconfig, fixdep, modpost) are Linux programs; the container is
  Debian trixie with clang/lld 19 (`docker/Dockerfile`).
- The kernel tree must be on a **case-sensitive** filesystem. A checkout on macOS's default APFS
  collides on files such as `net/netfilter/xt_TCPMSS.c` / `xt_tcpmss.c` (git shows them as
  modified right after clone). So `upstream/passport-kernel` is only the source of the git
  objects; the build tree is a fresh clone of it inside a Docker volume (ext4 in the VM).
- The Passport release kernel is built with `LLVM=1` (`README.passport.md` in the kernel repo),
  and so are the out-of-tree modules. Use `LLVM=1` for every `make`, including the config
  steps: Kconfig output depends on the compiler.

## 1. One-time setup

```sh
# Kernel source (done once by part 01; read-only afterwards)
git clone --depth 1 --branch main \
    https://gitlab.com/blackberry-10-linux/Blackberry-10-Linux-Passport-Kernel \
    "$PA/upstream/passport-kernel"
# commit used: e82b94abbad06d39715a977ca63c55db3f255ffb (Linux 7.3.8)

colima start                       # or any running Docker engine
docker build -t passport-kbuild:trixie "$P/docker"
docker volume create passport-kbuild

# case-sensitive build tree inside the volume
docker run --rm -v "$PA/upstream/passport-kernel":/src:ro -v passport-kbuild:/work \
    passport-kbuild:trixie bash -c '
  git config --global --add safe.directory "*"
  rm -rf /work/linux && git clone -q --no-hardlinks /src /work/linux
  cd /work/linux && git log -1 --format=%H && git status --short | wc -l   # expect 0'
```

## 2. Checker self-test (no kernel tree needed)

```sh
python3 -I "$P/check-android-config.py" selftest
```

## 3. Merge and check

`merge-and-check.sh` runs, inside the container:

```sh
ARCH=arm LLVM=1 scripts/kconfig/merge_config.sh -O $OUT -m \
    arch/arm/configs/passport_defconfig android.config [android-optin.config]
make ARCH=arm LLVM=1 O=$OUT olddefconfig
# list fragment options Kconfig did not apply -> $OUT/not-applied.txt
check-android-config.py $OUT/.config --defconfig arch/arm/configs/passport_defconfig [--optin]
```

Run it:

```sh
docker run --rm -v "$P":/part:ro -v passport-kbuild:/work passport-kbuild:trixie \
    bash /part/merge-and-check.sh base      # -> /work/out-base/.config
docker run --rm -v "$P":/part:ro -v passport-kbuild:/work passport-kbuild:trixie \
    bash /part/merge-and-check.sh optin     # -> /work/out-optin/.config (IPv6 + USB gadget)
```

Expected: `fragment options not applied: 0` and `RESULT: PASS` for both. The `base` run must
show no `[passport_defconfig]` failures; the `optin` run is checked with `--optin`, which allows
exactly `CONFIG_IPV6` and `CONFIG_USB_SUPPORT` to differ.

Copies of the outputs of the run recorded in `REPORT.md` are in `results/`:
`merged-base.config`, `merged-optin.config`, `check-*.txt`, `selftest.txt`, and
`diffconfig-*.txt` (made with the tree's `scripts/diffconfig` against a plain
`make ARCH=arm LLVM=1 passport_defconfig`).

## 4. zImage, modules, dtbs

```sh
docker run --rm -v passport-kbuild:/work passport-kbuild:trixie bash -c '
  rm -rf /work/build-base && cp -a /work/out-base /work/build-base
  cd /work/linux
  make -j5 ARCH=arm LLVM=1 O=/work/build-base zImage modules dtbs > /work/build-base/build.log 2>&1
  echo EXIT=$?; ls -la /work/build-base/arch/arm/boot/zImage'
```

Install modules into a staging folder (for the initrd/ramdisk, part 02):

```sh
docker run --rm -v passport-kbuild:/work passport-kbuild:trixie bash -c '
  cd /work/linux
  make ARCH=arm LLVM=1 O=/work/build-base INSTALL_MOD_PATH=/work/modroot-base \
       INSTALL_MOD_STRIP=1 modules_install'
```

## 5. Out-of-tree modules (bb10_spf2, kpwr-poll, passport-usbin)

Their Makefiles take `KSRC` and `KOUT` and already use `LLVM=1`. Copy them out of `upstream/`
(read-only) into the volume and build against the tree from step 4:

```sh
docker run --rm -v "$PA/upstream/Blackberry-10-Linux-Passport/launcher/modules":/m:ro \
    -v passport-kbuild:/work passport-kbuild:trixie bash -c '
  rm -rf /work/oot && cp -a /m /work/oot
  for d in bb10_spf2 kpwr-poll passport-usbin; do
    make -C /work/oot/$d KSRC=/work/linux KOUT=/work/build-base || exit 1
  done
  ls -la /work/oot/*/*.ko'
```

## 6. Getting files out of the volume

```sh
mkdir -p /some/host/dir
docker run --rm -v passport-kbuild:/work -v /some/host/dir:/out passport-kbuild:trixie \
    cp /work/build-base/arch/arm/boot/zImage /work/oot/*/*.ko /out/
```

The upstream launcher stages a zImage, an initrd and a dtb built from
`launcher/dts` (`mk-dtb.sh`); this part does not change the dtb or initrd. Booting this kernel
is milestone M1 and needs the phone.
