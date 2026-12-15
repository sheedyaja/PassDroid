#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""out/boot-helper.bar: an unsigned development bar, like upstream's Linux.bar. Same package id, higher version, so it
replaces the "Linux" app; the ids are the ones BlackBerry's packager gave upstream's."""
import base64, hashlib, struct, zipfile
b64 = lambda b: base64.urlsafe_b64encode(b).decode().rstrip("=")
VER = "1.2.0.1"
elf = bytearray(open("out/launcher", "rb").read())
flags, = struct.unpack_from("<I", elf, 0x24); struct.pack_into("<I", elf, 0x24, 0x5000202)
desc = '''<?xml version="1.0" encoding="utf-8" standalone="no"?>
<qnx xmlns="http://www.qnx.com/schemas/application/1.0">
  <id>org.passport.linux</id>
  <name>Boot Helper</name>
  <versionNumber>1.2.0</versionNumber>
  <buildId>1</buildId>
  <author>Passport</author>
  <initialWindow><systemChrome>none</systemChrome></initialWindow>
  <platformArchitecture>armle-v7</platformArchitecture>
  <icon><image>icon.png</image></icon>
  <asset path="launcher" entry="true" type="Qnx/Elf">launcher</asset>
  <permission system="true">run_native</permission>
  <permission>access_shared</permission>
</qnx>
'''
files = [("native/launcher", bytes(elf)), ("native/icon.png", open("out/icon.png", "rb").read()), ("native/bar-descriptor.xml", desc.encode())]
vid = "test" + b64(VER.ljust(16).encode())
m = f'''Archive-Manifest-Version: 1.5
Archive-Created-By: BlackBerry Elf BAR Packager 1.9

Package-Type: application
Package-Author: Passport
Package-Author-Id: testUGFzc3BvcnQgICAgICAgICA
Package-Name: org.passport.linux
Package-Id: testDev_sport_linux4f433862
Package-Version: {VER}
Package-Version-Id: {vid}
Package-Architecture: armle-v7

Application-Name: Boot Helper
Application-Id: testDev_sport_linux4f433862
Application-Description: Boot Helper
Application-Version: {VER}
Application-Version-Id: {vid}
Application-Requires-System: BlackBerry 10/10.0.9.0
Application-Development-Mode: true

Entry-Point-Name: Boot Helper
Entry-Point-Key: e1
Entry-Point: app/native/launcher
Entry-Point-Type: Qnx/Elf
Entry-Point-Icon: native/icon.png
Entry-Point-User-Actions: access_shared
Entry-Point-System-Actions: run_native

'''
m += "\n".join(f"Archive-Asset-Name: {n}\nArchive-Asset-SHA-512-Digest: {b64(hashlib.sha512(d).digest())}\n" + ("Archive-Asset-Type: Qnx/Elf\n" if n.endswith("launcher") else "") for n, d in files)
z = zipfile.ZipFile("out/boot-helper.bar", "w", zipfile.ZIP_DEFLATED)
z.writestr("META-INF/MANIFEST.MF", m)
for n, d in files: z.writestr(n, d)
z.close(); print(m)
