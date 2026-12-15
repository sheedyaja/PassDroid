#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""compare-dtb.py LIVE.dtb BUILT.dtb [--grade speed1-pvs14-v1]

Checks that a dtb built from the source tree gives the phone what a hand-patched live dtb gave it:
  1. every CPU OPP has the same effective voltage for GRADE (opp-microvolt-GRADE if present, else opp-microvolt,
     the same lookup as the kernel's OPP core with the prop name qcom-cpufreq-nvmem sets);
  2. every other node and property is equal, ignoring node and property order. Known, expected differences
     (named opp-microvolt-* properties, the CPU OPP table's plain opp-microvolt) are listed, not failed.
Needs dtc on PATH. Exit 0 = same effect, 1 = a real difference. Reads files only.
"""
import re
import subprocess
import sys


def parse(path):
    """dtb -> {node path: {property: value text}} with phandle values kept as text (same source -> same numbers)."""
    dts = subprocess.run(["dtc", "-q", "-I", "dtb", "-O", "dts", path], check=True, capture_output=True,
                         text=True).stdout
    nodes, stack = {}, []
    for raw in dts.splitlines():
        line = raw.strip()
        if not line or line.startswith("/dts-v1/") or line.startswith("/memreserve/"):
            if line.startswith("/memreserve/"):
                nodes.setdefault("<memreserve>", {})[line] = ""
            continue
        m = re.match(r"^(?:[\w-]+:\s*)?([^\s=]+)\s*\{$", line)
        if m:
            stack.append(m.group(1))
            nodes.setdefault("/".join(stack).replace("//", "/"), {})
            continue
        if line == "};":
            stack.pop()
            continue
        m = re.match(r"^([^\s=]+)\s*(?:=\s*(.*))?;$", line)
        if m:
            nodes.setdefault("/".join(stack).replace("//", "/"), {})[m.group(1)] = m.group(2) or ""
    return nodes


def cells(v):
    return [int(x, 16) for x in re.findall(r"0x[0-9a-f]+", v)]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    grade = "speed1-pvs14-v1"
    if "--grade" in sys.argv:
        grade = sys.argv[sys.argv.index("--grade") + 1]
        args.remove(grade)
    if len(args) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    a, b = parse(args[0]), parse(args[1])
    bad = 0
    cpu = [p for p in set(a) | set(b) if p.startswith("/opp-table-cpu/opp-")]
    print("CPU OPP effective voltage for %s (live -> built, uV):" % grade)
    for p in sorted(cpu, key=lambda s: int(s.rsplit("-", 1)[1])):
        def eff(n):
            props = n.get(p, {})
            v = props.get("opp-microvolt-" + grade, props.get("opp-microvolt"))
            return cells(v) if v else None
        ea, eb = eff(a), eff(b)
        ok = ea == eb
        bad += not ok
        print("  %-28s %s -> %s %s" % (p.rsplit("/", 1)[1], ea, eb, "ok" if ok else "DIFFERENT"))
    expected = []
    for p in sorted(set(a) | set(b)):
        pa, pb = a.get(p), b.get(p)
        if pa is None or pb is None:
            print("node only in %s: %s" % ("built" if pa is None else "live", p))
            bad += 1
            continue
        for k in sorted(set(pa) | set(pb)):
            if pa.get(k) == pb.get(k):
                continue
            if k.startswith("opp-microvolt-") or (p in cpu and k == "opp-microvolt"):
                expected.append("%s %s" % (p, k))
                continue
            print("DIFFERENT %s %s:\n  live : %s\n  built: %s" % (p, k, pa.get(k), pb.get(k)))
            bad += 1
    print("expected differences (named or CPU-table voltages, checked above): %d" % len(expected))
    print("result: %s" % ("same effect" if not bad else "%d real difference(s)" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
