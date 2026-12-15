#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# cardplan.py: plan and check the microSD card layout for Android on the BlackBerry Passport.
# Standard library only (Python 3.9 or later: ast.unparse). Part 03 of passport-android.
#
# This tool never opens, reads or writes a device, and never writes any file. It reads
# layout.json and fstab.passport (ordinary files; a path under /dev, /sys or /proc is refused),
# computes a partition plan for a card size given as a number, builds the MBR and EBR sectors in
# memory, and prints. The selftest checks this source for calls that could write (see
# static_safety_errors) so that it stays that way.
#
# The card is written elsewhere: on the phone, inside the initrd (part 02 wrapper / part 08 app),
# after the target checks of check_target() below, which are the reference for that writer.
#
# Layout (layout.json; DESIGN.md has the reasons)
#   MBR, disk signature fixed; p1 at 1 MiB exactly as Passport Linux's install-card puts it, everything
#   after it aligned to 4 MiB; the last 4 MiB of the card unused
#   p1  FAT32 LBA (0x0c)  1 GiB    BB10 sees it: downloads, logs, install marker
#   p2  Linux (0x83)      4 GiB    system
#   p3  Linux (0x83)      512 MiB  vendor
#   p4  extended (0x0f)            container of p5, p6
#   p5  Linux (0x83)      rest     userdata (min 4 GiB)
#   p6  Linux (0x83)      N MiB    passport-root (Debian), only with --debian-mib N, at the card's end
#
# Usage
#   cardplan.py plan   (--card-bytes N | --card-mib M | --card-gb G) [--debian-mib N] [--json]
#   cardplan.py tables (--card-bytes N | ...) [--debian-mib N]   MBR and EBR sectors as hex (review only)
#   cardplan.py check-fstab                                       layout.json and fstab.passport agree
#   cardplan.py check-target --name mmcblk0 --type SD --sysfs-path P --size-bytes N --card-bytes N
#                                                                 the writer's target rules on given values
#   cardplan.py selftest
#   Options for every command: --layout PATH, --fstab PATH (default: beside this file)
# Exit status: 0 ok, 1 refused or check failed, 2 usage.
import argparse
import ast
import json
import os
import re
import struct
import sys

MIB = 1 << 20
SECTOR = 512
SECTORS_PER_MIB = MIB // SECTOR
MBR_LBA_LIMIT = 0xFFFFFFFF
EXTENDED_TYPES = (0x05, 0x0F, 0x85)
HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_LAYOUT = os.path.join(HERE, 'layout.json')
DEFAULT_FSTAB = os.path.join(HERE, 'fstab.passport')
FORBIDDEN_PREFIXES = ('/dev/', '/sys/', '/proc/')


class Refused(Exception):
    """A plan or check refused; the message says why."""


# ---------------------------------------------------------------------------
# Reading inputs (ordinary files only)
# ---------------------------------------------------------------------------
def read_text_file(path):
    real = os.path.realpath(path)
    if real.startswith(FORBIDDEN_PREFIXES) or real in ('/dev', '/sys', '/proc'):
        raise Refused('%s: refusing to read anything under /dev, /sys or /proc' % path)
    if not os.path.isfile(real):
        raise Refused('%s: not an ordinary file' % path)
    with open(real, 'r', encoding='utf-8') as f:
        return f.read()


def load_layout(path):
    try:
        doc = json.loads(read_text_file(path))
    except ValueError as e:
        raise Refused('%s: not valid JSON: %s' % (path, e))
    errs = layout_doc_errors(doc)
    if errs:
        raise Refused('%s:\n  %s' % (path, '\n  '.join(errs)))
    return doc


def parts_by_number(doc):
    return {p['number']: p for p in doc['partitions']}


def layout_doc_errors(doc):
    """Structure of layout.json that the planner relies on."""
    errs = []
    if doc.get('table') != 'mbr':
        errs.append('table must be "mbr"')
    try:
        sig = int(doc.get('disk_signature', ''), 16)
        if not 0 < sig <= 0xFFFFFFFF:
            errs.append('disk_signature out of range')
    except (TypeError, ValueError):
        errs.append('disk_signature must be a hex string')
    if not isinstance(doc.get('align_mib'), int) or doc['align_mib'] < 1:
        errs.append('align_mib must be a positive integer')
    if doc.get('p1_start_mib') != 1:
        errs.append('p1_start_mib must be 1 (Passport Linux\'s p1 starts at sector 2048)')
    if not isinstance(doc.get('tail_reserve_mib'), int) or doc['tail_reserve_mib'] < 0:
        errs.append('tail_reserve_mib must be a non-negative integer')
    ps = doc.get('partitions')
    if not isinstance(ps, list):
        return errs + ['partitions must be a list']
    nums = [p.get('number') for p in ps]
    if nums != [1, 2, 3, 4, 5, 6]:
        errs.append('partitions must be numbered 1 to 6 in order (got %r)' % nums)
        return errs
    pb = parts_by_number(doc)
    expect_kind = {1: 'primary', 2: 'primary', 3: 'primary', 4: 'extended', 5: 'logical', 6: 'logical'}
    for n, k in expect_kind.items():
        if pb[n].get('kind') != k:
            errs.append('p%d must be %s' % (n, k))
    for n in (1, 2, 3):
        if not isinstance(pb[n].get('size_mib'), int) or pb[n]['size_mib'] <= 0:
            errs.append('p%d needs a fixed positive size_mib' % n)
    if pb[4].get('size_mib') != 'container':
        errs.append('p4 size_mib must be "container"')
    if pb[5].get('size_mib') != 'rest':
        errs.append('p5 size_mib must be "rest"')
    if pb[6].get('size_mib') != 'debian' or not pb[6].get('optional'):
        errs.append('p6 must be the optional Debian partition (size_mib "debian", optional true)')
    if pb[1].get('mbr_type') != '0x0c' or pb[1].get('fs') != 'vfat':
        errs.append('p1 must be FAT32 LBA (0x0c, vfat): BB10 reads it')
    if pb[4].get('mbr_type') not in ('0x05', '0x0f'):
        errs.append('p4 must have an extended partition type')
    for n in (2, 3, 5, 6):
        if pb[n].get('mbr_type') != '0x83' or pb[n].get('fs') != 'ext4':
            errs.append('p%d must be Linux (0x83) ext4' % n)
    # Debian's initrd finds its root with findfs LABEL=passport-root: only p6 may carry that label.
    for n in (1, 2, 3, 4, 5):
        if (pb[n].get('label') or '').lower() == 'passport-root':
            errs.append('p%d must not carry the label passport-root (Debian would boot from it)' % n)
    if pb[6].get('label') != 'passport-root':
        errs.append('p6 label must be passport-root (Debian finds its root by it)')
    for n in (5, 6):
        if not isinstance(pb[n].get('min_mib'), int) or pb[n]['min_mib'] <= 0:
            errs.append('p%d needs min_mib' % n)
    if not isinstance(doc.get('debian_default_mib'), int) or doc['debian_default_mib'] < pb[6].get('min_mib', 0):
        errs.append('debian_default_mib must be at least p6 min_mib')
    host = doc.get('sd_host', {})
    if host.get('dt_label') != 'sdhc_2' or host.get('platform_device', '').split('/')[-1] != 'f98a4900.mmc':
        errs.append('sd_host must be sdhc_2 (f98a4900.mmc), the microSD host')
    alias = host.get('dt_alias', '')
    m = re.fullmatch(r'mmc(\d+)', alias)
    if not m or host.get('whole_card') != 'mmcblk' + m.group(1):
        errs.append('sd_host.whole_card must be mmcblk<N> for dt_alias mmc<N>')
    if doc.get('android_block_prefix') != '/dev/block/%sp' % host.get('whole_card'):
        errs.append('android_block_prefix must be /dev/block/<whole_card>p')
    return errs


# ---------------------------------------------------------------------------
# Plan
# ---------------------------------------------------------------------------
def card_bytes_from_args(a):
    given = [x for x in (a.card_bytes, a.card_mib, a.card_gb) if x is not None]
    if len(given) != 1:
        raise Refused('give exactly one of --card-bytes, --card-mib, --card-gb')
    if a.card_bytes is not None:
        return a.card_bytes
    if a.card_mib is not None:
        return a.card_mib * MIB
    return int(a.card_gb * 1000 ** 3) // SECTOR * SECTOR   # vendors' GB: 10^9 bytes


def _up(v, a):
    return (v + a - 1) // a * a


def make_plan(doc, card_bytes, debian_mib=0):
    """Partition plan for a card of card_bytes. debian_mib 0: Android only (no p6).
    Raises Refused when the card is too small or the request is invalid."""
    if not isinstance(card_bytes, int) or card_bytes <= 0:
        raise Refused('card size must be a positive number of bytes')
    if card_bytes % SECTOR:
        raise Refused('card size %d is not a multiple of 512' % card_bytes)
    if card_bytes // SECTOR > MBR_LBA_LIMIT:
        raise Refused('card of %d bytes is past the 2 TiB limit of an MBR' % card_bytes)
    a = doc['align_mib']
    pb = parts_by_number(doc)
    if debian_mib < 0:
        raise Refused('--debian-mib must not be negative')
    if debian_mib and debian_mib < pb[6]['min_mib']:
        raise Refused('Debian partition %d MiB is below its minimum %d MiB' % (debian_mib, pb[6]['min_mib']))
    card_mib = card_bytes // MIB
    usable_end = (card_mib - doc['tail_reserve_mib']) // a * a

    parts = []

    def add(n, start, mib, ebr_mib=None):
        p = pb[n]
        parts.append({'number': n, 'name': p['name'], 'kind': p['kind'], 'type': int(p['mbr_type'], 16),
                      'fs': p['fs'], 'label': p['label'], 'mount': p['mount'],
                      'start_mib': start, 'mib': mib, 'ebr_mib': ebr_mib,
                      'start_lba': start * SECTORS_PER_MIB, 'sectors': mib * SECTORS_PER_MIB})

    cur = doc['p1_start_mib']                 # p1 where Passport Linux has it; the rest on alignment boundaries
    for n in (1, 2, 3):
        start = cur if n == 1 else _up(cur, a)
        mib = pb[n]['size_mib'] if n == 1 else _up(pb[n]['size_mib'], a)
        add(n, start, mib)
        cur = start + mib
    ext_start = _up(cur, a)
    p5_ebr = ext_start
    p5_start = p5_ebr + a                     # each logical partition: its EBR, then one alignment unit later the data
    if debian_mib:
        p6_mib = _up(debian_mib, a)
        p6_start = usable_end - p6_mib
        p6_ebr = p6_start - a
        p5_mib = p6_ebr - p5_start
    else:
        p5_mib = usable_end - p5_start
    need = None
    if p5_mib < pb[5]['min_mib']:
        need = (p5_start + pb[5]['min_mib'] + (a + _up(debian_mib, a) if debian_mib else 0)
                + doc['tail_reserve_mib'])
        raise Refused('card is too small: %d MiB; this layout%s needs at least %d MiB (userdata would be %d MiB, minimum %d)'
                      % (card_mib, ' with Debian (%d MiB)' % debian_mib if debian_mib else '', need,
                         max(p5_mib, 0), pb[5]['min_mib']))
    add(4, ext_start, usable_end - ext_start)
    add(5, p5_start, p5_mib, ebr_mib=p5_ebr)
    if debian_mib:
        add(6, p6_start, p6_mib, ebr_mib=p6_ebr)
    plan = {'card_bytes': card_bytes, 'card_mib': card_mib, 'align_mib': a,
            'tail_reserve_mib': doc['tail_reserve_mib'], 'usable_end_mib': usable_end, 'p1_start_mib': doc['p1_start_mib'],
            'disk_signature': int(doc['disk_signature'], 16), 'debian_mib': debian_mib,
            'partitions': parts}
    errs = plan_errors(plan)
    if errs:
        raise Refused('plan check failed:\n  ' + '\n  '.join(errs))
    return plan


def min_card_mib(doc, debian_mib=0):
    """Smallest card (whole MiB) the layout accepts, found by the planner itself."""
    lo, hi = 1, 1 << 21
    while lo < hi:
        mid = (lo + hi) // 2
        try:
            make_plan(doc, mid * MIB, debian_mib)
            hi = mid
        except Refused:
            lo = mid + 1
    return lo


def plan_errors(plan):
    """Alignment, overlap and bounds. Independent of how make_plan computed the numbers."""
    errs = []
    a = plan['align_mib']
    card_sectors = plan['card_bytes'] // SECTOR
    ps = plan['partitions']
    by_n = {p['number']: p for p in ps}
    for p in ps:
        n = p['number']
        if p['start_lba'] != p['start_mib'] * SECTORS_PER_MIB or p['sectors'] != p['mib'] * SECTORS_PER_MIB:
            errs.append('p%d: LBA and MiB values disagree' % n)
        if n == 1:
            if p['start_mib'] != plan['p1_start_mib']:
                errs.append('p1: must start at MiB %d' % plan['p1_start_mib'])
        elif p['start_mib'] % a or p['mib'] % a:
            errs.append('p%d: not aligned to %d MiB' % (n, a))
        if p['mib'] <= 0:
            errs.append('p%d: size is zero or negative' % n)
        if p['start_lba'] + p['sectors'] > card_sectors:
            errs.append('p%d: extends past the end of the card' % n)
        if p['start_lba'] + p['sectors'] > MBR_LBA_LIMIT:
            errs.append('p%d: past the 32-bit LBA limit of the MBR' % n)
        if p['start_mib'] + p['mib'] > plan['usable_end_mib']:
            errs.append('p%d: reaches into the tail reserve' % n)
    if sorted(by_n) not in ([1, 2, 3, 4, 5], [1, 2, 3, 4, 5, 6]):
        errs.append('partitions must be 1 to 5, or 1 to 6')
        return errs
    # Primaries 1, 2, 3 and the extended container 4 must not overlap each other or sector 0.
    prev_end = 1
    for n in (1, 2, 3, 4):
        p = by_n[n]
        if p['start_lba'] < prev_end:
            errs.append('p%d: overlaps the MBR or the partition before it' % n)
        prev_end = p['start_lba'] + p['sectors']
    if by_n[1]['type'] != 0x0C:
        errs.append('p1 must be FAT32 LBA (0x0c)')
    if by_n[4]['type'] not in EXTENDED_TYPES:
        errs.append('p4 must be an extended partition')
    ext = by_n[4]
    ext_end = ext['start_lba'] + ext['sectors']
    prev_end = ext['start_lba']
    for n in (5, 6):
        if n not in by_n:
            continue
        p = by_n[n]
        ebr = p['ebr_mib'] * SECTORS_PER_MIB
        if ebr < prev_end:
            errs.append('p%d: its EBR overlaps the partition before it' % n)
        if not ext['start_lba'] <= ebr < p['start_lba']:
            errs.append('p%d: its EBR must lie inside the extended partition, before the data' % n)
        if p['start_lba'] + p['sectors'] > ext_end:
            errs.append('p%d: extends past the extended partition' % n)
        prev_end = p['start_lba'] + p['sectors']
    if by_n[5]['ebr_mib'] != ext['start_mib']:
        errs.append('the first EBR must be the first sector of the extended partition')
    return errs


# ---------------------------------------------------------------------------
# MBR and EBR sectors (built in memory; printed for review, never written by this tool)
# ---------------------------------------------------------------------------
def _entry(ptype, start, count):
    # status 0 (nothing bootable), CHS "use LBA" (fe ff ff), as Passport Linux's install-card does
    return struct.pack('<B3sB3sII', 0, b'\xfe\xff\xff', ptype, b'\xfe\xff\xff', start, count)


def build_tables(plan):
    """{lba: 512 bytes} for the MBR and every EBR. The MBR's bytes before offset 440 are zero; a
    writer that keeps a card's old boot code (as install-card does) writes from offset 440 on."""
    by_n = {p['number']: p for p in plan['partitions']}
    mbr = bytearray(SECTOR)
    struct.pack_into('<I', mbr, 0x1B8, plan['disk_signature'])
    for i, n in enumerate((1, 2, 3, 4)):
        p = by_n[n]
        mbr[0x1BE + 16 * i:0x1BE + 16 * (i + 1)] = _entry(p['type'], p['start_lba'], p['sectors'])
    mbr[510:512] = b'\x55\xaa'
    out = {0: bytes(mbr)}
    ext_lba = by_n[4]['start_lba']
    logicals = [by_n[n] for n in (5, 6) if n in by_n]
    for i, p in enumerate(logicals):
        ebr_lba = p['ebr_mib'] * SECTORS_PER_MIB
        e = bytearray(SECTOR)
        # entry 1: the logical partition, relative to this EBR
        e[0x1BE:0x1CE] = _entry(p['type'], p['start_lba'] - ebr_lba, p['sectors'])
        if i + 1 < len(logicals):
            q = logicals[i + 1]
            q_ebr = q['ebr_mib'] * SECTORS_PER_MIB
            # entry 2: the next EBR, relative to the start of the extended partition
            e[0x1CE:0x1DE] = _entry(0x05, q_ebr - ext_lba, q['start_lba'] + q['sectors'] - q_ebr)
        e[510:512] = b'\x55\xaa'
        out[ebr_lba] = bytes(e)
    return out


def parse_tables(sectors):
    """Read partitions back from {lba: bytes} the way Linux's msdos parser numbers them:
    primaries 1 to 4, logical partitions from 5 in chain order. Independent of build_tables."""
    mbr = sectors.get(0)
    if mbr is None or mbr[510:512] != b'\x55\xaa':
        raise Refused('no MBR signature')
    found = []
    ext = None
    for i in range(4):
        _st, _c0, t, _c1, lba, n = struct.unpack_from('<B3sB3sII', mbr, 0x1BE + 16 * i)
        if t == 0:
            continue
        found.append({'number': i + 1, 'type': t, 'start_lba': lba, 'sectors': n})
        if t in EXTENDED_TYPES:
            if ext is not None:
                raise Refused('more than one extended partition')
            ext = lba
    if ext is not None:
        ebr, number, seen = ext, 5, set()
        while True:
            if ebr in seen or len(seen) > 64:
                raise Refused('EBR chain loops')
            seen.add(ebr)
            s = sectors.get(ebr)
            if s is None or s[510:512] != b'\x55\xaa':
                raise Refused('EBR at LBA %d missing or without signature' % ebr)
            nxt = None
            for i in range(4):
                _st, _c0, t, _c1, lba, n = struct.unpack_from('<B3sB3sII', s, 0x1BE + 16 * i)
                if t == 0:
                    continue
                if t in EXTENDED_TYPES:
                    nxt = ext + lba
                else:
                    found.append({'number': number, 'type': t, 'start_lba': ebr + lba, 'sectors': n})
                    number += 1
            if nxt is None:
                break
            ebr = nxt
    sig = struct.unpack_from('<I', mbr, 0x1B8)[0]
    return sig, found


# ---------------------------------------------------------------------------
# fstab
# ---------------------------------------------------------------------------
def parse_fstab(text):
    entries = []
    for ln, line in enumerate(text.splitlines(), 1):
        s = line.strip()
        if not s or s.startswith('#'):
            continue
        f = s.split()
        if len(f) != 5:
            raise Refused('fstab line %d: expected 5 fields, got %d' % (ln, len(f)))
        entries.append({'line': ln, 'src': f[0], 'mount': f[1], 'type': f[2],
                        'options': f[3].split(','), 'flags': f[4].split(',')})
    return entries


def fstab_errors(doc, entries):
    """layout.json and fstab.passport must agree."""
    errs = []
    prefix = doc['android_block_prefix']
    pb = parts_by_number(doc)
    card_entries = [e for e in entries if e['src'].startswith('/dev/block/mmcblk')]
    other = [e for e in entries if e not in card_entries]
    for e in other:
        if not e['src'].startswith('/dev/block/zram'):
            errs.append('fstab line %d: %s is neither on the card nor zram' % (e['line'], e['src']))
    for e in card_entries:
        m = re.fullmatch(re.escape(prefix) + r'(\d+)', e['src'])
        if not m:
            errs.append('fstab line %d: %s does not use the layout\'s prefix %s<N>' % (e['line'], e['src'], prefix))
            continue
        n = int(m.group(1))
        p = pb.get(n)
        if p is None:
            errs.append('fstab line %d: partition %d is not in the layout' % (e['line'], n))
            continue
        if p['mount'] is None:
            errs.append('fstab line %d: p%d (%s) must not be in Android\'s fstab' % (e['line'], n, p['name']))
            continue
        if e['mount'] != p['mount']:
            errs.append('fstab line %d: p%d is mounted on %s, layout says %s' % (e['line'], n, e['mount'], p['mount']))
        if e['type'] != p['fs']:
            errs.append('fstab line %d: p%d type %s, layout says %s' % (e['line'], n, e['type'], p['fs']))
    mounted = {}
    for e in card_entries:
        mounted.setdefault(e['mount'], []).append(e)
    for p in doc['partitions']:
        if p['mount'] is None:
            continue
        es = mounted.get(p['mount'], [])
        if len(es) != 1:
            errs.append('%s (p%d) must have exactly one fstab line, has %d' % (p['mount'], p['number'], len(es)))
            continue
        e = es[0]
        if p['mount'] in ('/system', '/vendor'):
            for fl in ('first_stage_mount', 'wait'):
                if fl not in e['flags']:
                    errs.append('%s needs the fs_mgr flag %s' % (p['mount'], fl))
            if 'ro' not in e['options']:
                errs.append('%s must be mounted ro' % p['mount'])
        if p['mount'] == '/data':
            if 'first_stage_mount' in e['flags']:
                errs.append('/data must not be first_stage_mount (mount_all mounts it)')
            for fl in ('latemount', 'wait', 'formattable'):
                if fl not in e['flags']:
                    errs.append('/data needs the fs_mgr flag %s' % fl)
    if not any(e['mount'] == '/system' for e in card_entries):
        errs.append('no /system line (system-as-root needs it)')
    return errs


# ---------------------------------------------------------------------------
# The writer's target rules (reference for the phone-side writer of parts 02 / 08)
# ---------------------------------------------------------------------------
def check_target(doc, name, card_type, sysfs_path, size_bytes, planned_bytes):
    """Reasons to refuse a block device as the card to write. Empty list: acceptable.
    name         kernel name, e.g. mmcblk0 (from /sys/block)
    card_type    contents of /sys/block/<name>/device/type ("SD" for a microSD card, "MMC" for eMMC)
    sysfs_path   realpath of /sys/block/<name>
    size_bytes   size of the device now; planned_bytes: the size the plan was made for"""
    host = doc['sd_host']
    sd_leaf = host['platform_device'].split('/')[-1]
    emmc_unit = host['emmc_dt_node_never_used'].split('@')[-1]
    r = []
    if not re.fullmatch(r'mmcblk\d+', name or ''):
        r.append('%r is not a whole MMC disk (partitions, boot and rpmb areas are refused)' % name)
    if name != host['whole_card']:
        r.append('%r is not %s, the name the Android fstab uses' % (name, host['whole_card']))
    if card_type != 'SD':
        r.append('card type is %r, not SD' % card_type)
    if emmc_unit in (sysfs_path or ''):
        r.append('device is on the eMMC host %s' % emmc_unit)
    if '/%s/' % sd_leaf not in (sysfs_path or ''):
        r.append('device is not under the microSD host %s' % sd_leaf)
    if not isinstance(size_bytes, int) or size_bytes <= 0:
        r.append('size unknown')
    elif size_bytes != planned_bytes:
        r.append('size %s differs from the planned card size %s' % (size_bytes, planned_bytes))
    return r


# ---------------------------------------------------------------------------
# Static check of this file: nothing in it may write or open a device
# ---------------------------------------------------------------------------
FORBIDDEN_MODULES = {'subprocess', 'shutil', 'fcntl', 'mmap', 'ctypes', 'socket', 'tempfile', 'pty'}
# Any call of these attribute names is refused, whatever the object (str.replace is not among them).
FORBIDDEN_ATTRS = {'write', 'writelines', 'write_text', 'write_bytes', 'touch', 'truncate', 'ioctl', 'mknod',
                   'symlink_to', 'hardlink_to', 'unlink', 'rmdir', 'chmod'}
# Every os.* call is refused except these read-only ones.
ALLOWED_OS_CALLS = {'os.path.realpath', 'os.path.isfile', 'os.path.abspath', 'os.path.dirname', 'os.path.join'}
ALLOWED_WRITE_ATTR_OWNERS = {'sys.stdout', 'sys.stderr'}


def static_safety_errors(source):
    errs = []
    tree = ast.parse(source)
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for al in node.names:
                if al.name.split('.')[0] in FORBIDDEN_MODULES:
                    errs.append('line %d: imports %s' % (node.lineno, al.name))
        elif isinstance(node, ast.ImportFrom):
            if (node.module or '').split('.')[0] in FORBIDDEN_MODULES:
                errs.append('line %d: imports from %s' % (node.lineno, node.module))
        elif isinstance(node, ast.Call):
            f = node.func
            if isinstance(f, ast.Name) and f.id == 'open':
                mode = None
                if len(node.args) >= 2:
                    mode = node.args[1]
                for kw in node.keywords:
                    if kw.arg == 'mode':
                        mode = kw.value
                if not (isinstance(mode, ast.Constant) and mode.value in ('r', 'rb')):
                    errs.append('line %d: open() without a literal read-only mode' % node.lineno)
            elif isinstance(f, ast.Attribute):
                owner = ast.unparse(f.value)
                full = owner + '.' + f.attr
                if f.attr in FORBIDDEN_ATTRS and not (f.attr == 'write' and owner in ALLOWED_WRITE_ATTR_OWNERS):
                    errs.append('line %d: call to %s' % (node.lineno, full))
                elif (owner == 'os' or owner.startswith('os.')) and full not in ALLOWED_OS_CALLS:
                    errs.append('line %d: call to %s' % (node.lineno, full))
    return errs


# ---------------------------------------------------------------------------
# Output
# ---------------------------------------------------------------------------
def say(text=''):
    sys.stdout.write(text + '\n')


def show_plan(plan):
    say('card: %d bytes = %d MiB; usable to MiB %d (last %d MiB unused); MBR signature 0x%08x'
        % (plan['card_bytes'], plan['card_mib'], plan['usable_end_mib'], plan['tail_reserve_mib'],
           plan['disk_signature']))
    say('%-3s %-14s %-9s %-5s %10s %10s %12s %12s  %-6s %-15s %s'
        % ('p', 'name', 'kind', 'type', 'start MiB', 'size MiB', 'start LBA', 'sectors', 'fs', 'label', 'mount'))
    for p in plan['partitions']:
        say('%-3d %-14s %-9s 0x%02x  %10d %10d %12d %12d  %-6s %-15s %s'
            % (p['number'], p['name'], p['kind'], p['type'], p['start_mib'], p['mib'], p['start_lba'],
               p['sectors'], p['fs'] or '-', p['label'] or '-', p['mount'] or '-'))
    for p in plan['partitions']:
        if p['ebr_mib'] is not None:
            say('EBR of p%d at LBA %d (MiB %d)' % (p['number'], p['ebr_mib'] * SECTORS_PER_MIB, p['ebr_mib']))


def show_tables(tables):
    for lba in sorted(tables):
        say('LBA %d (byte offset %d), bytes 440 to 511:' % (lba, lba * SECTOR))
        b = tables[lba][440:]
        for off in range(0, len(b), 16):
            say('  %3d: %s' % (440 + off, ' '.join('%02x' % x for x in b[off:off + 16])))


# ---------------------------------------------------------------------------
# Self-test
# ---------------------------------------------------------------------------
def selftest(layout_path, fstab_path):
    results = []

    def check(label, ok, detail=''):
        results.append(bool(ok))
        say('%s  %s%s' % ('PASS' if ok else 'FAIL', label, ('  (' + detail + ')') if detail and not ok else ''))

    def refused(fn, *args):
        try:
            fn(*args)
        except Refused as e:
            return str(e)
        return None

    # 1. this file cannot write or open a device
    src = read_text_file(os.path.abspath(__file__))
    errs = static_safety_errors(src)
    check('source: no writing calls, no device access, read-only open() only', not errs, '; '.join(errs))
    bad = ("import subprocess\nopen('/dev/mmcblk0', 'wb').write(b'x')\nos.remove('x')\n"
           "open('f')\nimport shutil\nos.open('/dev/x', 1)\n")
    check('source check: catches all seven writing patterns of a bad sample', len(static_safety_errors(bad)) == 7,
          '; '.join(static_safety_errors(bad)))
    check('inputs: refuses a path under /dev', refused(read_text_file, '/dev/null') is not None)
    check('inputs: refuses a path under /sys', refused(read_text_file, '/sys/block/mmcblk0/size') is not None)

    # 2. layout.json itself
    doc = load_layout(layout_path)
    check('layout.json: structure', not layout_doc_errors(doc))
    broken = json.loads(json.dumps(doc))
    broken['partitions'][1]['label'] = 'passport-root'
    check('layout check: refuses passport-root on an Android partition', layout_doc_errors(broken))
    broken = json.loads(json.dumps(doc))
    broken['partitions'][0]['mbr_type'] = '0x83'
    check('layout check: refuses a p1 that is not FAT32', layout_doc_errors(broken))
    broken = json.loads(json.dumps(doc))
    broken['sd_host']['platform_device'] = 'soc/f9824900.mmc'
    check('layout check: refuses the eMMC host as the card host', layout_doc_errors(broken))

    # 3. fstab.passport and layout.json agree
    entries = parse_fstab(read_text_file(fstab_path))
    errs = fstab_errors(doc, entries)
    check('fstab.passport agrees with layout.json', not errs, '; '.join(errs))
    pb = parts_by_number(doc)
    srcs = {e['mount']: e['src'] for e in entries}
    for n in (2, 3, 5):
        check('fstab: %s is %s%d' % (pb[n]['mount'], doc['android_block_prefix'], n),
              srcs.get(pb[n]['mount']) == '%s%d' % (doc['android_block_prefix'], n))
    # the agreement check must catch disagreements (mutations of the real fstab)
    real = read_text_file(fstab_path)
    mutations = [
        ('data on p4 (the extended container)', real.replace('mmcblk0p5   /data', 'mmcblk0p4   /data')),
        ('vendor without first_stage_mount', real.replace('wait,first_stage_mount\n/dev/block/mmcblk0p5',
                                                          'wait\n/dev/block/mmcblk0p5')),
        ('system on mmcblk1', real.replace('/dev/block/mmcblk0p2', '/dev/block/mmcblk1p2')),
        ('system as f2fs', real.replace('/system      ext4', '/system      f2fs')),
        ('Debian root mounted', real + '/dev/block/mmcblk0p6 /mnt/debian ext4 ro wait\n'),
        ('/data line missing', '\n'.join(l for l in real.splitlines() if ' /data ' not in l) + '\n'),
        ('/data in first stage', real.replace('latemount,wait,check,formattable',
                                              'first_stage_mount,latemount,wait,check,formattable')),
    ]
    for label, text in mutations:
        check('fstab check: catches %s' % label, text != real and fstab_errors(doc, parse_fstab(text)))
    moved = json.loads(json.dumps(doc))
    moved['partitions'][2]['mount'] = '/odm'
    check('fstab check: catches a layout change the fstab did not follow', fstab_errors(moved, entries))

    # 4. plans for real card sizes (bytes as such cards report them)
    cards = {'4 GB': 3_965_190_144, '8 GB': 7_948_206_080, '16 GB': 15_931_539_456,
             '32 GB': 31_914_983_424, '64 GB': 63_864_569_856, '128 GB': 127_865_454_592,
             '1 TB': 1_000_204_886_016}
    android_min = min_card_mib(doc)
    shared_min = min_card_mib(doc, doc['debian_default_mib'])
    check('minimum card, Android only: %d MiB' % android_min,
          refused(make_plan, doc, android_min * MIB) is None
          and refused(make_plan, doc, (android_min - 1) * MIB) is not None)
    check('minimum card, shared with Debian %d MiB: %d MiB' % (doc['debian_default_mib'], shared_min),
          shared_min > android_min and refused(make_plan, doc, (shared_min - 1) * MIB, doc['debian_default_mib']))
    # Expected by hand from the sizes in layout.json: Android only needs 1 + 1024 (+3 to align) + 4096 + 512 + 4 (EBR)
    # + 4096 + 4 (tail) = 9740 MiB; shared with an 8 GiB Debian root, 4 + 8192 MiB more = 17936 MiB.
    check('minimums match the hand computation (9740 / 17936 MiB)', (android_min, shared_min) == (9740, 17936),
          '%d / %d' % (android_min, shared_min))
    expect = {('4 GB', 0): False, ('8 GB', 0): False, ('16 GB', 0): True, ('32 GB', 0): True,
              ('16 GB', 1): False, ('32 GB', 1): True}
    for label, b in cards.items():
        for deb in (0, doc['debian_default_mib']):
            r = refused(make_plan, doc, b, deb)
            want_ok = expect.get((label, 1 if deb else 0), b // MIB >= (shared_min if deb else android_min))
            check('%s card, %s: %s' % (label, 'shared' if deb else 'Android only', 'planned' if want_ok else 'refused'),
                  (r is None) == want_ok, r or '')
    r = refused(make_plan, doc, cards['8 GB'])
    check('too-small refusal names the size needed', r is not None and 'needs at least' in r, r or '')
    check('refuses a size that is not whole sectors', refused(make_plan, doc, cards['16 GB'] + 100))
    check('refuses a card past the 2 TiB MBR limit', refused(make_plan, doc, (MBR_LBA_LIMIT + 1) * SECTOR + MIB * 64))
    check('refuses a Debian partition below its minimum', refused(make_plan, doc, cards['32 GB'], 1024))

    # 5. the plan's own numbers, and the tables read back as Linux would number them
    for label, b, deb in (('16 GB Android only', cards['16 GB'], 0), ('32 GB shared', cards['32 GB'], 8192),
                          ('1 TB shared', cards['1 TB'], 8192)):
        plan = make_plan(doc, b, deb)
        byn = {p['number']: p for p in plan['partitions']}
        # Passport Linux install-card: P1_START=2048, P1_SECTORS=2097152, P1_TYPE=12
        check('%s: p1 is Passport Linux\'s p1 (LBA 2048, 2097152 sectors, 0x0c)' % label,
              (byn[1]['start_lba'], byn[1]['sectors'], byn[1]['type']) == (2048, 2097152, 0x0C))
        check('%s: p2 starts on the first 4 MiB boundary after p1 (MiB 1028)' % label, byn[2]['start_mib'] == 1028)
        check('%s: userdata at least %d MiB' % (label, pb[5]['min_mib']), byn[5]['mib'] >= pb[5]['min_mib'])
        check('%s: plan check clean' % label, not plan_errors(plan))
        sig, found = parse_tables(build_tables(plan))
        want = [(p['number'], p['type'], p['start_lba'], p['sectors']) for p in plan['partitions']]
        got = [(p['number'], p['type'], p['start_lba'], p['sectors']) for p in found]
        check('%s: MBR/EBR read back = plan (numbers, types, starts, sizes)' % label, got == want,
              'got %r want %r' % (got, want))
        check('%s: disk signature' % label, sig == int(doc['disk_signature'], 16))
        if deb:
            check('%s: Debian root is p6, %d MiB, at the end' % (label, deb),
                  byn[6]['mib'] == deb and byn[6]['start_mib'] + byn[6]['mib'] == plan['usable_end_mib'])
        else:
            check('%s: no p6' % label, 6 not in byn)
    plan = make_plan(doc, cards['32 GB'], 8192)
    tampered = json.loads(json.dumps(plan))
    tampered['partitions'][4]['start_mib'] -= 4
    tampered['partitions'][4]['start_lba'] -= 4 * SECTORS_PER_MIB
    check('plan check: catches a logical partition over its EBR', plan_errors(tampered))
    tampered = json.loads(json.dumps(plan))
    tampered['partitions'][1]['start_mib'] = 1000
    tampered['partitions'][1]['start_lba'] = 1000 * SECTORS_PER_MIB
    check('plan check: catches overlapping primaries', plan_errors(tampered))

    # 6. the writer's target rules
    planned = cards['32 GB']
    good = ('mmcblk0', 'SD', '/sys/devices/platform/soc/f98a4900.mmc/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0',
            planned, planned)
    check('target: the microSD card on f98a4900.mmc is accepted', not check_target(doc, *good),
          '; '.join(check_target(doc, *good)))
    cases = [
        ('eMMC (type MMC, host f9824900)', ('mmcblk0', 'MMC',
         '/sys/devices/platform/soc/f9824900.mmc/mmc_host/mmc0/mmc0:0001/block/mmcblk0', planned, planned)),
        ('SD type claimed on the eMMC host', ('mmcblk0', 'SD',
         '/sys/devices/platform/soc/f9824900.mmc/mmc_host/mmc0/mmc0:0001/block/mmcblk0', planned, planned)),
        ('eMMC boot area', ('mmcblk0boot0', 'MMC', good[2] + 'boot0', planned, planned)),
        ('a partition, not the whole card', ('mmcblk0p1', 'SD', good[2] + '/mmcblk0p1', planned, planned)),
        ('card under another mmcblk number', ('mmcblk1', 'SD', good[2].replace('mmcblk0', 'mmcblk1'), planned, planned)),
        ('USB disk', ('sda', '', '/sys/devices/platform/soc/f9a55000.usb/usb1/1-1/block/sda', planned, planned)),
        ('another card than the planned one', good[:3] + (cards['16 GB'], planned)),
        ('size unknown', good[:3] + (0, planned)),
    ]
    for label, args in cases:
        check('target: refuses %s' % label, check_target(doc, *args))

    n_fail = results.count(False)
    say()
    say('selftest: %d passed, %d failed' % (results.count(True), n_fail))
    return 0 if n_fail == 0 else 1


# ---------------------------------------------------------------------------
def main(argv):
    ap = argparse.ArgumentParser(prog='cardplan.py', description='Plan and check the Passport Android card layout. '
                                 'Never opens or writes a device.')
    ap.add_argument('--layout', default=DEFAULT_LAYOUT)
    ap.add_argument('--fstab', default=DEFAULT_FSTAB)
    sub = ap.add_subparsers(dest='cmd')

    def size_args(p):
        p.add_argument('--card-bytes', type=int)
        p.add_argument('--card-mib', type=int)
        p.add_argument('--card-gb', type=float, help='vendor GB (10^9 bytes), e.g. 32')
        p.add_argument('--debian-mib', type=int, default=0, help='size of a Debian root (p6); 0: Android only')
    p = sub.add_parser('plan')
    size_args(p)
    p.add_argument('--json', action='store_true')
    size_args(sub.add_parser('tables'))
    sub.add_parser('check-fstab')
    p = sub.add_parser('check-target')
    p.add_argument('--name', required=True)
    p.add_argument('--type', required=True)
    p.add_argument('--sysfs-path', required=True)
    p.add_argument('--size-bytes', type=int, required=True)
    p.add_argument('--card-bytes', type=int, required=True)
    sub.add_parser('selftest')
    a = ap.parse_args(argv)
    if not a.cmd:
        ap.print_usage(sys.stderr)
        return 2
    try:
        if a.cmd == 'selftest':
            return selftest(a.layout, a.fstab)
        doc = load_layout(a.layout)
        if a.cmd in ('plan', 'tables'):
            plan = make_plan(doc, card_bytes_from_args(a), a.debian_mib)
            if a.cmd == 'tables':
                show_tables(build_tables(plan))
            elif a.json:
                say(json.dumps(plan, indent=2))
            else:
                show_plan(plan)
            return 0
        if a.cmd == 'check-fstab':
            errs = fstab_errors(doc, parse_fstab(read_text_file(a.fstab)))
            for e in errs:
                say('FAIL ' + e)
            say('fstab and layout agree' if not errs else 'fstab and layout DISAGREE')
            return 1 if errs else 0
        if a.cmd == 'check-target':
            r = check_target(doc, a.name, a.type, a.sysfs_path, a.size_bytes, a.card_bytes)
            for x in r:
                say('REFUSE ' + x)
            say('target acceptable' if not r else 'target refused')
            return 1 if r else 0
    except Refused as e:
        sys.stderr.write('cardplan: %s\n' % e)
        return 1
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
