#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""assets.h: Roboto (Apache-2.0, from the Android image; FONT=path) and the icons as 8-bit coverage. Needs Pillow."""
import math, os, sys
from PIL import Image, ImageDraw, ImageFont
FONT = os.environ.get("FONT", os.path.expanduser("~/passport-root/androidapp/font/Roboto-Regular.ttf"))
o = open(sys.argv[1], "w")
def arr(name, data):
    o.write(f"static const unsigned char {name}[] = {{" + ",".join(map(str, data)) + "};\n")
o.write("/* made by mkassets.py; Roboto is Apache-2.0 */\nstruct glyph { int at; short w, h, x, y, adv; };\n")
for name, size, weight in (("title", 96, 500), ("label", 68, 500), ("body", 42, 400)):
    f = ImageFont.truetype(FONT, size); f.set_variation_by_axes([weight, 100, 0])
    asc, _ = f.getmetrics(); data = bytearray(); g = []
    for c in map(chr, range(32, 127)):
        x0, y0, x1, y1 = f.getbbox(c); w, h = max(x1 - x0, 0), max(y1 - y0, 0)
        g.append((len(data), w, h, x0, y0, round(f.getlength(c))))
        if w and h:
            im = Image.new("L", (w, h)); ImageDraw.Draw(im).text((-x0, -y0), c, 255, font=f); data += im.tobytes()
    arr(f"{name}_px", data)
    o.write(f"static const struct glyph {name}[95] = {{" + ",".join("{%d,%d,%d,%d,%d,%d}" % t for t in g) + "};\n")
S = 8
def icon(name, n, fn):
    im = Image.new("L", (n * S, n * S)); fn(ImageDraw.Draw(im), n * S / 100)
    arr(name, im.resize((n, n), Image.LANCZOS).tobytes())
def dot(d, x, y, r, c=255): d.ellipse((x - r, y - r, x + r, y + r), c)
def line(d, pts, w):
    d.line(pts, 255, int(w), joint="curve")
    for p in pts: dot(d, *p, w / 2)
def android(d, u):
    d.pieslice((14*u, 34*u, 86*u, 106*u), 180, 360, 255)
    line(d, [(31*u, 42*u), (21*u, 25*u)], 5*u); line(d, [(69*u, 42*u), (79*u, 25*u)], 5*u)
    dot(d, 34*u, 56*u, 4.5*u, 0); dot(d, 66*u, 56*u, 4.5*u, 0)
def spiral(d, u):
    for i in range(1200):
        t = i / 1199; a = -0.4 - t * 2 * math.pi * 1.6; r = 38 - 31 * t
        dot(d, (50 + r * math.cos(a)) * u, (50 + r * math.sin(a)) * u, (1.6 + 4.4 * math.sin(math.pi * min(1, t * .8 + .15))) * u)
icon("ic_android", 104, android); icon("ic_debian", 104, spiral)
icon("ic_arrow", 64, lambda d, u: (line(d, [(14*u, 50*u), (84*u, 50*u)], 9*u), line(d, [(54*u, 20*u), (84*u, 50*u), (54*u, 80*u)], 9*u)))
N = 220
icon("ring", N, lambda d, u: (dot(d, 50*u, 50*u, 48*u), dot(d, 50*u, 50*u, 41*u, 0)))
arr("ring_angle", [int(math.atan2(x - N / 2 + .5, -(y - N / 2 + .5)) / (2 * math.pi) * 256) & 255 for y in range(N) for x in range(N)])
