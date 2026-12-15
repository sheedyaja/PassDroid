#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Check a merged Passport kernel .config against what Android 12L needs.

Usage:
  check-android-config.py CONFIG [--defconfig PASSPORT_DEFCONFIG] [--optin | --ipv6] [--quiet]
  check-android-config.py selftest

CONFIG               a full .config produced by merge_config.sh + `make ARCH=arm olddefconfig`
--defconfig FILE     also fail if any option set explicitly in FILE (passport_defconfig) has a
                     different value in CONFIG. Debian boots on the same kernel (milestone M1).
                     With --optin, CONFIG_IPV6 and CONFIG_USB_SUPPORT are allowed to differ.
--optin              also require android-optin.config (IPv6, USB gadget)

Exit status: 0 all required options present, 1 something missing/wrong, 2 usage or I/O error.

Value codes in the tables below:
  "y"    must be built in
  "ym"   built in or module
  "n"    must be unset ("# CONFIG_X is not set" or absent)
  "ge:N" an integer value of at least N
  '"..."' an exact string value, quotes included, as it appears in .config

Sources (AOSP kernel/configs main@bd79f38): s/android-5.10/android-base.config,
s/android-5.10/android-recommended.config, c/android-6.12/android-base.config and the
CONFIG_ARM group of android-base-conditional.xml. Options that do not exist in Linux 7.3.8 or
that would change a passport_defconfig value are listed in options-not-in-7.3.md, not here.
"""

import contextlib
import io
import os
import re
import sys
import tempfile

# (option, value, group). Group is printed with failures so the reader knows why it matters.
REQUIRED = [
    # Binder
    ("ANDROID_BINDER_IPC", "y", "binder"),
    ("ANDROID_BINDERFS", "y", "binder"),
    ("ANDROID_BINDER_DEVICES", '"binder,hwbinder,vndbinder"', "binder"),
    # SELinux, audit
    ("AUDIT", "y", "selinux"),
    ("SECURITY", "y", "selinux"),
    ("SECURITY_NETWORK", "y", "selinux"),
    ("SECURITY_SELINUX", "y", "selinux"),
    ("SECURITY_SELINUX_DEVELOP", "y", "selinux"),
    ("DEFAULT_SECURITY_SELINUX", "y", "selinux"),
    # BPF
    ("BPF_SYSCALL", "y", "bpf"),
    ("BPF_JIT", "y", "bpf"),
    ("BPF_JIT_ALWAYS_ON", "n", "bpf"),  # arm32 JIT has no atomics (2026-12-11)
    ("CGROUP_BPF", "y", "bpf"),
    ("BPF_EVENTS", "y", "bpf"),
    # Cgroups
    ("CGROUPS", "y", "cgroups"),
    ("CGROUP_SCHED", "y", "cgroups"),
    ("FAIR_GROUP_SCHED", "y", "cgroups"),
    ("RT_GROUP_SCHED", "n", "cgroups"),
    ("CGROUP_CPUACCT", "y", "cgroups"),
    ("CGROUP_FREEZER", "y", "cgroups"),
    ("CPUSETS", "y", "cgroups"),
    ("CPUSETS_V1", "y", "cgroups"),
    ("MEMCG_V1", "y", "cgroups"),
    ("BLK_CGROUP", "y", "cgroups"),
    ("MEMCG", "y", "cgroups"),
    ("CGROUP_PIDS", "y", "cgroups"),
    ("UCLAMP_TASK", "y", "cgroups"),
    ("UCLAMP_TASK_GROUP", "y", "cgroups"),
    # PSI
    ("PSI", "y", "psi"),
    # Memory, process accounting, core syscalls
    ("SHMEM", "y", "memory"),
    ("TMPFS", "y", "memory"),
    ("MEMFD_CREATE", "y", "memory"),
    ("ADVISE_SYSCALLS", "y", "memory"),
    ("CROSS_MEMORY_ATTACH", "y", "memory"),
    ("MEMBARRIER", "y", "memory"),
    ("AIO", "y", "memory"),
    ("EPOLL", "y", "memory"),
    ("EVENTFD", "y", "memory"),
    ("SIGNALFD", "y", "memory"),
    ("TIMERFD", "y", "memory"),
    ("FUTEX", "y", "memory"),
    ("INOTIFY_USER", "y", "memory"),
    ("FILE_LOCKING", "y", "memory"),
    ("POSIX_TIMERS", "y", "memory"),
    ("MULTIUSER", "y", "memory"),
    ("SECCOMP", "y", "memory"),
    ("SECCOMP_FILTER", "y", "memory"),
    ("NAMESPACES", "y", "memory"),
    ("TASKSTATS", "y", "memory"),
    ("TASK_XACCT", "y", "memory"),
    ("TASK_IO_ACCOUNTING", "y", "memory"),
    ("TASK_DELAY_ACCT", "y", "memory"),
    ("SUSPEND", "y", "memory"),
    ("PM_WAKELOCKS", "y", "memory"),
    ("CPU_FREQ", "y", "memory"),
    ("CPU_FREQ_STAT", "y", "memory"),
    ("HIGH_RES_TIMERS", "y", "memory"),
    ("RTC_CLASS", "y", "memory"),
    ("MODULES", "y", "memory"),
    ("MODULE_UNLOAD", "y", "memory"),
    ("BLK_DEV_INITRD", "y", "memory"),
    ("RD_LZ4", "y", "memory"),
    ("BINFMT_ELF", "y", "memory"),
    ("BINFMT_SCRIPT", "y", "memory"),
    ("AEABI", "y", "memory"),
    ("OABI_COMPAT", "n", "memory"),
    # Networking
    ("NET", "y", "networking"),
    ("UNIX", "y", "networking"),
    ("PACKET", "y", "networking"),
    ("INET", "y", "networking"),
    ("IP_MULTICAST", "y", "networking"),
    ("IP_ADVANCED_ROUTER", "y", "networking"),
    ("IP_MULTIPLE_TABLES", "y", "networking"),
    ("NET_NS", "y", "networking"),
    ("UTS_NS", "y", "networking"),
    ("NETDEVICES", "y", "networking"),
    ("DUMMY", "y", "networking"),
    ("TUN", "y", "networking"),
    ("VETH", "y", "networking"),
    ("IFB", "y", "networking"),
    ("INET_DIAG", "y", "networking"),
    ("INET_DIAG_DESTROY", "y", "networking"),
    ("INET_UDP_DIAG", "y", "networking"),
    ("INET_ESP", "y", "networking"),
    ("NET_IPGRE_DEMUX", "y", "networking"),
    ("NET_IPVTI", "y", "networking"),
    ("NET_KEY", "y", "networking"),
    ("XFRM_USER", "y", "networking"),
    ("XFRM_MIGRATE", "y", "networking"),
    ("XFRM_STATISTICS", "y", "networking"),
    ("NET_SCHED", "y", "networking"),
    ("NET_SCH_HTB", "y", "networking"),
    ("NET_SCH_INGRESS", "y", "networking"),
    ("NET_SCH_TBF", "y", "networking"),
    ("NET_CLS_ACT", "y", "networking"),
    ("NET_CLS_BPF", "y", "networking"),
    ("NET_CLS_U32", "y", "networking"),
    ("NET_CLS_MATCHALL", "y", "networking"),
    ("NET_EMATCH", "y", "networking"),
    ("NET_EMATCH_U32", "y", "networking"),
    ("NET_ACT_POLICE", "y", "networking"),
    ("NET_ACT_BPF", "y", "networking"),
    ("NET_ACT_MIRRED", "y", "networking"),
    # Netfilter (IPv4; Android 12 uses iptables-legacy)
    ("NETFILTER", "y", "netfilter"),
    ("NETFILTER_ADVANCED", "y", "netfilter"),
    ("NETFILTER_XTABLES_LEGACY", "y", "netfilter"),
    ("IP_NF_IPTABLES_LEGACY", "y", "netfilter"),
    ("IP_NF_IPTABLES", "y", "netfilter"),
    ("NF_CONNTRACK", "y", "netfilter"),
    ("NF_CT_NETLINK", "y", "netfilter"),
    ("NF_NAT", "y", "netfilter"),
    ("NF_CONNTRACK_EVENTS", "y", "netfilter"),
    ("NF_CONNTRACK_SECMARK", "y", "netfilter"),
    ("NF_CONNTRACK_AMANDA", "y", "netfilter"),
    ("NF_CONNTRACK_FTP", "y", "netfilter"),
    ("NF_CONNTRACK_H323", "y", "netfilter"),
    ("NF_CONNTRACK_IRC", "y", "netfilter"),
    ("NF_CONNTRACK_NETBIOS_NS", "y", "netfilter"),
    ("NF_CONNTRACK_PPTP", "y", "netfilter"),
    ("NF_CONNTRACK_SANE", "y", "netfilter"),
    ("NF_CONNTRACK_TFTP", "y", "netfilter"),
    ("NF_CT_PROTO_SCTP", "y", "netfilter"),
    ("NF_SOCKET_IPV4", "y", "netfilter"),
] + [("NETFILTER_XT_MATCH_" + m, "y", "netfilter") for m in (
    "BPF", "COMMENT", "CONNLIMIT", "CONNMARK", "CONNTRACK", "HASHLIMIT", "HELPER", "IPRANGE",
    "LENGTH", "LIMIT", "MAC", "MARK", "OWNER", "PKTTYPE", "POLICY", "QUOTA", "SOCKET", "STATE",
    "STATISTIC", "STRING", "TIME", "U32")
] + [("NETFILTER_XT_TARGET_" + t, "y", "netfilter") for t in (
    "CLASSIFY", "CONNMARK", "CONNSECMARK", "CT", "IDLETIMER", "MARK", "NFLOG", "NFQUEUE",
    "SECMARK", "TCPMSS", "TPROXY", "TRACE")
] + [("IP_NF_" + t, "y", "netfilter") for t in (
    "FILTER", "MANGLE", "RAW", "SECURITY", "NAT", "TARGET_MASQUERADE", "TARGET_NETMAP",
    "TARGET_REDIRECT", "TARGET_REJECT", "MATCH_ECN", "MATCH_RPFILTER", "MATCH_TTL",
    "ARPTABLES", "ARPFILTER", "ARP_MANGLE")
] + [
    # Filesystems
    ("EXT4_FS", "y", "filesystems"),
    ("EXT4_FS_POSIX_ACL", "y", "filesystems"),
    ("EXT4_FS_SECURITY", "y", "filesystems"),
    ("TMPFS_POSIX_ACL", "y", "filesystems"),
    ("FUSE_FS", "y", "filesystems"),
    ("VFAT_FS", "y", "filesystems"),
    ("PROC_FS", "y", "filesystems"),
    ("SYSFS", "y", "filesystems"),
    ("DEVTMPFS", "y", "filesystems"),
    ("BLOCK", "y", "filesystems"),
    ("BLK_DEV_LOOP", "y", "filesystems"),
    ("QUOTA", "y", "filesystems"),
    ("QUOTACTL", "y", "filesystems"),
    ("QFMT_V2", "y", "filesystems"),
    ("FS_ENCRYPTION", "y", "filesystems"),
    ("BLK_INLINE_ENCRYPTION", "y", "filesystems"),
    ("FS_ENCRYPTION_INLINE_CRYPT", "y", "filesystems"),
    ("FS_VERITY", "y", "filesystems"),
    ("MD", "y", "filesystems"),
    ("BLK_DEV_DM", "ym", "filesystems"),
    ("DM_VERITY", "ym", "filesystems"),
    ("DM_SNAPSHOT", "ym", "filesystems"),
    ("DM_CRYPT", "ym", "filesystems"),
    ("DM_UEVENT", "y", "filesystems"),
    ("CONFIGFS_FS", "y", "filesystems"),
    # Card partitions and zram (requested by part 03: MBR with extended partition, p5 and up;
    # zram swap line in fstab.passport)
    ("MMC", "y", "card"),
    ("MMC_BLOCK", "y", "card"),
    ("MMC_BLOCK_MINORS", "ge:7", "card"),
    ("PARTITION_ADVANCED", "y", "card"),
    ("MSDOS_PARTITION", "y", "card"),
    ("SWAP", "y", "card"),
    ("ZRAM", "y", "card"),
    ("ZRAM_BACKEND_LZ4", "y", "card"),
    ("ZRAM_BACKEND_LZO", "y", "card"),
    ("ZRAM_DEF_COMP_LZ4", "y", "card"),
    # Graphics buffers
    ("DMA_SHARED_BUFFER", "y", "graphics-buffers"),
    ("SYNC_FILE", "y", "graphics-buffers"),
    ("SW_SYNC", "y", "graphics-buffers"),
    ("DMABUF_HEAPS", "y", "graphics-buffers"),
    ("DMABUF_HEAPS_SYSTEM", "y", "graphics-buffers"),
    ("DMABUF_HEAPS_CMA", "y", "graphics-buffers"),
    ("UDMABUF", "y", "graphics-buffers"),
    ("TRACE_GPU_MEM", "y", "graphics-buffers"),
    ("DRM", "y", "graphics-buffers"),
    ("DRM_MSM", "y", "graphics-buffers"),
    # Input
    ("INPUT", "y", "input"),
    ("INPUT_EVDEV", "y", "input"),
    ("ANON_VMA_NAME", "y", "memory"),
    ("INPUT_UINPUT", "y", "input"),
    ("UHID", "y", "input"),
    ("HIDRAW", "y", "input"),
    ("HID_GENERIC", "y", "input"),
    # Sound core
    ("SOUND", "y", "sound"),
    ("SND", "y", "sound"),
    # Crypto
    ] + [("CRYPTO_" + c, "y", "crypto") for c in (
    "AES", "CBC", "CHACHA20POLY1305", "CMAC", "CTR", "ECB", "GCM", "HMAC", "MD5", "NULL",
    "SHA1", "SHA256", "SHA512", "XCBC")
] + [
    ("KERNEL_MODE_NEON", "y", "crypto"),
    # Debugging
    ("IKCONFIG", "y", "debugging"),
    ("IKCONFIG_PROC", "y", "debugging"),
    ("MAGIC_SYSRQ", "y", "debugging"),
    ("PSTORE", "y", "debugging"),
    ("PSTORE_CONSOLE", "y", "debugging"),
    ("PSTORE_RAM", "y", "debugging"),
    ("PSTORE_PMSG", "y", "debugging"),
    ("FTRACE", "y", "debugging"),
    ("ENABLE_DEFAULT_TRACERS", "y", "debugging"),
    ("KPROBE_EVENTS", "y", "debugging"),
    # Toolchain: AOSP base lists these; the Passport release kernel and its out-of-tree modules
    # are built with LLVM=1, so a GCC-built config is a different kernel from the one tested.
    ("CC_IS_CLANG", "y", "toolchain"),
    ("LD_IS_LLD", "y", "toolchain"),
    ("AS_IS_LLVM", "y", "toolchain"),
]

# Required only with --optin (android-optin.config). These change passport_defconfig values.
OPTIN_REQUIRED = [
    ("IPV6", "y", "ipv6"),
    ("IPV6_ROUTER_PREF", "y", "ipv6"),
    ("IPV6_ROUTE_INFO", "y", "ipv6"),
    ("IPV6_OPTIMISTIC_DAD", "y", "ipv6"),
    ("IPV6_MIP6", "y", "ipv6"),
    ("IPV6_MULTIPLE_TABLES", "y", "ipv6"),
    ("IPV6_VTI", "y", "ipv6"),
    ("XFRM_INTERFACE", "y", "ipv6"),
    ("INET6_ESP", "y", "ipv6"),
    ("INET6_IPCOMP", "y", "ipv6"),
    ("NF_SOCKET_IPV6", "y", "ipv6"),
    ("IP6_NF_IPTABLES_LEGACY", "y", "ipv6"),
    ("IP6_NF_IPTABLES", "y", "ipv6"),
    ("IP6_NF_FILTER", "y", "ipv6"),
    ("IP6_NF_MANGLE", "y", "ipv6"),
    ("IP6_NF_RAW", "y", "ipv6"),
    ("IP6_NF_MATCH_RPFILTER", "y", "ipv6"),
    ("IP6_NF_TARGET_REJECT", "y", "ipv6"),
    ("IP6_NF_NAT", "n", "ipv6"),
    ("USB_SUPPORT", "y", "usb-gadget"),
    ("USB", "y", "usb-gadget"),
    ("USB_GADGET", "y", "usb-gadget"),
    ("USB_CONFIGFS", "y", "usb-gadget"),
    ("USB_CONFIGFS_F_FS", "y", "usb-gadget"),
    ("USB_CONFIGFS_F_MIDI", "y", "usb-gadget"),
]

# passport_defconfig options android-optin.config is allowed to change.
OPTIN_CHANGES = {"IPV6", "USB_SUPPORT"}

# --ipv6 (android-ipv6.config, the user's 2026-12-10 decision): only the IPv6 rows of
# OPTIN_REQUIRED, and only CONFIG_IPV6 may differ from passport_defconfig.
IPV6_REQUIRED = [row for row in OPTIN_REQUIRED if row[2] == "ipv6"]
IPV6_CHANGES = {"IPV6"}

# AOSP options not enforced; reported as warnings only. Reason in options-not-in-7.3.md.
ADVISORY = [
    ("SYSVIPC", "n", "AOSP base wants off; passport_defconfig sets y (kept)"),
    ("MODULE_FORCE_UNLOAD", "n", "AOSP base wants off; passport_defconfig sets y (kept)"),
    ("NFS_FS", "n", "AOSP base wants off; passport_defconfig sets y (kept)"),
    ("STATIC_USERMODEHELPER", "y", "AOSP hardening; would stop Debian's kernel module autoload"),
    ("FHANDLE", "n", "AOSP base wants off; systemd (Debian) needs it"),
    ("DEVMEM", "n", "AOSP hardening, not applied"),
    ("FW_CACHE", "n", "AOSP base wants off, not applied"),
    ("HARDENED_USERCOPY", "y", "AOSP hardening, not applied"),
    ("BUG_ON_DATA_CORRUPTION", "y", "AOSP hardening, not applied"),
    ("STRICT_KERNEL_RWX", "y", "AOSP hardening (tree default)"),
    ("STRICT_MODULE_RWX", "y", "AOSP hardening (tree default)"),
    ("STACKPROTECTOR_STRONG", "y", "AOSP hardening (tree default)"),
    ("VMAP_STACK", "y", "AOSP conditional hardening (tree default)"),
    ("INIT_STACK_ALL_ZERO", "y", "AOSP conditional hardening (tree default)"),
    ("IPV6", "y", "AOSP base; see android-optin.config"),
    ("USB_GADGET", "y", "AOSP base; see android-optin.config"),
    ("RD_LZ4", "y", "AOSP base"),
]

LINE_SET = re.compile(r"^CONFIG_([A-Za-z0-9_]+)=(.*)$")
LINE_UNSET = re.compile(r"^# CONFIG_([A-Za-z0-9_]+) is not set$")


def parse_config(text):
    """Return {option: value}; unset options map to 'n'."""
    values = {}
    for raw in text.splitlines():
        line = raw.strip()
        m = LINE_SET.match(line)
        if m:
            values[m.group(1)] = m.group(2)
            continue
        m = LINE_UNSET.match(line)
        if m:
            values[m.group(1)] = "n"
    return values


def value_ok(want, got):
    if want == "n":
        return got in (None, "n")
    if want == "ym":
        return got in ("y", "m")
    if want.startswith("ge:"):
        try:
            return got is not None and int(got, 0) >= int(want[3:])
        except ValueError:
            return False
    return got == want


def describe(got):
    return "<absent>" if got is None else got


def check(config, defconfig=None, optin=False, ipv6=False):
    """Return (failures, warnings) as lists of strings."""
    failures, warnings = [], []
    table = REQUIRED + (OPTIN_REQUIRED if optin else IPV6_REQUIRED if ipv6 else [])
    allowed = OPTIN_CHANGES if optin else IPV6_CHANGES if ipv6 else set()
    for opt, want, group in table:
        got = config.get(opt)
        if not value_ok(want, got):
            failures.append("[%s] CONFIG_%s: want %s, got %s" % (group, opt, want, describe(got)))
    if defconfig is not None:
        for opt, want in sorted(defconfig.items()):
            if opt in allowed:
                continue
            got = config.get(opt)
            same = (got in (None, "n")) if want == "n" else (got == want)
            if not same:
                failures.append("[passport_defconfig] CONFIG_%s: defconfig has %s, merged has %s"
                                % (opt, want, describe(got)))
    for opt, want, why in ADVISORY:
        if (optin and opt in ("IPV6", "USB_GADGET")) or (ipv6 and opt == "IPV6"):
            continue
        got = config.get(opt)
        if not value_ok(want, got):
            warnings.append("CONFIG_%s: AOSP wants %s, got %s (%s)" % (opt, want, describe(got), why))
    return failures, warnings


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def run(argv):
    args = list(argv)
    defconfig_path = None
    optin = quiet = False
    if "--defconfig" in args:
        i = args.index("--defconfig")
        if i + 1 >= len(args):
            print("--defconfig needs a file", file=sys.stderr)
            return 2
        defconfig_path = args[i + 1]
        del args[i:i + 2]
    if "--optin" in args:
        optin = True
        args.remove("--optin")
    ipv6 = "--ipv6" in args
    if ipv6:
        args.remove("--ipv6")
    if optin and ipv6:
        print("--optin and --ipv6 are exclusive (--optin already includes IPv6)", file=sys.stderr)
        return 2
    if "--quiet" in args:
        quiet = True
        args.remove("--quiet")
    if len(args) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        config = parse_config(read(args[0]))
        defconfig = parse_config(read(defconfig_path)) if defconfig_path else None
    except OSError as e:
        print("error: %s" % e, file=sys.stderr)
        return 2
    if not config:
        print("error: %s has no CONFIG_ lines" % args[0], file=sys.stderr)
        return 2
    failures, warnings = check(config, defconfig, optin, ipv6)
    if not quiet:
        for w in warnings:
            print("warning: " + w)
    for f in failures:
        print("FAIL " + f)
    n = len(REQUIRED) + (len(OPTIN_REQUIRED) if optin else len(IPV6_REQUIRED) if ipv6 else 0)
    extra = (", %d passport_defconfig options compared" % len(defconfig)) if defconfig else ""
    if failures:
        print("RESULT: FAIL (%d problems; %d required options%s)" % (len(failures), n, extra))
        return 1
    print("RESULT: PASS (%d required options%s; %d advisory warnings)" % (n, extra, len(warnings)))
    return 0


# ---------------------------------------------------------------------------------------------
# Self-test: no kernel tree needed.

def _render(values):
    out = []
    for opt, val in values.items():
        out.append("# CONFIG_%s is not set" % opt if val == "n" else "CONFIG_%s=%s" % (opt, val))
    return "\n".join(out) + "\n"


def _good_config(optin=False):
    vals = {}
    for opt, want, _ in REQUIRED + (OPTIN_REQUIRED if optin else []):
        vals[opt] = "y" if want == "ym" else (want[3:] if want.startswith("ge:") else want)
    return vals


def selftest():
    results = []

    def expect(name, cond):
        results.append((name, bool(cond)))

    good = _good_config()
    f, _ = check(good)
    expect("complete config passes", not f)

    bad = dict(good); del bad["ANDROID_BINDER_IPC"]
    f, _ = check(bad)
    expect("missing option fails", any("ANDROID_BINDER_IPC" in x for x in f))

    bad = dict(good); bad["PSI"] = "n"
    f, _ = check(bad)
    expect("'is not set' fails a y option", any("CONFIG_PSI:" in x for x in f))

    bad = dict(good); bad["SECURITY_SELINUX"] = "m"
    f, _ = check(bad)
    expect("m where y required fails", any("SECURITY_SELINUX:" in x for x in f))

    ok = dict(good); ok["DM_VERITY"] = "m"
    f, _ = check(ok)
    expect("m accepted where ym allowed", not f)

    bad = dict(good); bad["RT_GROUP_SCHED"] = "y"
    f, _ = check(bad)
    expect("option that must be off fails when on", any("RT_GROUP_SCHED" in x for x in f))

    ok = dict(good); del ok["RT_GROUP_SCHED"]
    f, _ = check(ok)
    expect("absent counts as off", not f)

    bad = dict(good); bad["ANDROID_BINDER_DEVICES"] = '"binder"'
    f, _ = check(bad)
    expect("wrong string fails", any("ANDROID_BINDER_DEVICES" in x for x in f))

    ok = dict(good); ok["MMC_BLOCK_MINORS"] = "32"
    f, _ = check(ok)
    expect("integer above minimum passes", not f)

    bad = dict(good); bad["MMC_BLOCK_MINORS"] = "6"
    f, _ = check(bad)
    expect("integer below minimum fails", any("MMC_BLOCK_MINORS" in x for x in f))

    bad = dict(good); del bad["MSDOS_PARTITION"]
    f, _ = check(bad)
    expect("missing MSDOS_PARTITION fails", any("MSDOS_PARTITION" in x for x in f))

    # Parser: real .config syntax including comments and blank lines.
    text = "#\n# Automatically generated\n#\nCONFIG_A=y\n# CONFIG_B is not set\n\nCONFIG_C=\"x,y\"\nCONFIG_D=m\n"
    p = parse_config(text)
    expect("parser reads y/n/string/m", p == {"A": "y", "B": "n", "C": '"x,y"', "D": "m"})

    # passport_defconfig preservation.
    defc = {"IPV6": "n", "USB_SUPPORT": "n", "PANIC_TIMEOUT": "10", "SYSVIPC": "y",
            "BLK_DEV_DM": "m", "LOCALVERSION": '"-passport"'}
    merged = dict(good); merged.update(defc)
    f, _ = check(merged, defc)
    expect("unchanged defconfig values pass", not f)

    changed = dict(merged); changed["PANIC_TIMEOUT"] = "5"
    f, _ = check(changed, defc)
    expect("changed defconfig int fails", any("PANIC_TIMEOUT" in x for x in f))

    changed = dict(merged); changed["BLK_DEV_DM"] = "y"
    f, _ = check(changed, defc)
    expect("defconfig m turned y fails", any("BLK_DEV_DM" in x and "passport" in x for x in f))

    changed = dict(merged); changed["IPV6"] = "y"
    f, _ = check(changed, defc)
    expect("defconfig 'not set' turned on fails", any("CONFIG_IPV6" in x for x in f))

    changed = dict(merged); del changed["SYSVIPC"]
    f, _ = check(changed, defc)
    expect("defconfig option dropped fails", any("SYSVIPC" in x for x in f))

    # Opt-in mode.
    f, _ = check(good, optin=True)
    expect("--optin fails without IPv6", any("CONFIG_IPV6:" in x for x in f))

    goodo = _good_config(optin=True)
    mergedo = dict(goodo)
    mergedo.update({k: v for k, v in defc.items() if k not in OPTIN_CHANGES})
    f, _ = check(mergedo, defc, optin=True)
    expect("--optin allows IPV6/USB_SUPPORT to differ from defconfig", not f)

    # IPv6-only mode (android-ipv6.config).
    f, _ = check(good, ipv6=True)
    expect("--ipv6 fails without IPv6", any("CONFIG_IPV6:" in x for x in f))

    goodi = dict(good)
    goodi.update({o: w for o, w, _ in IPV6_REQUIRED})
    mergedi = dict(goodi)
    mergedi.update({k: v for k, v in defc.items() if k not in IPV6_CHANGES})
    f, _ = check(mergedi, defc, ipv6=True)
    expect("--ipv6 allows IPV6 to differ from defconfig", not f)

    badi = dict(mergedi); badi["USB_SUPPORT"] = "y"
    f, _ = check(badi, defc, ipv6=True)
    expect("--ipv6 still fails a changed USB_SUPPORT", any("USB_SUPPORT" in x for x in f))

    f, _ = check(mergedi, defc, ipv6=True)
    expect("--ipv6 does not require USB gadget options", not any("usb-gadget" in x for x in f))

    # Warnings never fail.
    w_cfg = dict(good); w_cfg["SYSVIPC"] = "y"
    f, w = check(w_cfg)
    expect("advisory produces a warning, not a failure", not f and any("SYSVIPC" in x for x in w))

    # Command line, through files.
    with tempfile.TemporaryDirectory() as d, \
            contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        cfg = os.path.join(d, "config")
        with open(cfg, "w") as fh:
            fh.write(_render(good))
        expect("CLI exit 0 on good config", run([cfg, "--quiet"]) == 0)
        bad = dict(good); bad["ANDROID_BINDERFS"] = "n"
        with open(cfg, "w") as fh:
            fh.write(_render(bad))
        expect("CLI exit 1 on bad config", run([cfg, "--quiet"]) == 1)
        expect("CLI exit 2 on missing file", run([os.path.join(d, "nope"), "--quiet"]) == 2)

    # Consistency with the fragments next to this script, if present (no kernel tree needed).
    here = os.path.dirname(os.path.abspath(__file__))
    for name, table in (("android.config", REQUIRED),
                        ("android-optin.config", REQUIRED + OPTIN_REQUIRED),
                        ("android-ipv6.config", REQUIRED + IPV6_REQUIRED)):
        path = os.path.join(here, name)
        if not os.path.exists(path):
            continue
        frag = parse_config(read(path))
        known = {o: w for o, w, _ in table}
        missing = []
        for opt, val in frag.items():
            want = known.get(opt)
            if want is None:
                if opt == "FUNCTION_TRACER":  # deliberately off, not an Android requirement
                    continue
                missing.append(opt)
            elif not value_ok(want, val):
                missing.append("%s(%s vs %s)" % (opt, val, want))
        expect("every option in %s is checked by this script%s"
               % (name, (": " + ", ".join(missing)) if missing else ""), not missing)

    width = max(len(n) for n, _ in results)
    for name, ok in results:
        print("%-*s  %s" % (width, name, "ok" if ok else "FAILED"))
    failed = sum(1 for _, ok in results if not ok)
    print("SELFTEST: %s (%d/%d)" % ("PASS" if not failed else "FAIL",
                                    len(results) - failed, len(results)))
    return 0 if not failed else 1


def main():
    if len(sys.argv) == 2 and sys.argv[1] == "selftest":
        return selftest()
    return run(sys.argv[1:])


if __name__ == "__main__":
    sys.exit(main())
