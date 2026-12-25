#!/usr/bin/env python3
"""mkfat.py - build a FAT16 disk image from a list of files (no mtools needed).

usage: mkfat.py OUT.img DEST=SRC [DEST=SRC ...]
  DEST is a path inside the image, e.g. EFI/BOOT/BOOTX64.EFI; names that aren't 8.3 get
  long file name entries as well. SRC may be a folder, which is copied whole.
"""
import os, struct, sys

SECTOR, SPC, RSV = 512, 8, 8              # 4 KiB clusters, everything on 4 KiB borders: the installer can then put
                                          # the volume on disks with 4096-byte sectors by changing only its first sector
CLUSTER = SECTOR * SPC


def is83(n):
    base, _, ext = n.partition(".")
    ok = lambda t: all(c.isalnum() or c in "_-~!#$%&()@^{}'`" for c in t)
    return n == n.upper() and 0 < len(base) <= 8 and len(ext) <= 3 and ok(base) and ok(ext)


def dirents(n, used, tail):
    """directory entries for a name: long-name pieces if needed, then the short entry"""
    if is83(n):
        base, _, ext = n.partition(".")
        s = (base.ljust(8) + ext.ljust(3)).encode()
        used.add(s)
        return [tail(s)]
    stem, dot, ext = n.rpartition(".")
    if not dot: stem, ext = n, ""
    clean = lambda t: "".join(c for c in t.upper() if c.isalnum() or c in "_-")
    for i in range(1, 1000):
        t = f"~{i}"
        s = ((clean(stem) or "FILE")[:8 - len(t)] + t).ljust(8).encode() + clean(ext)[:3].ljust(3).encode()
        if s not in used: break
    used.add(s)
    ck = 0
    for c in s: ck = (((ck & 1) << 7) + (ck >> 1) + c) & 255
    u = n.encode("utf-16-le")
    if len(u) // 2 % 13:
        u += b"\0\0"
        u += b"\xff" * (-len(u) % 26)
    parts = [u[i:i + 26] for i in range(0, len(u), 26)]
    out = []
    for i, p in reversed(list(enumerate(parts))):
        out.append(bytes([(i + 1) | (0x40 if i == len(parts) - 1 else 0)]) + p[:10] + b"\x0f\0" + bytes([ck]) + p[10:22] + b"\0\0" + p[22:])
    return out + [tail(s)]


def dirsize(node):
    return 64 + sum(32 if is83(n) else 32 + 32 * (len(n) // 13 + 1) for n in node)


def build(out, files):
    global SPC, CLUSTER
    tree = {}
    flat = []
    for dest, src in files:
        if os.path.isdir(src):
            for d, _, fs in os.walk(src):
                flat += [(os.path.join(dest, os.path.relpath(os.path.join(d, f), src)), os.path.join(d, f)) for f in sorted(fs) if not f.startswith(".")]
        else:
            flat.append((dest, src))
    while sum(os.path.getsize(s) // (512 * SPC) + 1 for _, s in flat) > 60000:
        SPC *= 2
    CLUSTER = SECTOR * SPC
    for dest, src in flat:
        parts = dest.strip("/").split("/")
        node = tree
        for p in parts[:-1]:
            node = node.setdefault(p, {})
        node[parts[-1]] = open(src, "rb").read()

    def clusters_for(node):
        n = 0
        for v in node.values():
            if isinstance(v, dict):
                n += -(-dirsize(v) // CLUSTER) + clusters_for(v)
            else:
                n += max(1, -(-len(v) // CLUSTER))
        return n

    need = clusters_for(tree) + 16 + 12 * 1048576 // CLUSTER      # 12 MB to spare: an update puts your Wi-Fi files and apps there (kernel/efi/newver.h)
    nclus = max(need, 5000)
    rootsecs = 32                          # 512 root entries
    fatsz = -(-((nclus + 2) * 2) // 4096) * 8
    total = RSV + 2 * fatsz + rootsecs + nclus * SPC
    img = bytearray(total * SECTOR)

    bs = bytearray(512)
    bs[0:3] = b"\xEB\x3C\x90"
    bs[3:11] = b"TANDEMCC"
    struct.pack_into("<HBHBHHBHHHII", bs, 11, SECTOR, SPC, RSV, 2, 512,
                     total if total < 65536 else 0, 0xF8, fatsz, 32, 64, 0, total if total >= 65536 else 0)
    struct.pack_into("<BBBI11s8s", bs, 36, 0x80, 0, 0x29, 0x7A4D4C43, b"CCL BOOT   ", b"FAT16   ")
    bs[510:512] = b"\x55\xAA"
    img[0:512] = bs

    fat = [0xFFF8, 0xFFFF] + [0] * nclus
    data0 = (RSV + 2 * fatsz + rootsecs) * SECTOR
    nextc = [2]

    def alloc(n):
        start = nextc[0]
        for i in range(n):
            fat[start + i] = start + i + 1 if i < n - 1 else 0xFFFF
        nextc[0] += n
        return start

    def coff(c):
        return data0 + (c - 2) * CLUSTER

    def entry(name, attr, clus, size):
        e = bytearray(32)
        e[0:11] = name
        e[11] = attr
        struct.pack_into("<HI", e, 26, clus, size)
        struct.pack_into("<HH", e, 22, 0, (2026 - 1980) << 9 | 12 << 5 | 18)
        return e

    def write_dir(node, self_c, parent_c):
        ents = []
        if self_c:
            ents.append(entry(b".          ", 0x10, self_c, 0))
            ents.append(entry(b"..         ", 0x10, parent_c, 0))
        used = set()
        for name, v in node.items():
            if isinstance(v, dict):
                c = alloc(-(-dirsize(v) // CLUSTER))
                write_dir(v, c, self_c)
                ents += dirents(name, used, lambda s, c=c: entry(s, 0x10, c, 0))
            else:
                n = max(1, -(-len(v) // CLUSTER))
                c = alloc(n)
                img[coff(c):coff(c) + len(v)] = v
                ents += dirents(name, used, lambda s, c=c, v=v: entry(s, 0x20, c, len(v)))
        blob = b"".join(ents)
        if self_c:
            assert len(blob) <= dirsize(node)
            img[coff(self_c):coff(self_c) + len(blob)] = blob
        else:
            r = (RSV + 2 * fatsz) * SECTOR
            img[r:r + len(blob)] = blob

    write_dir(tree, 0, 0)
    fatb = struct.pack("<%dH" % len(fat), *fat)
    for i in range(2):
        o = (RSV + i * fatsz) * SECTOR
        img[o:o + len(fatb)] = fatb
    open(out, "wb").write(img)
    print(f"{out}: FAT16, {len(img) // 1024} KiB, {nextc[0] - 2} clusters used")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__); sys.exit(1)
    build(sys.argv[1], [a.split("=", 1) for a in sys.argv[2:]])
