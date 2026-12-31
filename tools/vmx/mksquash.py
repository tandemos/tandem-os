#!/usr/bin/env python3
"""A tar becomes a squashfs disk (version 4.0, zstd): mksquash.py ROOT.tar OUT [LEVEL]   Everything belongs to root. Needs Python 3.14."""
import os, struct, sys, tarfile
from compression import zstd
from concurrent.futures import ThreadPoolExecutor
src, dst = sys.argv[1:3]; lv = int(sys.argv[3]) if len(sys.argv) > 3 else 9; BS = 1 << 18; NOW = 1798675200; out = open(dst, "wb"); out.write(bytes(96)); pool = ThreadPoolExecutor(os.cpu_count() - 1)
class Node:
    def __init__(s, kind, mode): s.kind, s.mode, s.kids, s.to, s.blocks, s.start, s.size, s.no, s.ref = kind, mode, {}, b"", [], 0, 0, 0, 0
top = Node(1, 0o755); old = {}
def at(p):
    n = top
    for x in p.split("/"):
        if x: n = n.kids.setdefault(x.encode(), Node(1, 0o755))
    return n
def pack(b): c = zstd.compress(b, lv); return (c, len(c)) if len(c) < len(b) else (b, len(b) | 1 << 24)
t = tarfile.open(src)
for m in t:
    p = m.name.strip("./") if m.name in (".", "./") else m.name.lstrip("/"); d, _, b = p.rstrip("/").rpartition("/")
    if m.isdir(): at(p).mode = m.mode; continue
    n = Node(3 if m.issym() else 2, m.mode); at(d).kids[b.encode()] = n
    if m.issym(): n.to = m.linkname.encode(); continue
    f = t.extractfile(m).read(); n.size = len(f); k = hash(f)
    if (k, len(f)) in old and f: n.start, n.blocks = old[k, len(f)]; continue
    n.start = out.tell()
    for c, l in pool.map(pack, [f[i:i + BS] for i in range(0, len(f), BS)]): out.write(c); n.blocks.append(l)
    old[k, len(f)] = n.start, n.blocks
class Meta:                                                                   # pieces of 8 KB, each packed on its own
    def __init__(s): s.o, s.b = bytearray(), bytearray()
    def put(s, d):
        r = len(s.o) << 16 | len(s.b); s.b += d
        while len(s.b) >= 8192: s.cut(8192)
        return r
    def cut(s, k): b = bytes(s.b[:k]); del s.b[:k]; c = zstd.compress(b, lv); s.o += struct.pack("<H", len(c)) + c if len(c) < len(b) else struct.pack("<H", len(b) | 0x8000) + b
    def end(s):
        if s.b: s.cut(len(s.b))
        return bytes(s.o)
ino, dirs = Meta(), Meta(); count = 0
def number(n):
    global count; count += 1; n.no = count
    for k in sorted(n.kids): number(n.kids[k])
number(top); sys.setrecursionlimit(5000)
def write(n, parent):
    for k in sorted(n.kids): write(n.kids[k], n.no)
    h = lambda k: struct.pack("<HHHHII", k, n.mode & 0o7777, 0, 0, NOW, n.no)
    if n.kind == 3: n.ref = ino.put(h(3) + struct.pack("<II", 1, len(n.to)) + n.to); return
    if n.kind == 2: n.ref = ino.put(h(2) + struct.pack("<IIII", n.start, 0xFFFFFFFF, 0, n.size) + struct.pack("<%dI" % len(n.blocks), *n.blocks)); return
    r, size, l, i = None, 0, [(k, n.kids[k]) for k in sorted(n.kids)], 0
    while i < len(l):
        a = l[i][1]; j = i
        while j < len(l) and j - i < 256 and l[j][1].ref >> 16 == a.ref >> 16 and -32768 <= l[j][1].no - a.no <= 32767: j += 1
        d = struct.pack("<III", j - i - 1, a.ref >> 16, a.no) + b"".join(struct.pack("<HhHH", x.ref & 0xFFFF, x.no - a.no, x.kind, len(k) - 1) + k for k, x in l[i:j]); q = dirs.put(d); r = q if r is None else r; size += len(d); i = j
    if r is None: r = len(dirs.o) << 16 | len(dirs.b)
    links = 2 + sum(x.kind == 1 for x in n.kids.values())
    if size + 3 < 65536: n.ref = ino.put(h(1) + struct.pack("<IIHHI", r >> 16, links, size + 3, r & 0xFFFF, parent))
    else: n.ref = ino.put(h(8) + struct.pack("<IIIIHHI", links, size + 3, r >> 16, parent, 0, r & 0xFFFF, 0xFFFFFFFF))
write(top, count + 1); it = out.tell(); out.write(ino.end()); dt = out.tell(); out.write(dirs.end()); ids = out.tell(); out.write(struct.pack("<HI", 4 | 0x8000, 0)); idt = out.tell(); out.write(struct.pack("<Q", ids)); end = out.tell(); out.write(bytes(-end % 4096)); NO = 0xFFFFFFFFFFFFFFFF
out.seek(0); out.write(struct.pack("<IIIIIHHHHHHQQQQQQQQ", 0x73717368, count, NOW, BS, 0, 6, 18, 0x10 | 0x200, 1, 4, 0, top.ref, end, idt, NO, it, dt, NO, NO)); out.close(); print("%d files, %.0f MB" % (count, os.path.getsize(dst) / 1e6))
