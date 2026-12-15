#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""check-graphics.py: offline checks for part 05 (graphics) of passport-android.

Usage:
  check-graphics.py [--dir DIR]                 check the part's deliverables (default: this script's folder)
  check-graphics.py --mesa-src TREE             also: do the Mesa patches apply to this Mesa source tree,
                                                with upstream's "already upstream" sentinel rule
  check-graphics.py --firmware-dir DIR          also: are qcom/a330_pm4.fw and qcom/a330_pfp.fw there, with the
                                                sums in firmware.md (the files are never in this repo)
  check-graphics.py logscan LOG [LOG...]        scan saved kernel logs for GPU / SMMU / display faults
                                                (the M3 "no GPU faults over ten app launches" check); exit 1 on any
  check-graphics.py --selftest                  run the checks on the real files, then on broken copies and
                                                synthetic inputs, and fail if any check does not catch its case

Needs only Python 3 and, for --mesa-src and the selftest, the `patch` program. Touches nothing outside a
temporary directory. Never contacts a phone. A pass says nothing about a build or a phone.
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))

# Upstream patch sums (upstream/Blackberry-10-Linux-Passport @ 015cc4b, image/src/mesa/patches).
MESA_PATCHES = {
    "0001-freedreno-a3xx-split-instanced-draws.patch":
        ("e9ebfa9819fa7461ae4ff7eea8843bd18e573871972cb5b91cc2846fb37cfc89",
         "src/gallium/drivers/freedreno/a3xx/fd3_draw.c", "FD3_MAX_INSTANCES"),
    "0002-freedreno-a3xx-wfi-before-indirect-const-load.patch":
        ("75b0fda2c2a75505571be37e5b2542c5f34e49c49b010fba4c69959292326317",
         "src/gallium/drivers/freedreno/a3xx/fd3_emit.c", "mesa!44653"),
}
MESA_TAG = "refs/tags/mesa-26.2.7"
MINIGBM_PATCH_COUNT = 14  # GloDroid 0001-0013 + our 0014 (videofix/README.md)

# linux-firmware, 2026-12-10 (firmware.md). Names from a3xx_catalog.c, chip 0x03000512.
FIRMWARE = {
    "qcom/a330_pm4.fw": "2057bff39ad2ab0b4d4ad755c52bf9d0c139293aa823bde992094ce27304b000",
    "qcom/a330_pfp.fw": "e4ee76b287961f56e6a606ed5baf7127d9fd9a0d421b516af32fa655f1fdb5de",
}

# Panel: 1440x1440, 4.5-inch diagonal.
PANEL_PX, PANEL_DIAG_IN = 1440, 4.5
DENSITY_BUCKETS = {120, 160, 213, 240, 280, 320, 340, 360, 400, 420, 440, 480, 560, 640}

REQUIRED_FILES = [
    "DESIGN.md", "REPORT.md", "manifest-graphics.xml", "BoardConfigGraphics.mk", "device-graphics.mk",
    "firmware.md", "screen-off.md", "kernel-requests.md", "mesa-patches/README.md", "minigbm-patches/README.md",
    "minigbm-patches/SHA256SUMS", "init/init.passport.graphics.rc",
    "init/android.hardware.graphics.allocator@4.0-service.minigbm_gd.rc",
    "vintf/android.hardware.graphics.allocator@4.0.xml", "vintf/android.hardware.graphics.mapper@4.0.xml",
    "vintf/android.hardware.graphics.composer@2.4.xml", "sepolicy/file_contexts",
    "overlay/frameworks/base/packages/SettingsProvider/res/values/defaults.xml",
]

REQUIRED_PACKAGES = [
    "libEGL_mesa", "libGLESv1_CM_mesa", "libGLESv2_mesa", "libgallium_dri", "libgbm_mesa", "dri_gbm",
    "android.hardware.graphics.allocator@4.0-service.minigbm_gd",
    "android.hardware.graphics.mapper@4.0-impl.minigbm_gd", "libminigbm_gralloc_gd", "libgbm_mesa_wrapper",
    "android.hardware.graphics.composer@2.4-impl", "android.hardware.graphics.composer@2.4-service",
    "hwcomposer.drm",
]

REQUIRED_PROPS = {
    "ro.hardware.egl": "mesa",
    "ro.hardware.hwcomposer": "drm",
    "ro.opengles.version": "196608",
    "vendor.gralloc.minigbm.backend": "gbm_mesa",
    "ro.hwui.use_vulkan": "false",
    "debug.hwui.renderer": "skiagl",
}

VINTF_EXPECT = {
    "android.hardware.graphics.allocator@4.0.xml": ("android.hardware.graphics.allocator", "4.0", "hwbinder"),
    "android.hardware.graphics.mapper@4.0.xml": ("android.hardware.graphics.mapper", "4.0", "passthrough"),
    "android.hardware.graphics.composer@2.4.xml": ("android.hardware.graphics.composer", "2.4", "hwbinder"),
}

# Kernel log signatures (strings from upstream/passport-kernel, 7.3.8 + Passport commits).
LOG_PATTERNS = [
    ("gpu hang", r"hangcheck detected gpu lockup"),
    ("gpu hang", r"hangcheck recover!"),
    ("gpu hang", r"gpu hw init failed"),
    ("gpu fault", r"\*\*\* gpu fault:"),
    ("gpu fault", r"\*\*\* fault: iova="),
    ("smmu fault", r"Unhandled context fault"),
    ("gpu firmware", r"failed to load a330_(pm4|pfp)\.fw"),
    ("display", r"pp done time out"),
    ("display", r"cmd dma tx failed"),
    ("display", r"wait for video done timed out"),
]

BLOB_EXT = (".fw", ".mbn", ".mdt", ".bin", ".b00", ".b01", ".b02", ".hcd", ".img", ".ko", ".so")


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


class Result:
    def __init__(self):
        self.fails = []
        self.passes = 0

    def ok(self, cond, name, detail=""):
        if cond:
            self.passes += 1
        else:
            self.fails.append(name + (": " + detail if detail else ""))
        return cond


def parse_make(path, graphics_dir):
    """Tiny make reader: VAR :=/?=/= value and VAR += value, with \\ continuations and # comments.
    Returns {var: [words]}. $(PASSPORT_GRAPHICS_DIR) is replaced by graphics_dir; other $(...) are kept."""
    with open(path) as f:
        text = f.read()
    text = re.sub(r"\\\n", " ", text)
    out = {}
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        m = re.match(r"^([A-Za-z0-9_.]+)\s*(:=|\?=|\+=|=)\s*(.*)$", line)
        if not m:
            continue
        var, op, val = m.groups()
        val = val.replace("$(PASSPORT_GRAPHICS_DIR)", graphics_dir)
        words = val.split()
        if op == "+=":
            out.setdefault(var, []).extend(words)
        elif op == "?=" and var in out:
            continue
        else:
            out[var] = words
    return out


def check_files(d, r):
    for f in REQUIRED_FILES:
        r.ok(os.path.isfile(os.path.join(d, f)), "file present", f)


def check_no_blobs(d, r):
    for root, _dirs, files in os.walk(d):
        if "__pycache__" in root:
            continue
        for fn in files:
            p = os.path.join(root, fn)
            rel = os.path.relpath(p, d)
            r.ok(not fn.lower().endswith(BLOB_EXT), "no firmware or binary files in the part", rel)
            with open(p, "rb") as f:
                head = f.read(65536)
            r.ok(b"\0" not in head, "no binary content in the part", rel)


def check_patches(d, r):
    pd = os.path.join(d, "mesa-patches")
    present = sorted(f for f in os.listdir(pd) if f.endswith(".patch")) if os.path.isdir(pd) else []
    r.ok(present == sorted(MESA_PATCHES), "mesa-patches holds exactly the two upstream patches", str(present))
    for name, (want, _f, _s) in MESA_PATCHES.items():
        p = os.path.join(pd, name)
        if os.path.isfile(p):
            r.ok(sha256(p) == want, "mesa patch identical to upstream", name)
    readme = os.path.join(pd, "README.md")
    if os.path.isfile(readme):
        txt = open(readme).read()
        r.ok("26.2.7" in txt, "mesa-patches/README.md names the target Mesa 26.2.7")
    md = os.path.join(d, "minigbm-patches")
    mp = sorted(f for f in os.listdir(md) if f.endswith(".patch")) if os.path.isdir(md) else []
    r.ok(len(mp) == MINIGBM_PATCH_COUNT, "minigbm-patches holds the 13 GloDroid patches and 0014 (video stride)", str(len(mp)))
    r.ok("0014-gbm_mesa-align-stride-of-spoofed-formats.patch" in mp, "minigbm 0014 video stride fix present")
    sums = os.path.join(md, "SHA256SUMS")
    if os.path.isfile(sums):
        listed = {}
        for line in open(sums):
            if line.strip():
                h, n = line.split()
                listed[n] = h
        r.ok(sorted(listed) == mp, "minigbm SHA256SUMS lists every patch")
        for n in mp:
            r.ok(listed.get(n) == sha256(os.path.join(md, n)), "minigbm patch matches SHA256SUMS", n)


def check_manifest(d, r, board):
    p = os.path.join(d, "manifest-graphics.xml")
    try:
        root = ET.parse(p).getroot()
    except (ET.ParseError, OSError) as e:
        r.ok(False, "manifest parses", str(e))
        return
    text = open(p).read()
    projects = root.findall("project")
    removed = {e.get("name") for e in root.findall("remove-project")}
    remotes = {e.get("name") for e in root.findall("remote")} | {"aosp", "github"}
    paths = [e.get("path") for e in projects]
    r.ok(len(paths) == len(set(paths)), "manifest: no path twice")
    for e in projects:
        n = e.get("path")
        r.ok(bool(e.get("revision")), "manifest: project has a pinned revision", n)
        r.ok(e.get("remote") in remotes, "manifest: project remote is defined", n)
        rev = e.get("revision") or ""
        key = rev.split("/")[-1][:12]
        r.ok(key in text.split("-->", 1)[0], "manifest: revision listed in the status header", n)
    r.ok("platform/external/mesa3d" in removed, "manifest removes AOSP mesa3d (module names)")
    by_path = {e.get("path"): e for e in projects}
    mesa = by_path.get(" ".join(board.get("BOARD_MESA3D_SRC_DIR", [])))
    r.ok(mesa is not None, "manifest has a project at BOARD_MESA3D_SRC_DIR")
    if mesa is not None:
        r.ok(mesa.get("revision") == MESA_TAG, "Mesa pinned to the tag the patches target", mesa.get("revision"))
    r.ok(by_path.get(" ".join(board.get("BOARD_MINIGBM_SRC_DIR", []))) is not None,
         "manifest has a project at BOARD_MINIGBM_SRC_DIR")
    r.ok(any(e.get("name", "").startswith("aospext") for e in projects), "manifest has aospext")
    for name in removed:
        if name == "platform/external/mesa3d":
            continue
        r.ok(any(e.get("name") == name for e in projects), "manifest: removed project is re-added", name)


def check_board(d, r, board, gdir):
    r.ok(board.get("BOARD_MESA3D_GALLIUM_DRIVERS") == ["freedreno"], "Gallium driver is freedreno only",
         str(board.get("BOARD_MESA3D_GALLIUM_DRIVERS")))
    r.ok(board.get("BOARD_MESA3D_VULKAN_DRIVERS", []) == [], "no Vulkan driver")
    r.ok(board.get("BOARD_MESA3D_BUILD_LIBGBM") == ["true"], "libgbm built (gbm_mesa backend needs it)")
    r.ok("BOARD_MESA3D_USES_MESON_BUILD" not in board,
         "BOARD_MESA3D_USES_MESON_BUILD unset (Mesa's own android/Android.mk stays inert)")
    r.ok(board.get("BOARD_BUILD_AOSPEXT_MESA3D") == ["true"], "aospext builds Mesa")
    r.ok(board.get("BOARD_BUILD_AOSPEXT_MINIGBM") == ["true"], "aospext builds minigbm")
    r.ok(board.get("BOARD_BUILD_AOSPEXT_DRMHWCOMPOSER", []) == [], "no second drm_hwcomposer")
    for var, sub in (("BOARD_MESA3D_PATCHES_DIRS", "mesa-patches"), ("BOARD_MINIGBM_PATCHES_DIRS", "minigbm-patches")):
        v = board.get(var, [])
        r.ok(v == [gdir + "/" + sub], var + " points at this part's folder", str(v))
    for f in board.get("DEVICE_MANIFEST_FILE", []):
        r.ok(f.startswith(gdir + "/") and os.path.isfile(os.path.join(d, f[len(gdir) + 1:])),
             "DEVICE_MANIFEST_FILE exists in the part", f)
    for f in board.get("BOARD_VENDOR_SEPOLICY_DIRS", []):
        r.ok(f.startswith(gdir + "/") and os.path.isdir(os.path.join(d, f[len(gdir) + 1:])),
             "sepolicy dir exists in the part", f)


def check_device(d, r, dev, gdir):
    pk = dev.get("PRODUCT_PACKAGES", [])
    for p in REQUIRED_PACKAGES:
        r.ok(p in pk, "package listed", p)
    r.ok(not any("vulkan" in p.lower() for p in pk), "no Vulkan package")
    r.ok("libglapi" not in pk, "no libglapi (Mesa >= 25 has none)")
    props = {}
    dup = []
    for w in dev.get("PRODUCT_VENDOR_PROPERTIES", []) + dev.get("PRODUCT_PROPERTY_OVERRIDES", []):
        if "=" not in w:
            r.ok(False, "property word has key=value", w)
            continue
        k, v = w.split("=", 1)
        if k in props:
            dup.append(k)
        props[k] = v
    r.ok(not dup, "no property set twice", ",".join(dup))
    for k, v in REQUIRED_PROPS.items():
        r.ok(props.get(k) == v, "property " + k, "%s (want %s)" % (props.get(k), v))
    ppi = PANEL_PX / (PANEL_DIAG_IN / 2 ** 0.5)
    try:
        dens = int(props.get("ro.sf.lcd_density", "0"))
    except ValueError:
        dens = 0
    r.ok(dens in DENSITY_BUCKETS, "density is a standard bucket", str(dens))
    r.ok(0.9 * ppi <= dens <= 1.1 * ppi, "density within 10%% of the panel's %.1f ppi" % ppi, str(dens))
    # Copies: sources in this part must exist; firmware destinations must be the kernel's names.
    copies = dev.get("PRODUCT_COPY_FILES", [])
    for c in copies:
        if c.startswith("$(foreach"):
            continue
        src = c.split(":", 1)[0]
        if src.startswith(gdir + "/"):
            r.ok(os.path.isfile(os.path.join(d, src[len(gdir) + 1:])), "copied file exists in the part", src)
    fw = dev.get("PASSPORT_GPU_FIRMWARE", [])
    r.ok(sorted(fw) == sorted(FIRMWARE), "firmware names are the kernel's", str(fw))
    r.ok(any(gdir + "/overlay" == w for w in dev.get("DEVICE_PACKAGE_OVERLAYS", [])), "screen-off overlay included")


def check_xml_and_policy(d, r):
    for fn, (name, ver, transport) in VINTF_EXPECT.items():
        p = os.path.join(d, "vintf", fn)
        try:
            root = ET.parse(p).getroot()
        except (ET.ParseError, OSError) as e:
            r.ok(False, "vintf parses", fn + " " + str(e))
            continue
        hal = root.find("hal")
        r.ok(hal is not None and hal.findtext("name") == name and hal.findtext("version") == ver
             and hal.findtext("transport") == transport, "vintf fragment matches its HAL", fn)
    ov = os.path.join(d, "overlay/frameworks/base/packages/SettingsProvider/res/values/defaults.xml")
    try:
        root = ET.parse(ov).getroot()
        names = {e.get("name"): (e.text or "").strip() for e in root}
        r.ok(names.get("def_screen_off_timeout") == "2147483647", "overlay: longest screen-off timeout")
        r.ok(names.get("def_lockscreen_disabled") == "true", "overlay: no lock screen")
    except (ET.ParseError, OSError) as e:
        r.ok(False, "overlay parses", str(e))
    fc = os.path.join(d, "sepolicy/file_contexts")
    if os.path.isfile(fc):
        for i, line in enumerate(open(fc), 1):
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            parts = s.split()
            good = len(parts) == 2 and re.match(r"^u:object_r:[a-z0-9_]+:s0$", parts[1]) is not None
            try:
                re.compile(parts[0])
            except re.error:
                good = False
            r.ok(good, "file_contexts line well-formed", "line %d" % i)
    rc = os.path.join(d, "init/android.hardware.graphics.allocator@4.0-service.minigbm_gd.rc")
    if os.path.isfile(rc):
        r.ok("/vendor/bin/hw/android.hardware.graphics.allocator@4.0-service.minigbm_gd" in open(rc).read(),
             "allocator rc starts the packaged binary")
    fwmd = os.path.join(d, "firmware.md")
    if os.path.isfile(fwmd):
        t = open(fwmd).read()
        for n, h in FIRMWARE.items():
            r.ok(h in t and n in t, "firmware.md lists name and sum", n)


def check_part(d, graphics_dir="device/blackberry/passport/graphics"):
    r = Result()
    check_files(d, r)
    check_no_blobs(d, r)
    check_patches(d, r)
    board = parse_make(os.path.join(d, "BoardConfigGraphics.mk"), graphics_dir) \
        if os.path.isfile(os.path.join(d, "BoardConfigGraphics.mk")) else {}
    dev = parse_make(os.path.join(d, "device-graphics.mk"), graphics_dir) \
        if os.path.isfile(os.path.join(d, "device-graphics.mk")) else {}
    check_manifest(d, r, board)
    check_board(d, r, board, graphics_dir)
    check_device(d, r, dev, graphics_dir)
    check_xml_and_policy(d, r)
    return r


def check_patch_tree(tree, patches):
    """patches: [(patch_path, file_rel, sentinel)]. Upstream's rule (build-armhf.sh fix()): a sentinel in the file
    means the fix is already upstream. Here that is a failure, because aospext would apply it again with -f.
    Otherwise the patch must apply cleanly (dry run, no fuzz forced). Patches are tried in order on a scratch
    copy so later patches see earlier ones. Returns [(name, status)] with status 'applies', 'already upstream',
    'does not apply' or 'missing file'."""
    out = []
    with tempfile.TemporaryDirectory() as tmp:
        for patch, rel, sentinel in patches:
            src = os.path.join(tree, rel)
            dst = os.path.join(tmp, rel)
            if os.path.isfile(src) and not os.path.isfile(dst):
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copy(src, dst)
        # every file any patch touches
        for patch, _rel, _s in patches:
            for m in re.finditer(r"^\+\+\+ b/(\S+)", open(patch).read(), re.M):
                rel = m.group(1)
                src, dst = os.path.join(tree, rel), os.path.join(tmp, rel)
                if os.path.isfile(src) and not os.path.isfile(dst):
                    os.makedirs(os.path.dirname(dst), exist_ok=True)
                    shutil.copy(src, dst)
        for patch, rel, sentinel in patches:
            name = os.path.basename(patch)
            f = os.path.join(tmp, rel)
            if not os.path.isfile(f):
                out.append((name, "missing file"))
                continue
            if sentinel in open(f, errors="replace").read():
                out.append((name, "already upstream"))
                continue
            p = subprocess.run(["patch", "-p1", "-s", "-F0", "-N", "-i", patch], cwd=tmp,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            out.append((name, "applies" if p.returncode == 0 else "does not apply"))
    return out


def check_mesa_src(d, tree, r):
    pl = [(os.path.join(d, "mesa-patches", n), f, s) for n, (_h, f, s) in sorted(MESA_PATCHES.items())]
    for name, status in check_patch_tree(tree, pl):
        print("  mesa %s: %s" % (name, status))
        r.ok(status == "applies", "mesa patch applies to " + tree, name + ": " + status)


def check_firmware_dir(fwdir, r):
    for n, h in FIRMWARE.items():
        p = os.path.join(fwdir, n)
        if r.ok(os.path.isfile(p), "firmware present", p):
            r.ok(sha256(p) == h, "firmware sum matches firmware.md", n)


def logscan(paths):
    hits = []
    for p in paths:
        with open(p, errors="replace") as f:
            for i, line in enumerate(f, 1):
                for cat, pat in LOG_PATTERNS:
                    if re.search(pat, line):
                        hits.append((p, i, cat, line.rstrip()))
                        break
    return hits


def report(r, title):
    print("%s: %d passed, %d failed" % (title, r.passes, len(r.fails)))
    for f in r.fails:
        print("  FAIL " + f)
    return not r.fails


# ---------------------------------------------------------------------------------------------------- selftest
def selftest():
    failures = []

    def expect(cond, what):
        print("  %s %s" % ("ok  " if cond else "FAIL", what))
        if not cond:
            failures.append(what)

    print("selftest 1: the real part passes")
    r = check_part(HERE)
    expect(not r.fails, "real files pass (%d checks)%s" % (r.passes, "" if not r.fails else ": " + "; ".join(r.fails)))

    print("selftest 2: broken copies are caught")
    mutations = [
        ("Vulkan package added", "device-graphics.mk", "    hwcomposer.drm\n", "    hwcomposer.drm \\\n    vulkan.freedreno\n",
         "no Vulkan package"),
        ("property set twice", "device-graphics.mk", "    ro.hardware.egl=mesa \\\n",
         "    ro.hardware.egl=mesa \\\n    ro.hardware.egl=swiftshader \\\n", "no property set twice"),
        ("density off-bucket", "device-graphics.mk", "ro.sf.lcd_density=480", "ro.sf.lcd_density=450",
         "density is a standard bucket"),
        ("density far from panel", "device-graphics.mk", "ro.sf.lcd_density=480", "ro.sf.lcd_density=320",
         "density within 10%"),
        ("gralloc backend auto", "device-graphics.mk", "vendor.gralloc.minigbm.backend=gbm_mesa",
         "vendor.gralloc.minigbm.backend=auto", "property vendor.gralloc.minigbm.backend"),
        ("Mesa meson build switched on", "BoardConfigGraphics.mk", "BOARD_BUILD_AOSPEXT_MESA3D := true\n",
         "BOARD_BUILD_AOSPEXT_MESA3D := true\nBOARD_MESA3D_USES_MESON_BUILD := true\n",
         "BOARD_MESA3D_USES_MESON_BUILD unset"),
        ("extra Gallium driver", "BoardConfigGraphics.mk", "BOARD_MESA3D_GALLIUM_DRIVERS := freedreno",
         "BOARD_MESA3D_GALLIUM_DRIVERS := freedreno swrast", "Gallium driver is freedreno only"),
        ("Vulkan driver", "BoardConfigGraphics.mk", "BOARD_MESA3D_VULKAN_DRIVERS :=",
         "BOARD_MESA3D_VULKAN_DRIVERS := freedreno", "no Vulkan driver"),
        ("Mesa moved off the patched tag", "manifest-graphics.xml", 'revision="refs/tags/mesa-26.2.7"',
         'revision="refs/tags/mesa-26.3.2"', "Mesa pinned to the tag"),
        ("unpinned project", "manifest-graphics.xml", 'revision="8c3075ffb6005b1c317e69d4da4071dc2403e0f9"', "",
         "pinned revision"),
        ("libdrm removed but not re-added", "manifest-graphics.xml",
         '<project path="external/libdrm" name="platform/external/libdrm"',
         '<project path="external/libdrm" name="platform/external/libdrm-other"', "removed project is re-added"),
        ("manifest not XML", "manifest-graphics.xml", "</manifest>", "", "manifest parses"),
        ("wrong firmware name", "device-graphics.mk", "qcom/a330_pfp.fw\n", "qcom/a330_pfp.bin\n",
         "firmware names are the kernel's"),
        ("vintf version wrong", "vintf/android.hardware.graphics.composer@2.4.xml", "<version>2.4</version>",
         "<version>2.1</version>", "vintf fragment matches"),
        ("bad sepolicy label", "sepolicy/file_contexts", "u:object_r:gpu_device:s0", "gpu_device",
         "file_contexts line well-formed"),
        ("overlay timeout short", "overlay/frameworks/base/packages/SettingsProvider/res/values/defaults.xml",
         ">2147483647<", ">60000<", "longest screen-off timeout"),
    ]
    for what, rel, old, new, want in mutations:
        with tempfile.TemporaryDirectory() as tmp:
            dst = os.path.join(tmp, "p")
            shutil.copytree(HERE, dst, ignore=shutil.ignore_patterns("__pycache__"))
            f = os.path.join(dst, rel)
            t = open(f).read()
            if old not in t:
                expect(False, "%s: mutation target not found in %s" % (what, rel))
                continue
            open(f, "w").write(t.replace(old, new, 1))
            r = check_part(dst)
            expect(any(want in x for x in r.fails), "%s -> '%s' fails" % (what, want))

    file_mutations = [
        ("firmware file dropped in", "qcom/a330_pm4.fw", b"\x00\x01fake", "no firmware or binary files"),
        ("patch edited", "mesa-patches/0002-freedreno-a3xx-wfi-before-indirect-const-load.patch", None,
         "mesa patch identical to upstream"),
        ("minigbm patch removed", "minigbm-patches/0007-minigbm-Add-gbm_mesa-backend.patch", "DELETE",
         "minigbm-patches holds the 13"),
        ("report missing", "REPORT.md", "DELETE", "file present"),
    ]
    for what, rel, content, want in file_mutations:
        with tempfile.TemporaryDirectory() as tmp:
            dst = os.path.join(tmp, "p")
            shutil.copytree(HERE, dst, ignore=shutil.ignore_patterns("__pycache__"))
            f = os.path.join(dst, rel)
            if content == "DELETE":
                if os.path.exists(f):
                    os.remove(f)
            elif content is None:
                with open(f, "a") as fh:
                    fh.write("\n")
            else:
                os.makedirs(os.path.dirname(f), exist_ok=True)
                open(f, "wb").write(content)
            r = check_part(dst)
            expect(any(want in x for x in r.fails), "%s -> '%s' fails" % (what, want))

    print("selftest 3: patch rule (synthetic tree; needs the patch program)")
    if shutil.which("patch") is None:
        expect(False, "the patch program is missing; cannot test the Mesa patch rule")
    else:
        with tempfile.TemporaryDirectory() as tmp:
            os.makedirs(os.path.join(tmp, "t/src"))
            base = "".join("line %d\n" % i for i in range(1, 11))
            open(os.path.join(tmp, "t/src/f.c"), "w").write(base)
            pt = os.path.join(tmp, "fix.patch")
            open(pt, "w").write("--- a/src/f.c\n+++ b/src/f.c\n@@ -4,3 +4,4 @@\n line 4\n line 5\n+SENTINEL\n line 6\n")
            res = check_patch_tree(os.path.join(tmp, "t"), [(pt, "src/f.c", "SENTINEL")])
            expect(res == [("fix.patch", "applies")], "clean tree: applies (%s)" % res)
            open(os.path.join(tmp, "t/src/f.c"), "w").write(base.replace("line 5\n", "line 5\nSENTINEL\n"))
            res = check_patch_tree(os.path.join(tmp, "t"), [(pt, "src/f.c", "SENTINEL")])
            expect(res == [("fix.patch", "already upstream")], "fixed tree: already upstream (%s)" % res)
            open(os.path.join(tmp, "t/src/f.c"), "w").write(base.replace("line 5\n", "changed 5\n"))
            res = check_patch_tree(os.path.join(tmp, "t"), [(pt, "src/f.c", "SENTINEL")])
            expect(res == [("fix.patch", "does not apply")], "changed tree: does not apply (%s)" % res)
            res = check_patch_tree(os.path.join(tmp, "empty"), [(pt, "src/f.c", "SENTINEL")])
            expect(res == [("fix.patch", "missing file")], "no tree: missing file (%s)" % res)
            open(os.path.join(tmp, "t/src/f.c"), "w").write(base)
            fw = os.path.join(tmp, "fw")
            r = Result()
            check_firmware_dir(fw, r)
            expect(len(r.fails) == 2, "firmware dir missing: both files reported")
            os.makedirs(os.path.join(fw, "qcom"))
            for n in FIRMWARE:
                open(os.path.join(fw, n), "wb").write(b"not the microcode")
            r = Result()
            check_firmware_dir(fw, r)
            expect(sum("sum matches" in x for x in r.fails) == 2, "firmware with wrong content: both sums fail")

    print("selftest 4: logscan")
    with tempfile.TemporaryDirectory() as tmp:
        clean = os.path.join(tmp, "clean.txt")
        open(clean, "w").write(
            "[    5.1] msm_dpu: bound fd900000.mdss\n[   40.2] msm fd900000.mdss: loaded qcom/a330_pm4.fw\n"
            "[   41.0] init: starting service 'surfaceflinger'\n")
        expect(logscan([clean]) == [], "clean log: no hits")
        dirty = os.path.join(tmp, "dirty.txt")
        open(dirty, "w").write(
            "[  100.0] msm fd900000.mdss: [drm:recover_worker] *ERROR* 3.3.0.2: hangcheck detected gpu lockup rb 0!\n"
            "[  100.1] msm fd900000.mdss: 3.3.0.2: hangcheck recover!\n"
            "[  101.0] *** gpu fault: iova=0000000001234000 flags=1 (0,0,0,0)\n"
            "[  102.0] qcom-iommu fdb18000.iommu: Unhandled context fault: fsr=0x402, iova=0x0\n"
            "[  103.0] msm fd900000.mdss: failed to load a330_pfp.fw: -2\n"
            "[  104.0] [drm:mdp5_crtc_wait_for_pp_done] *ERROR* pp done time out, lm=0\n"
            "[  105.0] dsi_cmds2buf_tx: cmd dma tx failed, type=0x39, data0=0x2c, len=4, ret=-110\n")
        cats = [h[2] for h in logscan([dirty])]
        expect(cats == ["gpu hang", "gpu hang", "gpu fault", "smmu fault", "gpu firmware", "display", "display"],
               "dirty log: every line found with its category (%s)" % cats)

    print("selftest: %s" % ("PASSED" if not failures else "FAILED (%d)" % len(failures)))
    return 0 if not failures else 1


def main(argv):
    if argv[:1] == ["--selftest"]:
        return selftest()
    if argv[:1] == ["logscan"]:
        if len(argv) < 2:
            print("usage: check-graphics.py logscan LOG [LOG...]")
            return 2
        hits = logscan(argv[1:])
        for p, i, cat, line in hits:
            print("%s:%d [%s] %s" % (p, i, cat, line))
        counts = {}
        for h in hits:
            counts[h[2]] = counts.get(h[2], 0) + 1
        print("logscan: %d hit(s)%s" % (len(hits), "" if not hits else " " + str(counts)))
        return 1 if hits else 0
    d, mesa, fw = HERE, None, None
    it = iter(argv)
    for a in it:
        if a == "--dir":
            d = next(it)
        elif a == "--mesa-src":
            mesa = next(it)
        elif a == "--firmware-dir":
            fw = next(it)
        else:
            print(__doc__)
            return 2
    r = check_part(d)
    if mesa:
        check_mesa_src(d, mesa, r)
    if fw:
        check_firmware_dir(fw, r)
    return 0 if report(r, "check-graphics") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
