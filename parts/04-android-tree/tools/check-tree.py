#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Static checker for the BlackBerry Passport device tree (part 04).

    check-tree.py check [--repo DIR]     check the tree as build/tree-map.txt assembles it from the parts
    check-tree.py selftest               run the checks on mutated copies that must fail, and a host test of
                                         passport-bringup.sh with fake commands

It reads files only. It never runs a build, never touches a phone, writes only into a temporary folder.
Python 3.8+, standard library only.

What "check" covers (each check has a short name, printed with every finding):
  map        build/tree-map.txt: required sources exist
  mkref      every device/blackberry/passport/... path in a makefile of the assembled tree (copy sources, includes,
             inherit-product, VINTF fragments, prop files, sepolicy dirs, overlays, patch dirs) resolves to a file or
             folder of the assembled tree; paths outside the device tree are listed as not checkable here
  rc         init rc syntax: sections, known commands and service options, argument counts, exec "--", trigger
             syntax, duplicate services; imports and /vendor/bin programs are installed by the tree
  ueventd    ueventd rc syntax; modalias_handling stays disabled
  fstab      fstab.passport against part 03's layout.json (devices, mount points, file systems, first-stage and
             late mounts, no verity/AVB/logical/slot flags, no block device outside the card); part 03's own
             cardplan.py check-fstab is run too
  sizes      BoardConfig.mk image sizes against layout.json
  ramdisk    part 02's ramdisk rules: only /fstab.passport goes into the ramdisk, and it does; no ramdisk kernel
             modules; no forbidden top-level names; TARGET_NO_KERNEL; /sbin symlink target is installed
  props      sys.use_memfd=true with a numeric VNDK; no sdcardfs; no init.svc_debug.no_fatal; no autosuspend
  flags      no AVB, verity, dynamic partitions, metadata partition, A/B; only userdebug/eng lunch choices
  modules    modules.blocklist format and content; every module the tree's scripts modprobe is staged by
             build/stage-inputs.sh
  overlay    no SettingsProvider-style resource name defined by two overlays that are active together
  safety     part 04's own files: SPDX header; no write to the hand-off driver; host scripts run no adb, ssh, dd,
             diskutil, fastboot and touch nothing under /dev; device scripts touch no block device
A passing run says the files agree with each other. It says nothing about a build or the phone.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

DEV = 'device/blackberry/passport'
HERE = os.path.dirname(os.path.abspath(__file__))
PART = os.path.dirname(HERE)
REPO_DEFAULT = os.path.dirname(os.path.dirname(PART))
MIB = 1024 * 1024

# Optional parts: tree folder -> part folder name.
OPTIONAL = {'graphics/': '05-graphics', 'input/': '06-input', 'connectivity/': '07-connectivity-power'}


class Result:
    def __init__(self):
        self.errors = []
        self.notes = []

    def err(self, check, msg):
        self.errors.append((check, msg))

    def note(self, check, msg):
        self.notes.append((check, msg))

    def has(self, check, text=''):
        return any(c == check and text in m for c, m in self.errors)


# ---------------------------------------------------------------------------------------------------------------
# Tree assembly (the same rules as build/install-device-tree.sh)
# ---------------------------------------------------------------------------------------------------------------
def read_map(repo):
    path = os.path.join(repo, 'parts/04-android-tree/build/tree-map.txt')
    rows = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            kind, dest, src = line.split()
            rows.append((kind, dest, src))
    return rows


def assemble(repo, res):
    """Return {path relative to the device folder: absolute source path}."""
    tree = {}
    for kind, dest, src in read_map(repo):
        full = os.path.join(repo, src)
        if not os.path.exists(full):
            if kind == 'req':
                res.err('map', 'required source %s is missing' % src)
            else:
                res.note('map', 'optional %s not present: %s left out' % (src, dest))
            continue
        if src.endswith('/'):
            base = '' if dest == './' else dest
            for d, dirs, files in os.walk(full):
                dirs[:] = [x for x in dirs if not x.startswith('.')]
                for fn in files:
                    if fn.startswith('.') or fn.endswith(('.o', '.pyc')):
                        continue
                    p = os.path.join(d, fn)
                    tree[base + os.path.relpath(p, full).replace(os.sep, '/')] = p
        else:
            tree[dest] = full
    return tree


def tree_has(tree, rel):
    rel = rel.rstrip('/')
    if rel in ('', '.'):
        return True
    if rel in tree:
        return True
    pre = rel + '/'
    return any(k.startswith(pre) for k in tree)


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read()


# ---------------------------------------------------------------------------------------------------------------
# Makefiles: a small evaluator, enough to resolve paths (both branches of every conditional are looked at)
# ---------------------------------------------------------------------------------------------------------------
def mk_lines(text):
    out, cur = [], ''
    for raw in text.split('\n'):
        line = raw
        # comments: '#' not escaped
        m = re.search(r'(?<!\\)#', line)
        if m:
            line = line[:m.start()]
        if line.rstrip().endswith('\\'):
            cur += line.rstrip()[:-1] + ' '
            continue
        cur += line
        if cur.strip():
            out.append(cur.strip())
        cur = ''
    if cur.strip():
        out.append(cur.strip())
    return out


ASSIGN = re.compile(r'^(?:override\s+|export\s+)?([A-Za-z0-9_.\-]+)\s*(:=|\?=|\+=|=)\s*(.*)$')


def split_args(s):
    """Split a function argument string on top-level commas."""
    args, depth, cur = [], 0, ''
    for ch in s:
        if ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
        if ch == ',' and depth == 0:
            args.append(cur)
            cur = ''
        else:
            cur += ch
    args.append(cur)
    return args


def expand(s, env, probes=None, depth=0):
    if depth > 20:
        return s
    out, i = '', 0
    while i < len(s):
        if s[i] == '$' and i + 1 < len(s) and s[i + 1] == '(':
            j, d = i + 2, 1
            while j < len(s) and d:
                if s[j] == '(':
                    d += 1
                elif s[j] == ')':
                    d -= 1
                j += 1
            inner = s[i + 2:j - 1]
            out += expand_call(inner, env, probes, depth)
            i = j
        else:
            out += s[i]
            i += 1
    return out


def expand_call(inner, env, probes, depth):
    m = re.match(r'^(foreach|wildcard|sort|strip|filter|filter-out|if|call|error|warning|info|addprefix|addsuffix|'
                 r'subst|patsubst|word|words|firstword|notdir|dir)\s+(.*)$', inner, re.S)
    if not m:
        name = expand(inner, env, probes, depth + 1)
        if name in env:
            return expand(env[name], env, probes, depth + 1)
        return '$(%s)' % name
    fn, rest = m.group(1), m.group(2)
    args = split_args(rest)
    if fn == 'foreach' and len(args) == 3:
        var = args[0].strip()
        items = expand(args[1], env, probes, depth + 1).split()
        parts = []
        for it in items:
            e2 = dict(env)
            e2[var] = it
            parts.append(expand(args[2], e2, probes, depth + 1))
        return ' '.join(parts)
    if fn == 'wildcard':
        val = expand(rest, env, probes, depth + 1)
        if probes is not None:
            probes.update(val.split())
        return ''  # a probe: never a reference that must exist
    if fn in ('sort', 'strip'):
        return expand(rest, env, probes, depth + 1)
    if fn == 'addprefix' and len(args) == 2:
        p = expand(args[0], env, probes, depth + 1).strip()
        return ' '.join(p + w for w in expand(args[1], env, probes, depth + 1).split())
    if fn == 'call':
        # inherit-product and friends are handled by the caller; other calls expand to nothing.
        return ''
    if fn in ('error', 'warning', 'info', 'if', 'filter', 'filter-out'):
        return ''
    return ''


def collect_env(tree):
    """Variables from every makefile of the tree (first value wins for ?=, += appends)."""
    env = {
        'TARGET_COPY_OUT_VENDOR': 'vendor',
        'TARGET_COPY_OUT_RAMDISK': '@RAMDISK@',
        'TARGET_COPY_OUT_VENDOR_RAMDISK': '@VENDOR_RAMDISK@',
        'TARGET_COPY_OUT_ROOT': '@ROOT@',
        'TARGET_COPY_OUT_RECOVERY': '@RECOVERY@',
        'TARGET_COPY_OUT_SYSTEM': 'system',
        'TARGET_COPY_OUT_PRODUCT': 'product',
        'TARGET_COPY_OUT_ODM': 'odm',
        'LOCAL_DIR': DEV,
    }
    for rel in sorted(tree):
        if not rel.endswith('.mk'):
            continue
        for line in mk_lines(read(tree[rel])):
            m = ASSIGN.match(line)
            if not m:
                continue
            name, op, val = m.groups()
            if name.startswith('PRODUCT_') or name.startswith('BOARD_VENDOR_SEPOLICY') or name in (
                    'DEVICE_MANIFEST_FILE', 'DEVICE_PACKAGE_OVERLAYS', 'TARGET_SYSTEM_PROP', 'TARGET_VENDOR_PROP',
                    'BOARD_VENDOR_KERNEL_MODULES'):
                continue  # lists: looked at per line, not as variables
            if op == '?=' and name in env:
                continue
            if op == '+=' and name in env:
                env[name] += ' ' + val
            elif op != '?=' or name not in env:
                env[name] = val
    return env


def mk_files(tree):
    return sorted(r for r in tree if r.endswith('.mk'))


def mk_active(text, tree, env):
    """The lines of a makefile that can be active. Conditionals of the form ifeq/ifneq ($(wildcard <device path>),)
    are decided with the assembled tree (that is how the tree reacts to a missing part); every other conditional
    is unknown, and both of its branches are looked at."""
    stack, out = [], []
    for line in mk_lines(text):
        m = re.match(r'^(ifeq|ifneq)\s*\(\s*\$\(wildcard\s+(.*)\)\s*,\s*\)$', line)
        if m:
            paths = expand(m.group(2), env).split()
            val = None
            if paths and all(x.startswith(DEV + '/') for x in paths):
                exists = all(tree_has(tree, x[len(DEV) + 1:]) for x in paths)
                val = exists if m.group(1) == 'ifneq' else not exists
            stack.append(val)
            continue
        if re.match(r'^(ifeq|ifneq|ifdef|ifndef)\b', line):
            stack.append(None)
            continue
        if line == 'else':
            if stack and stack[-1] is not None:
                stack[-1] = not stack[-1]
            continue
        if line == 'endif':
            if stack:
                stack.pop()
            continue
        if all(v is not False for v in stack):
            out.append(line)
    return out


def owner_of(rel):
    for pre, part in OPTIONAL.items():
        if rel.startswith(pre):
            return 'part ' + part[:2]
    if rel.startswith('boot/'):
        return 'part 02'
    return 'part 04'


def inherit_call(line):
    """(kind, argument) of a $(call inherit-product[-if-exists], X) on the line, with balanced parentheses."""
    m = re.search(r'\$\(call\s+(inherit-product(?:-if-exists)?)\s*,', line)
    if not m:
        return None
    i, depth = m.end(), 1
    j = i
    while j < len(line) and depth:
        if line[j] == '(':
            depth += 1
        elif line[j] == ')':
            depth -= 1
        j += 1
    return m.group(1), line[i:j - 1]


def check_mkrefs(tree, res, env):
    """Every device-tree path in a makefile resolves; returns (copy list, include map)."""
    copies = []        # (makefile, src, dest)
    externals = set()
    for rel in mk_files(tree):
        for line in mk_active(read(tree[rel]), tree, env):
            probes = set()
            m_inc = re.match(r'^(-?include)\s+(.*)$', line)
            m_inh = inherit_call(line)
            if m_inc or m_inh:
                kind, arg = (m_inc.group(1), m_inc.group(2)) if m_inc else m_inh
                target = expand(arg, env, probes).strip()
                if target.startswith(DEV + '/'):
                    sub = target[len(DEV) + 1:]
                    if not tree_has(tree, sub):
                        opt = next((p for p in OPTIONAL if sub.startswith(p)), None)
                        if kind in ('-include', 'inherit-product-if-exists'):
                            res.note('mkref', '%s: optional %s %s not present' % (rel, kind, sub))
                        elif opt and not any(k.startswith(opt) for k in tree):
                            res.note('mkref', '%s: %s %s needs part %s (not present)' % (rel, kind, sub, OPTIONAL[opt]))
                        else:
                            res.err('mkref', '%s (%s): %s %s does not exist' % (rel, owner_of(rel), kind, sub))
                elif target:
                    externals.add(target)
                continue
            m = ASSIGN.match(line)
            if not m:
                continue
            name, op, val = m.groups()
            if name in ('P7', 'LOCAL_PATH', 'DEVICE_PATH') or name.endswith(('_DIR', '_PATH')) and \
                    not name.endswith('_PATCHES_DIRS'):
                continue  # a variable naming a folder is not a use of it; its uses are checked
            words = expand(val, env, probes).split()
            for w in words:
                if name == 'PRODUCT_COPY_FILES':
                    parts = w.split(':')
                    if len(parts) < 2:
                        res.err('mkref', '%s: PRODUCT_COPY_FILES entry without destination: %s' % (rel, w))
                        continue
                    src, dest = parts[0], parts[1]
                    copies.append((rel, src, dest))
                else:
                    src = w
                if '$(' in src:
                    continue  # an input from the environment (e.g. PASSPORT_BUSYBOX), or unknown
                if src.startswith(DEV + '/'):
                    sub = src[len(DEV) + 1:]
                    if not tree_has(tree, sub):
                        res.err('mkref', '%s (%s): %s: %s does not exist in the assembled tree'
                                % (rel, owner_of(rel), name, sub))
                elif name in ('PRODUCT_COPY_FILES', 'DEVICE_MANIFEST_FILE', 'TARGET_SYSTEM_PROP',
                              'TARGET_VENDOR_PROP', 'BOARD_VENDOR_SEPOLICY_DIRS', 'DEVICE_PACKAGE_OVERLAYS') \
                        and '/' in src:
                    externals.add(src)
    for e in sorted(externals):
        res.note('mkref', 'outside the device tree, not checkable here: %s' % e)
    return copies


def product_packages(tree, env):
    pk = set()
    for rel in mk_files(tree):
        for line in mk_active(read(tree[rel]), tree, env):
            m = ASSIGN.match(line)
            if m and m.group(1) == 'PRODUCT_PACKAGES':
                pk.update(expand(m.group(3), env).split())
    return pk


def installed_files(tree, copies, packages=()):
    """Paths on the phone (/vendor/..., /system/...) that the tree installs, and Soong modules it defines.
    A PRODUCT_PACKAGES module built outside the tree (a HAL service) counts as installed under /vendor/bin and
    /vendor/bin/hw; whether it builds is not checkable here."""
    inst = set()
    for p in packages:
        inst.update(('/vendor/bin/' + p, '/vendor/bin/hw/' + p))
    for _mk, _src, dest in copies:
        if dest.startswith('vendor/') or dest.startswith('system/'):
            inst.add('/' + dest)
    soong = {}
    for rel in tree:
        if not rel.endswith('Android.bp'):
            continue
        text = read(tree[rel])
        for m in re.finditer(r'(\w+)\s*\{(.*?)\n\}', text, re.S):
            mtype, body = m.group(1), m.group(2)
            nm = re.search(r'name:\s*"([^"]+)"', body)
            if not nm:
                continue
            vendor = re.search(r'vendor:\s*true', body) is not None
            soong[nm.group(1)] = (mtype, vendor)
            if vendor and mtype in ('cc_binary', 'sh_binary'):
                inst.add('/vendor/bin/' + nm.group(1))
            for rc in re.findall(r'init_rc:\s*\[([^\]]*)\]', body):
                for f in re.findall(r'"([^"]+)"', rc):
                    inst.add(('/vendor' if vendor else '/system') + '/etc/init/' + os.path.basename(f))
    return inst, soong


# ---------------------------------------------------------------------------------------------------------------
# init rc
# ---------------------------------------------------------------------------------------------------------------
RC_COMMANDS = {
    'bootchart', 'chmod', 'chown', 'class_reset', 'class_restart', 'class_start', 'class_stop', 'copy',
    'copy_per_line', 'domainname', 'enable', 'enter_default_mount_ns', 'exec', 'exec_background', 'exec_start',
    'export', 'hostname', 'ifup', 'insmod', 'installkey', 'init_user0', 'interface_restart', 'interface_start',
    'interface_stop', 'load_exports', 'load_persist_props', 'load_system_props', 'loglevel', 'mark_post_data',
    'mkdir', 'mount', 'mount_all', 'parse_apex_configs', 'perform_apex_config', 'readahead', 'remount_userdata',
    'restart', 'restorecon', 'restorecon_recursive', 'rm', 'rmdir', 'setprop', 'setrlimit', 'start', 'stop',
    'swapon_all', 'symlink', 'sysclktz', 'trigger', 'umount', 'umount_all', 'update_linker_config',
    'verity_update_state', 'wait', 'wait_for_prop', 'write',
}
RC_SERVICE_OPTIONS = {
    'capabilities', 'class', 'console', 'critical', 'disabled', 'enter_namespace', 'file', 'gentle_kill', 'group',
    'interface', 'ioprio', 'keycodes', 'namespace', 'oneshot', 'onrestart', 'oom_score_adjust', 'override',
    'priority', 'reboot_on_failure', 'restart_period', 'rlimit', 'seclabel', 'setenv', 'shutdown', 'sigstop',
    'socket', 'stdio_to_kmsg', 'task_profiles', 'timeout_period', 'updatable', 'user', 'writepid',
}
RC_ARGS = {'write': (2, 2), 'setprop': (2, 2), 'mkdir': (1, 5), 'start': (1, 1), 'stop': (1, 1),
           'restart': (1, 1), 'symlink': (2, 2), 'chmod': (2, 2), 'chown': (2, 3), 'trigger': (1, 1),
           'mount_all': (1, 3), 'swapon_all': (0, 1), 'copy': (2, 2), 'rm': (1, 1), 'rmdir': (1, 1),
           'class_start': (1, 1), 'class_stop': (1, 1), 'enable': (1, 1), 'wait': (1, 2)}
SVC_ARGS = {'user': (1, 1), 'class': (1, 99), 'group': (1, 99), 'seclabel': (1, 1), 'disabled': (0, 0),
            'oneshot': (0, 0), 'critical': (0, 2), 'onrestart': (1, 99), 'socket': (3, 6)}


def rc_tokens(line):
    # Quotes group words (init's tokenizer); keep it simple: split on spaces outside double quotes.
    return re.findall(r'"[^"]*"|\S+', line)


def check_trigger(words, where, res):
    if len(words) % 2 == 0:
        res.err('rc', '%s: trigger list must alternate trigger && trigger: %s' % (where, ' '.join(words)))
        return
    events = 0
    for i, w in enumerate(words):
        if i % 2 == 1:
            if w != '&&':
                res.err('rc', '%s: expected && between triggers, got %r' % (where, w))
            continue
        if w.startswith('property:'):
            if '=' not in w:
                res.err('rc', '%s: property trigger without "=": %s' % (where, w))
        else:
            events += 1
    if events > 1:
        res.err('rc', '%s: more than one event trigger: %s' % (where, ' '.join(words)))


def parse_rc(name, text, res):
    """Returns (services {name: path}, imports [path], actions [(trigger, [cmd tokens])])."""
    services, imports, actions = {}, [], []
    section, cur_service = None, None
    for n, raw in enumerate(text.split('\n'), 1):
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        where = '%s:%d' % (name, n)
        if line.endswith('\\'):
            res.err('rc', '%s: line continuation is not used in this tree' % where)
        t = rc_tokens(line)
        kw = t[0]
        if kw == 'on':
            if len(t) < 2:
                res.err('rc', '%s: "on" without trigger' % where)
            else:
                check_trigger(t[1:], where, res)
            section = ('on', ' '.join(t[1:]), [])
            actions.append(section[1:])
            cur_service = None
            continue
        if kw == 'service':
            if len(t) < 3:
                res.err('rc', '%s: service needs a name and a program' % where)
                section = None
                continue
            if not t[2].startswith('/'):
                res.err('rc', '%s: service %s program is not an absolute path' % (where, t[1]))
            if t[1] in services:
                res.err('rc', '%s: service %s defined twice in this file' % (where, t[1]))
            services[t[1]] = t[2:]
            section, cur_service = ('service', t[1], []), t[1]
            continue
        if kw == 'import':
            if len(t) != 2:
                res.err('rc', '%s: import takes one path' % where)
            else:
                imports.append(t[1])
            section = None
            continue
        if raw[:1] not in (' ', '\t'):
            res.err('rc', '%s: %r at column 0 is not on/service/import' % (where, kw))
        if section is None:
            res.err('rc', '%s: command outside a section: %s' % (where, line))
            continue
        if section[0] == 'on':
            if kw not in RC_COMMANDS:
                res.err('rc', '%s: unknown command %r' % (where, kw))
                continue
            lo, hi = RC_ARGS.get(kw, (0, 99))
            if not lo <= len(t) - 1 <= hi:
                res.err('rc', '%s: %s takes %d..%d arguments, got %d' % (where, kw, lo, hi, len(t) - 1))
            if kw in ('exec', 'exec_background'):
                if '--' not in t:
                    res.err('rc', '%s: %s without "--"' % (where, kw))
                else:
                    k = t.index('--')
                    if k + 1 >= len(t) or not t[k + 1].startswith('/'):
                        res.err('rc', '%s: %s program after "--" is not an absolute path' % (where, kw))
            section[2].append(t)
            actions[-1][1].append(t)
        else:
            if kw not in RC_SERVICE_OPTIONS and not kw.startswith('memcg.'):
                res.err('rc', '%s: unknown service option %r' % (where, kw))
                continue
            lo, hi = SVC_ARGS.get(kw, (0, 99))
            if not lo <= len(t) - 1 <= hi:
                res.err('rc', '%s: option %s takes %d..%d arguments, got %d' % (where, kw, lo, hi, len(t) - 1))
            services[cur_service] = services[cur_service] + ['@' + ' '.join(t)]
    return services, imports, actions


def rc_programs(services, actions):
    progs = []
    for name, argv in services.items():
        args = [a for a in argv if not a.startswith('@')]
        progs.append(args[0])
        if args[0] == '/system/bin/sh' and len(args) > 1:
            progs.append(args[1])
    for _trig, cmds in actions:
        for t in cmds:
            if t[0] in ('exec', 'exec_background') and '--' in t:
                k = t.index('--')
                rest = t[k + 1:]
                if rest:
                    progs.append(rest[0])
                    if rest[0] == '/system/bin/sh' and len(rest) > 1:
                        progs.append(rest[1])
    return progs


def check_rc(tree, res, installed, copies):
    rc_dest = {}  # tree rel -> install path on the phone
    for _mk, src, dest in copies:
        if src.startswith(DEV + '/') and src.endswith('.rc'):
            rc_dest[src[len(DEV) + 1:]] = '/' + dest
    all_services = {}
    files = sorted(r for r in tree if r.endswith('.rc') and 'ueventd' not in os.path.basename(r))
    for rel in files:
        services, imports, actions = parse_rc(rel, read(tree[rel]), res)
        for s in services:
            if s in all_services:
                res.err('rc', 'service %s defined in %s and %s' % (s, all_services[s], rel))
            all_services[s] = rel
        for imp in imports:
            if imp in installed:
                continue
            provider = next((p for p in OPTIONAL if any(d == imp for r, d in rc_dest.items() if r.startswith(p))), None)
            opt_absent = 'connectivity' in imp and not any(k.startswith('connectivity/') for k in tree)
            if opt_absent:
                res.note('rc', '%s imports %s, which part 07 provides (not present; init skips it)' % (rel, imp))
            elif provider is None:
                res.err('rc', '%s imports %s, which the tree does not install' % (rel, imp))
        for p in rc_programs(services, actions):
            if p.startswith('/vendor/') and p not in installed:
                res.err('rc', '%s runs %s, which the tree does not install' % (rel, p))
        if rel in rc_dest or rel.endswith('init.passport.rc'):
            pass
    return all_services


def check_ueventd(tree, res):
    rels = [r for r in tree if os.path.basename(r).startswith('ueventd') and r.endswith('.rc')]
    if not rels:
        res.err('ueventd', 'no ueventd rc in the tree')
    kws = {'subsystem', 'devname', 'dirname', 'firmware_directories', 'external_firmware_handler',
           'modalias_handling', 'uevent_socket_rcvbuf_size', 'parallel_restorecon', 'parallel_restorecon_dir',
           'import'}
    for rel in rels:
        setting = None
        for n, raw in enumerate(read(tree[rel]).split('\n'), 1):
            line = raw.strip()
            if not line or line.startswith('#'):
                continue
            t = line.split()
            where = '%s:%d' % (rel, n)
            if t[0] == 'modalias_handling':
                if len(t) != 2 or t[1] not in ('enabled', 'disabled'):
                    res.err('ueventd', '%s: modalias_handling takes enabled|disabled' % where)
                setting = t[1] if len(t) > 1 else None
            elif t[0] in kws:
                pass
            elif t[0].startswith('/dev/'):
                if len(t) != 4:
                    res.err('ueventd', '%s: device rule needs path mode user group' % where)
            elif t[0].startswith('/sys/'):
                if len(t) != 5:
                    res.err('ueventd', '%s: sysfs rule needs path attr mode user group' % where)
            elif raw[:1] in (' ', '\t'):
                pass  # inside subsystem
            else:
                res.err('ueventd', '%s: unknown line %r' % (where, line))
        if setting != 'disabled':
            res.err('ueventd', '%s: modalias_handling must be written out as disabled (is %s)' % (rel, setting))


# ---------------------------------------------------------------------------------------------------------------
# fstab, sizes
# ---------------------------------------------------------------------------------------------------------------
FORBIDDEN_FSMGR = {'avb', 'avb_keys', 'verify', 'logical', 'slotselect', 'slotselect_other', 'first_stage_mount_avb'}


def parse_fstab(text):
    out = []
    for raw in text.split('\n'):
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        f = line.split()
        if len(f) != 5:
            out.append(('BAD', line))
            continue
        out.append(tuple(f))
    return out


def check_fstab(tree, res, repo):
    lay_path = os.path.join(repo, 'parts/03-card-layout/layout.json')
    if 'fstab.passport' not in tree or not os.path.exists(lay_path):
        res.err('fstab', 'fstab.passport or part 03 layout.json missing')
        return None
    layout = json.loads(read(lay_path))
    prefix = layout['android_block_prefix']
    entries = parse_fstab(read(tree['fstab.passport']))
    by_mount = {}
    for e in entries:
        if e[0] == 'BAD':
            res.err('fstab', 'line does not have 5 fields: %s' % e[1])
            continue
        dev, mnt, fs, opts, flags = e
        by_mount[mnt] = e
        fl = set(x.split('=')[0] for x in flags.split(','))
        bad = fl & FORBIDDEN_FSMGR
        if bad:
            res.err('fstab', '%s: forbidden fs_mgr flags %s (no AVB, verity, dynamic or A/B)' % (mnt, sorted(bad)))
        if not (dev.startswith(prefix) or dev.startswith('/dev/block/zram')):
            res.err('fstab', '%s: device %s is not on the card (%sN) or zram' % (mnt, dev, prefix))
        if dev.startswith(prefix) and not re.match(r'^\d+$', dev[len(prefix):]):
            res.err('fstab', '%s: device %s is not a partition of the card' % (mnt, dev))
    for p in layout['partitions']:
        mnt = p.get('mount')
        if not mnt:
            continue
        e = by_mount.get(mnt)
        if not e:
            res.err('fstab', 'layout.json partition %s (%s) has no fstab entry' % (p['number'], mnt))
            continue
        dev, _m, fs, opts, flags = e
        want = '%s%d' % (prefix, p['number'])
        if dev != want:
            res.err('fstab', '%s: device %s, layout.json says %s' % (mnt, dev, want))
        if fs != p['fs']:
            res.err('fstab', '%s: file system %s, layout.json says %s' % (mnt, fs, p['fs']))
        fl = flags.split(',')
        if mnt in ('/system', '/vendor'):
            if 'first_stage_mount' not in fl:
                res.err('fstab', '%s must be first_stage_mount (first-stage init mounts it)' % mnt)
            if 'ro' not in opts.split(','):
                res.err('fstab', '%s must be mounted ro' % mnt)
        if mnt == '/data':
            if 'latemount' not in fl:
                res.err('fstab', '/data must be latemount (init.passport.rc mounts it with mount_all --late)')
            if 'first_stage_mount' in fl:
                res.err('fstab', '/data must not be first_stage_mount')
    for mnt in by_mount:
        if mnt not in ('none',) and mnt not in [p.get('mount') for p in layout['partitions']]:
            res.err('fstab', '%s is mounted by fstab.passport but is not in layout.json' % mnt)
    cp = os.path.join(repo, 'parts/03-card-layout/cardplan.py')
    if os.path.exists(cp):
        r = subprocess.run([sys.executable, '-I', cp, 'check-fstab'], cwd=os.path.dirname(cp),
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        if r.returncode != 0:
            res.err('fstab', "part 03's cardplan.py check-fstab failed: %s" % r.stdout.strip()[-400:])
        else:
            res.note('fstab', "part 03's cardplan.py check-fstab passed (on part 03's own copy)")
    return layout


def mk_value(tree, rel, name):
    if rel not in tree:
        return None
    val = None
    for line in mk_lines(read(tree[rel])):
        m = ASSIGN.match(line)
        if m and m.group(1) == name:
            val = m.group(3).strip()
    return val


def check_sizes(tree, res, layout):
    if layout is None:
        return
    by = {p.get('mount'): p for p in layout['partitions']}
    for var, mnt in (('BOARD_SYSTEMIMAGE_PARTITION_SIZE', '/system'), ('BOARD_VENDORIMAGE_PARTITION_SIZE', '/vendor')):
        v = mk_value(tree, 'BoardConfig.mk', var)
        p = by.get(mnt)
        if v is None or p is None:
            res.err('sizes', '%s or the %s partition is missing' % (var, mnt))
            continue
        if not v.isdigit() or int(v) != int(p['size_mib']) * MIB:
            res.err('sizes', '%s = %s, layout.json says %s MiB = %d' % (var, v, p['size_mib'], int(p['size_mib']) * MIB))
    v = mk_value(tree, 'BoardConfig.mk', 'BOARD_USERDATAIMAGE_PARTITION_SIZE')
    d = by.get('/data')
    if v and d and d.get('min_mib') and v.isdigit() and int(v) > d['min_mib'] * MIB:
        res.err('sizes', 'BOARD_USERDATAIMAGE_PARTITION_SIZE %s is larger than the smallest /data (%d MiB)'
                % (v, d['min_mib']))
    for fsvar in ('BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE', 'BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE'):
        if mk_value(tree, 'BoardConfig.mk', fsvar) != 'ext4':
            res.err('sizes', '%s must be ext4 (layout.json)' % fsvar)


# ---------------------------------------------------------------------------------------------------------------
# Ramdisk (part 02), props, flags
# ---------------------------------------------------------------------------------------------------------------
RAMDISK_FORBIDDEN = {'bin', 'sbin', 'lib', 'tmp', 'fat', 'android-init'}


def all_assignments(tree, only_part04=False):
    env = collect_env(tree)
    for rel in mk_files(tree):
        if only_part04 and owner_of(rel) != 'part 04':
            continue
        for line in mk_active(read(tree[rel]), tree, env):
            m = ASSIGN.match(line)
            if m:
                yield rel, m.group(1), m.group(2), m.group(3).strip()


def check_ramdisk(tree, res, copies, installed):
    ram = [(mk, src, dest) for mk, src, dest in copies if dest.startswith('@')]
    names = []
    for mk, src, dest in ram:
        area, _, path = dest.partition('/')
        if area != '@RAMDISK@':
            res.err('ramdisk', '%s copies %s into %s; only the ramdisk fstab is allowed' % (mk, src, area))
            continue
        names.append(path)
        top = path.split('/')[0]
        if top in RAMDISK_FORBIDDEN:
            res.err('ramdisk', '%s puts /%s into the ramdisk (part 02 forbids /%s)' % (mk, path, top))
        if path != 'fstab.passport':
            res.err('ramdisk', '%s puts /%s into the ramdisk; part 04 puts only /fstab.passport there' % (mk, path))
        if 'modules.load' in path or path.endswith('.ko'):
            res.err('ramdisk', '%s puts kernel modules into the ramdisk' % mk)
    if 'fstab.passport' not in names:
        res.err('ramdisk', 'nothing puts /fstab.passport into the ramdisk (part 02 mk-android-initrd.sh needs it)')
    for rel, name, _op, val in all_assignments(tree):
        if re.match(r'^BOARD_.*(RAMDISK|RECOVERY).*KERNEL_MODULES', name) and val:
            res.err('ramdisk', '%s sets %s: no modules may go into the ramdisk (part 02)' % (rel, name))
        if name == 'BOARD_ROOT_EXTRA_FOLDERS':
            for f in val.split():
                if f.strip('/') in RAMDISK_FORBIDDEN:
                    res.err('ramdisk', '%s: BOARD_ROOT_EXTRA_FOLDERS %s' % (rel, f))
        if name == 'BOARD_ROOT_EXTRA_SYMLINKS':
            for pair in val.split():
                target, _, link = pair.partition(':')
                if link == '/sbin':
                    for prog in ('reboot', 'poweroff'):
                        if target + '/' + prog not in installed:
                            res.err('ramdisk', '/sbin -> %s, but %s/%s is not installed (part 02)'
                                    % (target, target, prog))
    if mk_value(tree, 'BoardConfig.mk', 'TARGET_NO_KERNEL') != 'true':
        res.err('ramdisk', 'TARGET_NO_KERNEL must be true (qload loads the kernel; no boot.img)')
    if mk_value(tree, 'BoardConfig.mk', 'BOARD_BUILD_SYSTEM_ROOT_IMAGE') != 'false':
        res.err('ramdisk', 'BOARD_BUILD_SYSTEM_ROOT_IMAGE must be false (the ramdisk is merged by part 02)')
    if not any(dest == '/vendor/bin/passport-sbin/reboot' for dest in installed):
        res.err('ramdisk', '/sbin/reboot (part 02) is not installed')
    for prog in ('reboot', 'poweroff'):
        rel = 'rootdir/bin/passport-sbin/' + prog
        if rel in tree and 'mb-end-android' not in read(tree[rel]):
            res.err('ramdisk', '%s does not run mb-end-android (part 02)' % rel)
    rc = tree.get('rootdir/etc/init.passport.rc')
    if rc and 'import /vendor/etc/init/hw/init.passport.boot.rc' not in read(rc):
        res.err('ramdisk', "init.passport.rc does not import part 02's init.passport.boot.rc")
    boot = tree.get('boot/init.passport.boot.rc')
    if boot and not re.search(r'^on shutdown\s*\n\s+exec .*mb-end-android', read(boot), re.M):
        res.err('ramdisk', "part 02's on shutdown exec of mb-end-android is missing")


def prop_lines(tree):
    """(where, key, value) from prop files and PRODUCT_*_PROPERTIES."""
    out = []
    for rel in tree:
        if rel.endswith('.prop'):
            for n, raw in enumerate(read(tree[rel]).split('\n'), 1):
                line = raw.strip()
                if line and not line.startswith('#') and '=' in line:
                    k, v = line.split('=', 1)
                    out.append(('%s:%d' % (rel, n), k.strip(), v.strip()))
    for rel, name, _op, val in all_assignments(tree):
        if name.startswith('PRODUCT_') and name.endswith('PROPERTIES'):
            for w in val.split():
                if '=' in w:
                    k, v = w.split('=', 1)
                    out.append((rel, k, v))
    return out


def check_props(tree, res):
    props = prop_lines(tree)
    memfd = [(w, v) for w, k, v in props if k == 'sys.use_memfd']
    if not any(v == 'true' for _w, v in memfd):
        res.err('props', 'sys.use_memfd=true is not set (part 01 request: no ashmem)')
    if any(v != 'true' for _w, v in memfd):
        res.err('props', 'sys.use_memfd is set to something other than true somewhere')
    # AOSP init.rc sets it to false in post-fs-data, so the device rc must set it again.
    rc = [p for r, p in tree.items() if r.endswith('etc/init.passport.rc')]
    if not any(re.search(r'(?m)^on post-fs-data\n(?:[ \t#].*\n)*?[ \t]+setprop sys.use_memfd true$', open(p).read()) for p in rc):
        res.err('props', 'init.passport.rc does not set sys.use_memfd true in post-fs-data')
    vndk = mk_value(tree, 'BoardConfig.mk', 'BOARD_VNDK_VERSION')
    if not vndk:
        res.err('props', 'BOARD_VNDK_VERSION is not set: sys.use_memfd needs a numeric ro.vndk.version >= 29')
    for w, k, v in props:
        if 'sdcardfs' in k and v not in ('false', 'force_off', '0'):
            res.err('props', '%s: %s=%s (no sdcardfs in the kernel, part 01)' % (w, k, v))
        if k.startswith('init.svc_debug.no_fatal'):
            res.err('props', '%s: %s (part 02: never in normal builds)' % (w, k))
    for rel, path in tree.items():
        if rel.endswith(('.rc', '.prop', '.mk', '.sh')) and 'init.svc_debug.no_fatal' in \
                '\n'.join(l for l in read(path).split('\n') if not l.lstrip().startswith('#')):
            res.err('props', '%s mentions init.svc_debug.no_fatal outside a comment' % rel)
    rc = tree.get('rootdir/etc/init.passport.rc')
    if not rc or not re.search(r'^\s+write /sys/power/wake_lock \S+', read(rc), re.M):
        res.err('props', 'init.passport.rc does not hold a wake lock (part 01: no autosuspend)')


FLAG_VARS = re.compile(r'^(BOARD_AVB_\w+|BOARD_SUPER_PARTITION\w*|PRODUCT_USE_DYNAMIC_PARTITIONS|'
                       r'PRODUCT_RETROFIT_DYNAMIC_PARTITIONS|PRODUCT_SUPPORTS_VERITY\w*|PRODUCT_SUPPORTS_BOOT_SIGNER|'
                       r'BOARD_USES_METADATA_PARTITION|AB_OTA_UPDATER|BOARD_\w*VERITY\w*|PRODUCT_\w*VERITY\w*|'
                       r'BOARD_USES_RECOVERY_AS_BOOT|BOARD_\w*_PARTITION_LIST)$')


def check_flags(tree, res):
    for rel, name, _op, val in all_assignments(tree):
        if FLAG_VARS.match(name) and val not in ('', 'false'):
            res.err('flags', '%s sets %s := %s (no AVB, verity, dynamic, metadata or A/B partitions)' % (rel, name, val))
        if name == 'BOARD_KERNEL_CMDLINE':
            res.err('flags', '%s sets BOARD_KERNEL_CMDLINE; the command line is part 02\'s dtb' % rel)
    ap = tree.get('AndroidProducts.mk')
    if ap:
        choices = re.findall(r'lineage_passport-(\w+)', read(ap))
        if not choices:
            res.err('flags', 'AndroidProducts.mk has no lunch choices')
        for c in choices:
            if c not in ('userdebug', 'eng'):
                res.err('flags', 'lunch choice %s: permissive SELinux works only in debuggable builds' % c)


# ---------------------------------------------------------------------------------------------------------------
# Modules, overlays, safety
# ---------------------------------------------------------------------------------------------------------------
MUST_BLOCK = ('qcom-spmi-keypad', 'rmi_core', 'rmi_i2c', 'kpwr-poll')


def check_modules(tree, res, repo):
    bl = tree.get('modules.blocklist')
    if not bl:
        res.err('modules', 'modules.blocklist missing')
        return
    names = []
    for n, raw in enumerate(read(bl).split('\n'), 1):
        if not raw.strip():
            continue
        m = re.match(r'^blocklist ([A-Za-z0-9_-]+)$', raw)
        if not m:
            res.err('modules', 'modules.blocklist:%d: not "blocklist <module>": %r' % (n, raw))
        else:
            names.append(m.group(1))
    for m in MUST_BLOCK:
        if m not in names:
            res.err('modules', 'modules.blocklist does not block %s (part 06: never loaded early)' % m)
    si = os.path.join(repo, 'parts/04-android-tree/build/stage-inputs.sh')
    needed = set()
    if os.path.exists(si):
        m = re.search(r'^NEEDED="([^"]*)"', read(si), re.M)
        if m:
            needed = set(m.group(1).split())
    if not needed:
        res.err('modules', 'build/stage-inputs.sh has no NEEDED list')
    used = set()
    for rel, path in tree.items():
        if not rel.endswith(('.sh', '.rc')) and '/bin/' not in rel and not rel.startswith('boot/'):
            continue
        for raw in read(path).split('\n'):
            if raw.lstrip().startswith('#'):
                continue
            for mm in re.finditer(r'(?:\$\{?(?:M|MODPROBE)\}?|modprobe(?:\s+-[a-z]+(?:\s+/\S+)?)*)\s+([A-Za-z][A-Za-z0-9_-]+)',
                                  raw):
                name = mm.group(1)
                if name not in ('d', 'q', 'b') and not name.startswith('-'):
                    used.add(name)
    for name in sorted(used - needed):
        res.err('modules', 'a script loads %s, but build/stage-inputs.sh does not require it' % name)


def overlay_dirs(tree, env):
    dirs = []
    for rel in mk_files(tree):
        for line in mk_active(read(tree[rel]), tree, env):
            m = ASSIGN.match(line)
            if m and m.group(1) == 'DEVICE_PACKAGE_OVERLAYS':
                for w in expand(m.group(3), env).split():
                    if w.startswith(DEV + '/'):
                        dirs.append(w[len(DEV) + 1:])
    return dirs


def check_overlays(tree, res, env):
    defined = {}  # (file, name) -> [dir]
    for d in overlay_dirs(tree, env):
        for rel in tree:
            if rel.startswith(d + '/') and rel.endswith('.xml'):
                sub = rel[len(d) + 1:]
                for name in re.findall(r'<\w+\s+name="([^"]+)"', read(tree[rel])):
                    defined.setdefault((sub, name), []).append(d)
    exclusive = {'overlay-sw', 'graphics/overlay'}
    for (sub, name), ds in sorted(defined.items()):
        if len(ds) > 1 and set(ds) != exclusive:
            res.err('overlay', '%s %s is defined by %s, which are active together' % (sub, name, ', '.join(ds)))


HOST_FORBIDDEN = re.compile(r'(?<![\w./-])(adb|ssh|scp|dd|diskutil|fastboot)(?=\s)|/dev/(?!null\b|stderr\b|stdout\b|kmsg\b)')
DEVICE_FORBIDDEN = re.compile(r'/dev/block|mmcblk|(?<![\w./-])dd(?=\s)|/sys/module/passport_handoff')


def code_lines(text):
    for n, raw in enumerate(text.split('\n'), 1):
        s = raw.strip()
        if not s or s.startswith('#') or s.startswith('//'):
            continue
        yield n, raw


def check_safety(repo, res):
    part = os.path.join(repo, 'parts/04-android-tree')
    for d, dirs, files in os.walk(part):
        dirs[:] = [x for x in dirs if not x.startswith('.') and x != '__pycache__']
        for fn in files:
            p = os.path.join(d, fn)
            rel = os.path.relpath(p, part).replace(os.sep, '/')
            if fn.endswith(('.md', '.patch', '.pyc')) or fn.startswith('.'):
                continue
            text = read(p)
            # modules.blocklist: libmodprobe's parser was not checked for comment lines, so it has none.
            if fn != 'modules.blocklist' and 'SPDX-License-Identifier' not in '\n'.join(text.split('\n')[:6]):
                res.err('safety', '%s has no SPDX-License-Identifier in its first lines' % rel)
            if rel.startswith('tools/'):
                continue  # this checker names the forbidden words itself
            for n, line in code_lines(text):
                if 'passport_handoff' in line:
                    res.err('safety', '%s:%d writes or names the hand-off driver (part 02 owns it)' % (rel, n))
                if rel.startswith('build/') and fn.endswith('.sh'):
                    code = re.sub(r'"[^"]*"|\'[^\']*\'', '""', line)  # messages may name things
                    if HOST_FORBIDDEN.search(code):
                        res.err('safety', '%s:%d runs a phone or disk command, or touches /dev: %s'
                                % (rel, n, line.strip()))
                if rel.startswith('device/') and (fn.endswith(('.sh', '.rc')) or '/bin/' in rel):
                    if DEVICE_FORBIDDEN.search(line):
                        res.err('safety', '%s:%d touches a block device or the hand-off driver: %s'
                                % (rel, n, line.strip()))
    if 'passport-root' in '\n'.join(read(os.path.join(part, 'device/blackberry/passport', f))
                                    for f in ('BoardConfig.mk', 'device.mk')):
        res.err('safety', 'the label passport-root is reserved for Debian (part 03)')


# ---------------------------------------------------------------------------------------------------------------
def run_checks(repo):
    res = Result()
    tree = assemble(repo, res)
    env = collect_env(tree)
    copies = check_mkrefs(tree, res, env)
    installed, _soong = installed_files(tree, copies, product_packages(tree, env))
    check_rc(tree, res, installed, copies)
    check_ueventd(tree, res)
    layout = check_fstab(tree, res, repo)
    check_sizes(tree, res, layout)
    check_ramdisk(tree, res, copies, installed)
    check_props(tree, res)
    check_flags(tree, res)
    check_modules(tree, res, repo)
    check_overlays(tree, res, env)
    check_safety(repo, res)
    return res, tree


def report(res, tree, verbose=True):
    print('assembled tree: %d files' % len(tree))
    if verbose:
        for c, m in res.notes:
            print('  note  [%s] %s' % (c, m))
    for c, m in res.errors:
        print('  ERROR [%s] %s' % (c, m))
    print('%d error(s), %d note(s)' % (len(res.errors), len(res.notes)))


# ---------------------------------------------------------------------------------------------------------------
# Selftest
# ---------------------------------------------------------------------------------------------------------------
def copy_repo(repo, dst):
    for sub in ('parts/02-boot-glue', 'parts/03-card-layout', 'parts/04-android-tree', 'parts/05-graphics',
                'parts/06-input', 'parts/07-connectivity-power'):
        src = os.path.join(repo, sub)
        if os.path.exists(src):
            shutil.copytree(src, os.path.join(dst, sub), ignore=shutil.ignore_patterns('.*', '__pycache__'))


def edit(path, old, new, count=1):
    text = read(path)
    if old not in text:
        raise AssertionError('selftest mutation target not found in %s: %r' % (path, old))
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text.replace(old, new, count))


def edit_re(path, pattern, new):
    """Replace the first match of a line-anchored pattern (comments mention the same words)."""
    text = read(path)
    t2, n = re.subn(pattern, new, text, count=1, flags=re.M)
    if not n:
        raise AssertionError('selftest mutation pattern not found in %s: %r' % (path, pattern))
    with open(path, 'w', encoding='utf-8') as f:
        f.write(t2)


def append(path, text):
    with open(path, 'a', encoding='utf-8') as f:
        f.write(text)


D4 = 'parts/04-android-tree/device/blackberry/passport/'
MUTATIONS = [
    # (name, mutation(root), check that must fail, text in the message)
    ('copy source missing', lambda r: edit(r + '/' + D4 + 'device.mk', 'rootdir/bin/passport-bringup.sh:',
                                           'rootdir/bin/passport-bringup-gone.sh:'), 'mkref', 'passport-bringup-gone'),
    ('foreach source missing', lambda r: edit(r + '/' + D4 + 'input.mk', 'PASSPORT_INPUT_KL := kpwr-poll',
                                              'PASSPORT_INPUT_KL := no-such-layout kpwr-poll'), 'mkref', 'no-such-layout'),
    ('prop file missing', lambda r: os.remove(r + '/' + D4 + 'vendor.prop'), 'mkref', 'vendor.prop'),
    ('sepolicy dir missing', lambda r: shutil.rmtree(r + '/' + D4 + 'sepolicy'), 'mkref', 'sepolicy'),
    ('part 07 file missing', lambda r: os.remove(r + '/parts/07-connectivity-power/bin/passport-hw.sh'),
     'mkref', 'passport-hw.sh'),
    ('required part 02 file missing', lambda r: os.remove(r + '/parts/02-boot-glue/mb-end-android'), 'map',
     'mb-end-android'),
    ('rc unknown command', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                            '\non boot\n    mkdirr /data/x\n'), 'rc', 'unknown command'),
    ('rc exec without --', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                            '\non boot\n    exec u:r:su:s0 root /system/bin/true\n'), 'rc', '"--"'),
    ('rc bad trigger', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                        '\non boot && fs\n    start adbd\n'), 'rc', 'more than one event'),
    ('rc unknown option', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                           '\nservice x /system/bin/sh\n    usr root\n'), 'rc', 'unknown service option'),
    ('rc duplicate service', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                              '\nservice passport-alive /system/bin/sh\n    disabled\n'), 'rc',
     'passport-alive'),
    ('rc runs uninstalled program', lambda r: append(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                                     '\non boot\n    exec u:r:su:s0 root root -- /system/bin/sh '
                                                     '/vendor/bin/not-installed.sh\n'), 'rc', 'not-installed.sh'),
    ('rc import not installed', lambda r: edit(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                               'import /vendor/etc/init/hw/init.passport.boot.rc',
                                               'import /vendor/etc/init/hw/init.passport.bot.rc'), 'rc', 'bot.rc'),
    ('modalias on', lambda r: edit(r + '/' + D4 + 'rootdir/etc/ueventd.passport.rc', 'modalias_handling disabled',
                                   'modalias_handling enabled'), 'ueventd', 'disabled'),
    ('fstab device moved', lambda r: edit(r + '/parts/03-card-layout/fstab.passport', '/dev/block/mmcblk0p3',
                                          '/dev/block/mmcblk0p4'), 'fstab', 'layout.json says'),
    ('fstab on the eMMC', lambda r: append(r + '/parts/03-card-layout/fstab.passport',
                                           '/dev/block/mmcblk1p1 /mnt/x ext4 ro wait\n'), 'fstab', 'not on the card'),
    ('fstab avb', lambda r: edit(r + '/parts/03-card-layout/fstab.passport', 'wait,first_stage_mount',
                                 'wait,first_stage_mount,avb'), 'fstab', 'forbidden'),
    ('fstab data first stage', lambda r: edit(r + '/parts/03-card-layout/fstab.passport', 'latemount,wait',
                                              'first_stage_mount,wait'), 'fstab', 'latemount'),
    ('size differs', lambda r: edit(r + '/' + D4 + 'BoardConfig.mk', 'BOARD_VENDORIMAGE_PARTITION_SIZE := 536870912',
                                    'BOARD_VENDORIMAGE_PARTITION_SIZE := 536870913'), 'sizes', 'VENDORIMAGE'),
    ('ramdisk extra file', lambda r: edit(r + '/' + D4 + 'device.mk',
                                          '$(LOCAL_PATH)/fstab.passport:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.passport',
                                          '$(LOCAL_PATH)/fstab.passport:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.passport '
                                          '\\\n    $(LOCAL_PATH)/modules.blocklist:$(TARGET_COPY_OUT_RAMDISK)/lib/x'),
     'ramdisk', '/lib'),
    ('ramdisk fstab missing', lambda r: edit(r + '/' + D4 + 'device.mk',
                                             '$(LOCAL_PATH)/fstab.passport:$(TARGET_COPY_OUT_RAMDISK)/fstab.passport \\\n',
                                             ''), 'ramdisk', 'nothing puts'),
    ('ramdisk modules', lambda r: append(r + '/' + D4 + 'BoardConfig.mk',
                                         '\nBOARD_VENDOR_RAMDISK_KERNEL_MODULES := x.ko\n'), 'ramdisk', 'no modules'),
    ('sbin target gone', lambda r: edit(r + '/' + D4 + 'device.mk', 'passport-sbin/reboot:$(TARGET_COPY_OUT_VENDOR)'
                                        '/bin/passport-sbin/reboot', 'passport-sbin/reboot:$(TARGET_COPY_OUT_VENDOR)'
                                        '/bin/reboot'), 'ramdisk', 'reboot'),
    ('kernel built', lambda r: edit_re(r + '/' + D4 + 'BoardConfig.mk', r'^TARGET_NO_KERNEL := true$',
                                       'TARGET_NO_KERNEL := false'), 'ramdisk', 'TARGET_NO_KERNEL'),
    ('memfd off', lambda r: edit(r + '/' + D4 + 'vendor.prop', 'sys.use_memfd=true', 'sys.use_memfd=false'),
     'props', 'use_memfd'),
    ('no vndk', lambda r: edit_re(r + '/' + D4 + 'BoardConfig.mk', r'^BOARD_VNDK_VERSION := current$',
                                  'BOARD_VNDK_VERSION :='), 'props', 'VNDK'),
    ('sdcardfs', lambda r: append(r + '/' + D4 + 'vendor.prop', '\nro.sys.sdcardfs=true\n'), 'props', 'sdcardfs'),
    ('no_fatal', lambda r: append(r + '/' + D4 + 'system.prop', '\ninit.svc_debug.no_fatal.zygote=true\n'),
     'props', 'no_fatal'),
    ('autosuspend', lambda r: edit(r + '/' + D4 + 'rootdir/etc/init.passport.rc',
                                   '    write /sys/power/wake_lock passport-no-suspend\n', ''), 'props', 'wake lock'),
    ('avb on', lambda r: append(r + '/' + D4 + 'BoardConfig.mk', '\nBOARD_AVB_ENABLE := true\n'), 'flags', 'AVB'),
    ('dynamic partitions', lambda r: append(r + '/' + D4 + 'device.mk', '\nPRODUCT_USE_DYNAMIC_PARTITIONS := true\n'),
     'flags', 'DYNAMIC'),
    ('user build', lambda r: edit(r + '/' + D4 + 'AndroidProducts.mk', 'lineage_passport-eng',
                                  'lineage_passport-user'), 'flags', 'lunch choice user'),
    ('blocklist incomplete', lambda r: edit(r + '/' + D4 + 'modules.blocklist', 'blocklist rmi_core\n', ''),
     'modules', 'rmi_core'),
    ('blocklist comment', lambda r: append(r + '/' + D4 + 'modules.blocklist', '# a comment\n'), 'modules',
     'not "blocklist'),
    ('module not staged', lambda r: edit_re(r + '/parts/04-android-tree/build/stage-inputs.sh',
                                            r'^max17042_battery passport-usbin', 'passport-usbin'), 'modules',
     'max17042_battery'),
    ('overlay clash', lambda r: edit(r + '/' + D4 + 'overlay-sw/frameworks/base/packages/SettingsProvider/res/values/'
                                     'defaults.xml', 'def_lockscreen_disabled', 'def_wifi_on'), 'overlay', 'def_wifi_on'),
    ('no spdx', lambda r: edit(r + '/' + D4 + 'system.prop', 'SPDX-License-Identifier', 'Licence'), 'safety', 'SPDX'),
    ('handoff write', lambda r: append(r + '/' + D4 + 'rootdir/bin/passport-bringup.sh',
                                       '\necho 1 > /sys/module/passport_handoff/parameters/alive\n'), 'safety',
     'hand-off'),
    ('host script adb', lambda r: append(r + '/parts/04-android-tree/build/export.sh', '\nadb push x /sdcard\n'),
     'safety', 'phone or disk'),
    ('host script dev', lambda r: append(r + '/parts/04-android-tree/build/export.sh', '\ncat x > /dev/disk4\n'),
     'safety', 'phone or disk'),
    ('device script block', lambda r: append(r + '/' + D4 + 'rootdir/bin/passport-bringup.sh',
                                             '\ncat /dev/block/mmcblk0 > /dev/null\n'), 'safety', 'block device'),
]


def bringup_host_test(repo, tmp):
    """Run passport-bringup.sh with fake getprop, logcat, dmesg, settings, sync, sleep under PB_ROOT."""
    sh = shutil.which('sh')
    script = os.path.join(repo, D4, 'rootdir/bin/passport-bringup.sh')
    fake = os.path.join(tmp, 'fakebin')
    root = os.path.join(tmp, 'pbroot')
    os.makedirs(fake)
    fakes = {
        'getprop': 'echo "${FAKE_FATLOG:-}"',
        'logcat': 'while [ $# -gt 0 ]; do [ "$1" = -f ] && { echo fake-logcat > "$2"; }; shift; done',
        'dmesg': 'echo fake-dmesg',
        'settings': '[ "$1" = get ] && cat "$FAKE_SETTINGS" && exit 0; [ "$1" = put ] && echo "$4" > "$FAKE_SETTINGS"',
        'sync': 'true',
        'sleep': 'true',
    }
    for name, body in fakes.items():
        p = os.path.join(fake, name)
        with open(p, 'w') as f:
            f.write('#!/bin/sh\n' + body + '\n')
        os.chmod(p, 0o755)
    os.makedirs(os.path.join(root, 'dev'))
    fat = os.path.join(root, 'mnt/vendor/passport-fat/android-logs')
    os.makedirs(os.path.join(fat, 'boot-3'))
    with open(os.path.join(fat, 'count'), 'w') as f:
        f.write('3\n')
    settings = os.path.join(tmp, 'settings')
    with open(settings, 'w') as f:
        f.write('null\n')
    env = dict(os.environ, PATH=fake + ':/usr/bin:/bin', PB_ROOT=root, PB_ITERS='2', FAKE_SETTINGS=settings)
    fails = []

    def run(*args, **kw):
        e = dict(env, **kw)
        return subprocess.run([sh, script] + list(args), env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              universal_newlines=True, timeout=30)
    run('logcat')
    if read(os.path.join(fat, 'boot-3/logcat.txt')).strip() != 'fake-logcat':
        fails.append('logcat did not write boot-3/logcat.txt')
    run('dmesg', 'boot_completed;rm')
    if not os.path.exists(os.path.join(fat, 'boot-3/dmesg-boot_completedrm.txt')):
        fails.append('dmesg NAME: name not sanitised or file not written')
    run('ime-default')
    if read(settings).strip() != '1':
        fails.append('ime-default did not set an unset value')
    with open(settings, 'w') as f:
        f.write('0\n')
    run('ime-default')
    if read(settings).strip() != '0':
        fails.append("ime-default overwrote the user's choice")
    os.remove(os.path.join(fat, 'boot-3/logcat.txt'))
    run('logcat', FAKE_FATLOG='0')
    if os.path.exists(os.path.join(fat, 'boot-3/logcat.txt')):
        fails.append('androidboot.passport.fatlog=0 did not turn the FAT log off')
    shutil.rmtree(os.path.join(fat, 'boot-3'))
    run('dmesg', 'x')
    if os.listdir(fat) != ['count']:
        fails.append('wrote something although the boot folder is missing')
    if run('bogus').returncode != 2:
        fails.append('unknown command did not exit 2')
    if 'passport-bringup:' not in read(os.path.join(root, 'dev/kmsg')):
        fails.append('nothing written to the (fake) kernel log')
    return fails


def selftest(repo):
    ok = True
    res, tree = run_checks(repo)
    if res.errors:
        print('selftest: the real tree must pass first:')
        report(res, tree, verbose=False)
        return 1
    print('selftest: real tree passes (%d files, %d notes)' % (len(tree), len(res.notes)))
    for name, mutate, check, text in MUTATIONS:
        tmp = tempfile.mkdtemp(prefix='check-tree-')
        try:
            copy_repo(repo, tmp)
            mutate(tmp)
            r, _t = run_checks(tmp)
            if r.has(check, text):
                print('  ok    %-30s caught by [%s]' % (name, check))
            else:
                ok = False
                print('  FAIL  %-30s not caught by [%s] (%r); errors: %s' % (name, check, text, r.errors[:3]))
        finally:
            shutil.rmtree(tmp)
    tmp = tempfile.mkdtemp(prefix='check-tree-')
    try:
        # The tree must still pass without the optional parts (05, 06, 07 not landed yet).
        copy_repo(repo, tmp)
        for p in OPTIONAL.values():
            shutil.rmtree(os.path.join(tmp, 'parts', p), ignore_errors=True)
        r, _t = run_checks(tmp)
        if r.errors:
            ok = False
            print('  FAIL  without parts 05-07: %s' % r.errors[:5])
        else:
            print('  ok    %-30s passes without parts 05, 06, 07' % 'optional parts absent')
        fails = bringup_host_test(repo, tmp)
        for f in fails:
            ok = False
            print('  FAIL  passport-bringup.sh: %s' % f)
        if not fails:
            print('  ok    %-30s host test with fake commands' % 'passport-bringup.sh')
    finally:
        shutil.rmtree(tmp)
    for script in ('rootdir/bin/passport-bringup.sh', 'rootdir/bin/passport-sbin/reboot',
                   'rootdir/bin/passport-sbin/poweroff'):
        r = subprocess.run([shutil.which('sh'), '-n', os.path.join(repo, D4, script)])
        if r.returncode:
            ok = False
            print('  FAIL  sh -n %s' % script)
    print('selftest: %s (%d mutations)' % ('PASS' if ok else 'FAIL', len(MUTATIONS)))
    return 0 if ok else 1


def main(argv):
    ap = argparse.ArgumentParser(prog='check-tree.py', description=__doc__.split('\n')[0])
    ap.add_argument('cmd', choices=['check', 'selftest'])
    ap.add_argument('--repo', default=REPO_DEFAULT, help='repository root (passport-android/)')
    ap.add_argument('-q', '--quiet', action='store_true', help='errors only')
    a = ap.parse_args(argv)
    repo = os.path.abspath(a.repo)
    if a.cmd == 'selftest':
        return selftest(repo)
    res, tree = run_checks(repo)
    report(res, tree, verbose=not a.quiet)
    return 1 if res.errors else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
