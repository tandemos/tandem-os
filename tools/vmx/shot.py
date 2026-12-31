#!/usr/bin/env python3
"""The last whole picture that the test host wrote into Bochs' output: shot.py OUT.txt WxH FILE.png"""
import sys, zlib, struct
b = open(sys.argv[1], "rb").read(); w, h = map(int, sys.argv[2].split("x")); n = w * h * 4; e = b.rfind(b"SHOT>>>"); p = b[e - n:e]
if e < 0 or b[e - n - 7:e - n] != b"<<<SHOT": sys.exit("no picture yet")
rows = b"".join(b"\0" + bytes(x for i in range(y * w * 4, (y + 1) * w * 4, 4) for x in (p[i + 2], p[i + 1], p[i])) for y in range(h)); c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
open(sys.argv[3], "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(rows, 6)) + c(b"IEND", b"")); print(b.count(b"<<<SHOT"), "pictures")
