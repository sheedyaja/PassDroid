#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Edit a decompiled Passport dtb that dt-trip70.py made: the cpu0..3-thermal passive trip0 moves from 70 C to 80 C
# (hysteresis stays 4 C). With the 1728 MHz CPU ceiling (init.passport.rc) the trip is a safety net only: at 70 C
# the cores sat at 600 MHz after every boot and the post-boot work kept the die hot (README.md, boot 75).
# Usage: dt-trip80.py in.dts out.dts   (then dtc -I dts -O dtb; never print bootargs)
import sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
for n in range(4):
    a = s.index("\t\tcpu%d-thermal {" % n); b = s.index("\n\t\t};", a); z = s[a:b]
    old = 'trip0 {\n\t\t\t\t\ttemperature = <0x11170>;\n'
    assert z.count(old) == 1, n
    z = z.replace(old, 'trip0 {\n\t\t\t\t\ttemperature = <0x13880>;\n')
    s = s[:a] + z + s[b:]
open(dst, "w").write(s)
