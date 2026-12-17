#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Two-step CPU throttling on a decompiled Passport dtb (after dt-trip80.py). In cpu0..3-thermal:
#   trip0 80 C: cooling states 2..6 (1728 -> 1190 MHz; states 0-1 are above the 1728 MHz ceiling, so they did nothing)
#   new trip-soft90 90 C (passive, hyst 3 C): states 6..10 (1190 -> 600 MHz)
#   108 C (600 MHz), 110 C (300 MHz) and 115 C critical stay.
# Before: 80 C allowed 0..10, so a long video sat at 600 MHz and lagged (README.md, boot 92).
# Usage: dt-trip-soft.py in.dts out.dts   (then dtc -I dts -O dtb; never print bootargs)
import re, sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
used = {int(x, 16) for x in re.findall(r"phandle = <0x([0-9a-f]+)>", s)}
ph = max(used) + 1
for n in range(4):
    a = s.index("\t\tcpu%d-thermal {" % n); b = s.index("\n\t\t};", a); z = s[a:b]
    m = re.search(r"trip0 \{\n\t\t\t\t\ttemperature = <0x13880>;\n\t\t\t\t\thysteresis = <0xfa0>;\n"
                  r"\t\t\t\t\ttype = \"passive\";\n\t\t\t\t\tphandle = <(0x[0-9a-f]+)>;\n\t\t\t\t\};\n", z)
    assert m, n
    t0 = m.group(1)
    z = z.replace(m.group(0), m.group(0) +
        "\n\t\t\t\ttrip-soft90 {\n\t\t\t\t\ttemperature = <0x15f90>;\n\t\t\t\t\thysteresis = <0xbb8>;\n"
        "\t\t\t\t\ttype = \"passive\";\n\t\t\t\t\tphandle = <0x%x>;\n\t\t\t\t};\n" % ph)
    mm = re.search(r"(\t\t\t\tmap\d \{\n\t\t\t\t\ttrip = <%s>;\n\t\t\t\t\tcooling-device = <)([^>]*)(>;\n\t\t\t\t\};\n)" % t0, z)
    assert mm, n
    cd = mm.group(2).split()
    assert len(cd) == 12 and cd[1::3] == ["0x00"] * 4 and cd[2::3] == ["0x0a"] * 4, cd
    soft = " ".join("%s 0x02 0x06" % c for c in cd[0::3])
    hard = " ".join("%s 0x06 0x0a" % c for c in cd[0::3])
    z = z.replace(mm.group(0), mm.group(1) + soft + mm.group(3) +
        "\n\t\t\t\tmap-soft90 {\n\t\t\t\t\ttrip = <0x%x>;\n\t\t\t\t\tcooling-device = <%s>;\n\t\t\t\t};\n" % (ph, hard))
    s = s[:a] + z + s[b:]
    ph += 1
open(dst, "w").write(s)
print("ok")
