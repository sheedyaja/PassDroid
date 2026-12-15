#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# cpio-merge.py: merge the Passport boot glue into an Android ramdisk. Standard library only; runs on the host.
# Called by mk-android-initrd.sh; also usable alone.
#
#   cpio-merge.py ANDROID_RAMDISK ADD_DIR OUT.cpio      write the merged newc archive (uncompressed)
#   cpio-merge.py --list ARCHIVE                         list an archive (gzip, lz4, xz or plain newc)
#
# The Android ramdisk's /init (first-stage init) is renamed /android-init; every file, directory and symlink under
# ADD_DIR is added (ADD_DIR/init is the wrapper). Owner and group are 0, times are 0, entries are sorted by name so
# that a directory precedes its children and the same inputs give the same bytes.
# Refuses: an input without /init or without the mount points first-stage init needs; an input that already has
# /android-init (already merged); any name in ADD_DIR that the Android ramdisk already has, except directories
# (a file of ours must never replace one of Android's); a modules.load anywhere (first-stage init would load the
# modules itself, out of the order the wrapper keeps: first_stage_init.cpp LoadKernelModules).
import gzip
import io
import lzma
import os
import shutil
import stat
import subprocess
import sys

# First-stage init mounts or writes these (system/core/init/first_stage_init.cpp, 12L).
NEEDED_DIRS = ('dev', 'proc', 'sys', 'mnt', 'debug_ramdisk', 'second_stage_resources')


def die(msg):
    sys.stderr.write('cpio-merge: ' + msg + '\n')
    sys.exit(1)


def decompress(raw, name):
    if raw[:2] == b'\x1f\x8b':
        return gzip.decompress(raw)
    if raw[:6] == b'\xfd7zXZ\x00':
        return lzma.decompress(raw)
    if raw[:4] in (b'\x02\x21\x4c\x18', b'\x04\x22\x4d\x18'):   # lz4 legacy / frame
        if not shutil.which('lz4'):
            die('%s is lz4-compressed and no lz4 tool is on PATH' % name)
        return subprocess.run(['lz4', '-dc'], input=raw, stdout=subprocess.PIPE, check=True).stdout
    if raw[:6] in (b'070701', b'070702'):
        return raw
    die('%s: not a gzip, xz, lz4 or newc archive' % name)


def read_cpio(data):
    """newc cpio -> {name: (mode, rdevmajor, rdevminor, body)} in archive order"""
    out = {}
    off = 0
    while True:
        if data[off:off + 6] not in (b'070701', b'070702'):
            die('not a cpio header at offset %d' % off)
        f = [int(data[off + 6 + 8 * i:off + 14 + 8 * i], 16) for i in range(13)]
        mode, fsize, rmaj, rmin, nsize = f[1], f[6], f[9], f[10], f[11]
        name = data[off + 110:off + 110 + nsize - 1].decode()
        off = (off + 110 + nsize + 3) & ~3
        body = data[off:off + fsize]
        off = (off + fsize + 3) & ~3
        if name == 'TRAILER!!!':
            return out
        name = name[2:] if name.startswith('./') else name
        if name in ('', '.'):
            continue
        out[name] = (mode, rmaj, rmin, body)


def write_cpio(entries):
    b = io.BytesIO()
    ino = 1000

    def put(name, mode, rmaj, rmin, body):
        nonlocal ino
        n = name.encode() + b'\0'
        nlink = 2 if stat.S_ISDIR(mode) else 1
        hdr = '070701' + ''.join('%08X' % v for v in (ino, mode, 0, 0, nlink, 0, len(body), 0, 0, rmaj, rmin,
                                                      len(n), 0))
        ino += 1
        b.write(hdr.encode() + n)
        b.write(b'\0' * (-b.tell() % 4))
        b.write(body)
        b.write(b'\0' * (-b.tell() % 4))
    for name in sorted(entries):
        put(name, *entries[name])
    put('TRAILER!!!', 0, 0, 0, b'')
    b.write(b'\0' * (-b.tell() % 512))
    return b.getvalue()


def read_tree(top):
    """ADD_DIR -> {name: (mode, 0, 0, body)}; symlinks keep their target as body, as cpio stores them."""
    out = {}
    for dirpath, dirnames, filenames in os.walk(top):
        for n in dirnames + filenames:
            p = os.path.join(dirpath, n)
            rel = os.path.relpath(p, top)
            st = os.lstat(p)
            if stat.S_ISLNK(st.st_mode):
                out[rel] = (stat.S_IFLNK | 0o777, 0, 0, os.readlink(p).encode())
            elif stat.S_ISDIR(st.st_mode):
                out[rel] = (stat.S_IFDIR | (st.st_mode & 0o7777), 0, 0, b'')
            elif stat.S_ISREG(st.st_mode):
                with open(p, 'rb') as fh:
                    out[rel] = (stat.S_IFREG | (st.st_mode & 0o7777), 0, 0, fh.read())
            else:
                die('%s: only files, directories and symlinks can be added' % rel)
    return out


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == '--list':
        raw = open(a[1], 'rb').read()
        for name, (mode, _rj, _rn, body) in read_cpio(decompress(raw, a[1])).items():
            print('%06o %8d %s' % (mode, len(body), name))
        return
    if len(a) != 3:
        die('usage: cpio-merge.py ANDROID_RAMDISK ADD_DIR OUT.cpio | --list ARCHIVE')
    ramdisk, add_dir, out = a
    android = read_cpio(decompress(open(ramdisk, 'rb').read(), ramdisk))
    if 'android-init' in android:
        die('%s already has /android-init: give the ramdisk the Android build made' % ramdisk)
    if 'init' not in android or not stat.S_ISREG(android['init'][0]):
        die('%s has no /init file (first-stage init)' % ramdisk)
    for d in NEEDED_DIRS:
        if d not in android or not stat.S_ISDIR(android[d][0]):
            die('%s has no /%s directory (first-stage init mounts there)' % (ramdisk, d))
    if 'fstab.passport' not in android and 'system/etc/fstab.passport' not in android:
        die('%s has no fstab.passport (/ or /system/etc): androidboot.hardware=passport finds none' % ramdisk)
    android['android-init'] = android.pop('init')
    ours = read_tree(add_dir)
    if 'init' not in ours:
        die('%s has no init (the wrapper)' % add_dir)
    for name, e in ours.items():
        if name in android and not (stat.S_ISDIR(e[0]) and stat.S_ISDIR(android[name][0])):
            die('/%s is in the Android ramdisk already; refusing to replace it' % name)
        android[name] = e
    for name in android:
        if os.path.basename(name) in ('modules.load', 'modules.load.recovery'):
            die('/%s: first-stage init would load modules on its own; the wrapper loads them in order' % name)
    with open(out, 'wb') as fh:
        fh.write(write_cpio(android))
    print('%s: %d entries (%d from the Android ramdisk, %d added)' % (out, len(android), len(android) - len(ours),
                                                                     len(ours)))


if __name__ == '__main__':
    main()
