#!/usr/bin/env python3
"""Puts .ppm pictures of the same size next to each other in one PNG, at half size: viewppm.py OUT.png COLUMNS A.ppm B.ppm ..."""
import struct, sys, zlib
P = []
for f in sys.argv[3:]:
    a = open(f, "rb").read().split(b"\n", 3); w, h = map(int, a[1].split()); P.append((w, h, a[3]))
w, h, n = P[0][0] // 2, P[0][1] // 2, int(sys.argv[2]); rows = []
for r in range(0, len(P), n):
    for y in range(h): rows.append(b"\0" + b"".join(p[2][((y * 2) * p[0] + x * 2) * 3:][:3] for p in (P[r:r + n] + [P[-1]] * n)[:n] for x in range(w)))
c = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w * n, len(rows), 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(b"".join(rows))) + c(b"IEND", b""))
