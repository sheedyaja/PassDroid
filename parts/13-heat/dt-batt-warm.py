#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Mild CPU caps on battery temperature (after dt-trip-soft.py). battery-thermal had only 77 C (all CPUs 300 MHz) and
# 80 C critical; in YouTube the battery reached 49 C with no reaction (README.md, boot 93). Adds, for cpufreq cpu0..3:
#   trip-batt-warm 45 C (hyst 2 C): cooling states 2..6 (1728 -> 1190 MHz)
#   trip-batt-warm2 48 C (hyst 2 C): states 6..8 (1190 -> 960 MHz)
# Usage: dt-batt-warm.py in.dts out.dts   (then dtc -I dts -O dtb; never print bootargs)
import re, sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
ph = max(int(x, 16) for x in re.findall(r"phandle = <0x([0-9a-f]+)>", s)) + 1
a = s.index("\t\tbattery-thermal {"); b = s.index("\n\t\t};", a); z = s[a:b]
m = re.search(r"\t\t\t\ttrip-batt-hot \{\n", z); assert m
mc = re.search(r"\t\t\t\tmap0 \{\n\t\t\t\t\ttrip = <0x[0-9a-f]+>;\n\t\t\t\t\tcooling-device = <([^>]*)>;\n\t\t\t\t\};\n", z)
assert mc
cd = mc.group(1).split(); assert len(cd) == 12
devs = cd[0::3]
def trip(name, t, p):
    return ("\t\t\t\t%s {\n\t\t\t\t\ttemperature = <0x%x>;\n\t\t\t\t\thysteresis = <0x7d0>;\n"
            "\t\t\t\t\ttype = \"passive\";\n\t\t\t\t\tphandle = <0x%x>;\n\t\t\t\t};\n\n" % (name, t, p))
def cmap(name, p, lo, hi):
    return ("\n\t\t\t\t%s {\n\t\t\t\t\ttrip = <0x%x>;\n\t\t\t\t\tcooling-device = <%s>;\n\t\t\t\t};\n"
            % (name, p, " ".join("%s 0x%02x 0x%02x" % (d, lo, hi) for d in devs)))
z = z.replace(m.group(0), trip("trip-batt-warm", 45000, ph) + trip("trip-batt-warm2", 48000, ph + 1) + m.group(0))
z = z.replace(mc.group(0), mc.group(0) + cmap("map-warm", ph, 2, 6) + cmap("map-warm2", ph + 1, 6, 8))
s = s[:a] + z + s[b:]
open(dst, "w").write(s)
print("ok")
