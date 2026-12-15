#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Edit a decompiled Passport dtb (dtc -I dtb -O dts): the unused 75 C passive trip0 of cpu0..3-thermal becomes a
# 70 C trip (hysteresis 4 C) with a cooling map to the CPU's cpufreq cooling devices, states 0..10, so the kernel's
# step_wise governor throttles every 250 ms (polling-delay-passive). Also appends kx.qthermal=0 to bootargs.
# Usage: dt-trip70.py in.dts out.dts FIRST_FREE_PHANDLE   (then dtc -I dts -O dtb; never print bootargs)
import sys
src, dst, ph = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
s = open(src).read()
for n in range(4):
    a = s.index("\t\tcpu%d-thermal {" % n); b = s.index("\n\t\t};", a); z = s[a:b]
    old = 'trip0 {\n\t\t\t\t\ttemperature = <0x124f8>;\n\t\t\t\t\thysteresis = <0x7d0>;\n\t\t\t\t\ttype = "passive";\n'
    assert z.count(old) == 1
    z = z.replace(old, 'trip0 {\n\t\t\t\t\ttemperature = <0x11170>;\n\t\t\t\t\thysteresis = <0xfa0>;\n'
                  '\t\t\t\t\ttype = "passive";\n\t\t\t\t\tphandle = <0x%x>;\n' % ph)
    m = "\t\t\t\tmap1 {"
    assert z.count(m) == 1
    # cooling devices: the cpu0..3 nodes' phandles as in the staged dtb (0x4a 0x4c 0x4e 0x50)
    z = z.replace(m, "\t\t\t\tmap2 {\n\t\t\t\t\ttrip = <0x%x>;\n\t\t\t\t\tcooling-device = <0x4a 0x00 0x0a 0x4c 0x00 0x0a "
                  "0x4e 0x00 0x0a 0x50 0x00 0x0a>;\n\t\t\t\t};\n\n" % ph + m)
    s = s[:a] + z + s[b:]; ph += 1
i = s.index('bootargs = "'); j = s.index('";', i)
assert "kx.qthermal" not in s[i:j]
s = s[:j] + " kx.qthermal=0" + s[j:]
open(dst, "w").write(s)
