# SPDX-License-Identifier: GPL-2.0
# mkcheck.py BLOB.pp.dts LIVE.dts OUT.dts: put the blob's top-level nodes into the live dts at their
# passport,parent, so dtc can check every phandle and cell count against the running tree.
import re, sys
blob, live, out = sys.argv[1:4]
s = open(blob).read()
body = s[s.index('/ {') + 3:]
nodes, i, depth, start = [], 0, 0, None
while i < len(body):
    c = body[i]
    if c == '{':
        if depth == 0:
            start = body.rfind('\n', 0, i) + 1
        depth += 1
    elif c == '}':
        depth -= 1
        if depth == 0:
            end = body.index(';', i) + 1
            nodes.append(body[start:end])
        if depth < 0:
            break
    i += 1
alias = {"compatible:qcom,rpm-msm8974": "/remoteproc/smd-edge/rpm-requests"}
text = open(live).read()
for n in nodes:
    parent = re.search(r'passport,parent = "([^"]+)"', n).group(1)
    parent = alias.get(parent, parent)
    n = re.sub(r'\s*passport,[a-z-]+( = [^;]*)?;', '', n)
    text += '\n&{%s} {\n%s\n};\n' % (parent, n)
m = re.search(r'passport,enable = "([^"]+)"', s)
if m:
    text += '\n&{%s} {\n\tstatus = "okay";\n};\n' % m.group(1)
open(out, 'w').write(text)
