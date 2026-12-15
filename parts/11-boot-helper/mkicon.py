#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""114 x 114 icon: a white power sign on a green rounded square."""
import math, struct, sys, zlib
S, A = 114, 4
def colour(x, y):
    r = 24; dx = max(r - x, x - (S - r), 0); dy = max(r - y, y - (S - r), 0)
    if dx * dx + dy * dy > r * r: return None
    cx, cy = x - 57, y - 60
    d = math.hypot(cx, cy); a = abs(math.degrees(math.atan2(cx, -cy)))
    if abs(d - 30) <= 4.5 and a > 35: return (255, 255, 255)
    if abs(cx) <= 4.5 and -40 <= cy <= -6: return (255, 255, 255)
    return (30, 122, 70)
raw = b""
for y in range(S):
    raw += b"\0"
    for x in range(S):
        c = [colour(x + (i + .5) / A, y + (j + .5) / A) for i in range(A) for j in range(A)]
        k = [v for v in c if v]
        raw += bytes([sum(v[n] for v in k) // len(k) for n in range(3)] + [255 * len(k) // len(c)]) if k else b"\0\0\0\0"
ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", S, S, 8, 6, 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw, 9)) + ch(b"IEND", b""))
