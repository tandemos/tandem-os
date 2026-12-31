#!/usr/bin/env python3
"""Makes the files of the Linux that Firefox runs in, from Alpine's packages: mkroot.py PACKAGE_FOLDER OUT_FOLDER   -> root.tar, initrd.gz, vmlinuz
Nothing is unpacked on this computer's own disk (its file system may not tell A from a)."""
import gzip, io, os, re, sys, tarfile, zlib
P, O = sys.argv[1:3]; os.makedirs(O, exist_ok=True); here = os.path.dirname(os.path.abspath(__file__)); files = {}
def parts(b):
    out, at = [], 0
    while at < len(b):
        d = zlib.decompressobj(31); r = [d.decompress(b[at:])]; r.append(d.flush()); n = len(b) - at - len(d.unused_data); out.append(b"".join(r)); at += n
    return out
drop = re.compile(r"^(usr/share/(man|doc|info|locale|gtk-doc|bash-completion|zsh|fish|help|licenses)/|usr/lib/(pkgconfig|cmake)/|boot/|usr/include/|var/cache/apk)")
for f in sorted(os.listdir(P)):
    if not f.endswith(".apk"): continue
    for t in tarfile.open(fileobj=io.BytesIO(b"".join(parts(open(f"{P}/{f}", "rb").read())[2:]))):
        n = t.name.lstrip("./")
        if n and not n.startswith("."): files[n] = (t, f)
def data(n):                                                                  # follows hard links; opens the package again only when needed
    t, f = files[n]
    if f not in cache: cache.clear(); cache[f] = tarfile.open(fileobj=io.BytesIO(b"".join(parts(open(f"{P}/{f}", "rb").read())[2:])))
    x = cache[f].extractfile(t); return x.read() if x else b""
cache = {}
open(O + "/vmlinuz", "wb").write(data("boot/vmlinuz-virt"))
# ---- the kernel's drivers this Linux needs, in the order they have to be loaded
dep = {}; base = next(n for n in files if n.endswith("/modules.dep")); root = os.path.dirname(base)
for l in data(base).decode().splitlines(): a, _, b = l.partition(":"); dep[os.path.basename(a).split(".ko")[0].replace("-", "_")] = [a] + b.split()
order = []
for m in "virtio_blk ext4 squashfs overlay virtio_input evdev simpledrm virtio_gpu virtio_net af_packet".split():
    if m not in dep: print("no module", m); continue
    for a in reversed(dep[m]): a in order or order.append(a)
def un(n): b = data(n); return gzip.decompress(b) if n.endswith(".gz") else b
# ---- the first files: enough to find the disk
ino = 1; cp = []; seen = set()
def add(n, mode, d=b"", dev=(0, 0)):
    global ino
    q = os.path.dirname(n)
    if q and q not in seen: seen.add(q); add(q, 0o40755)
    ino += 1; nb = n.encode() + b"\0"; h = b"070701" + b"".join(b"%08X" % v for v in (ino, mode, 0, 0, 1, 0, len(d), 0, 0, *dev, len(nb), 0)); b = h + nb; b += b"\0" * (-len(b) % 4) + d; cp.append(b + b"\0" * (-len(d) % 4))
for i, a in enumerate(order): add("m/%02d-%s" % (i, os.path.basename(a).split(".ko")[0] + ".ko"), 0o100644, un(root + "/" + a))
add("bin/busybox", 0o100755, data("bin/busybox")); add("lib/ld-musl-x86_64.so.1", 0o100755, data("lib/ld-musl-x86_64.so.1")); add("dev/console", 0o20600, b"", (5, 1)); add("proc", 0o40755); add("sys", 0o40755); add("root", 0o40755); add("init", 0o100755, open(here + "/init.first", "rb").read()); add("TRAILER!!!", 0)
open(O + "/initrd.gz", "wb").write(gzip.compress(b"".join(cp), 6, mtime=0))
# ---- everything else
big = 0; out = tarfile.open(O + "/root.tar", "w", format=tarfile.GNU_FORMAT)
def put(n, d, mode=0o755): t = tarfile.TarInfo(n); t.size = len(d); t.mode = mode; out.addfile(t, io.BytesIO(d))
def link(n, to): t = tarfile.TarInfo(n); t.type = tarfile.SYMTYPE; t.linkname = to; out.addfile(t)
dirs = set()
def folder(n, mode=0o755):
    if n and n not in dirs: folder(os.path.dirname(n)); dirs.add(n); t = tarfile.TarInfo(n); t.type = tarfile.DIRTYPE; t.mode = mode; out.addfile(t)
for n, (t, f) in sorted(files.items(), key=lambda x: (x[1][1], x[0])):
    if drop.match(n + ("/" if t.isdir() else "")) or n.startswith(root): continue
    if t.isdir(): folder(n, t.mode); continue
    folder(os.path.dirname(n)); u = tarfile.TarInfo(n); u.mode = t.mode
    if t.issym(): link(n, t.linkname)
    elif t.isreg() or t.islnk(): d = data(n) if t.isreg() else data(t.linkname); u.size = len(d); out.addfile(u, io.BytesIO(d)); big += len(d)
for d in "proc sys dev run tmp root home/fox mnt var/log var/lib/dbus etc".split(): folder(d, 0o1777 if d == "tmp" else 0o755)
for l in data("etc/busybox-paths.d/busybox").decode().split() if "etc/busybox-paths.d/busybox" in files else []:
    l = l.lstrip("/")
    if l not in files: folder(os.path.dirname(l)); link(l, "/bin/busybox")
if os.path.exists(O + "/prepared.tar"):
    for t in tarfile.open(O + "/prepared.tar"):
        if t.isreg() and t.name not in files: folder(os.path.dirname(t.name)); put(t.name, tarfile.open(O + "/prepared.tar").extractfile(t.name).read(), 0o644)
extra = here + "/root"
for d, _, fs in os.walk(extra):
    for f in fs:
        p = os.path.join(d, f); n = os.path.relpath(p, extra)
        if f != ".DS_Store": folder(os.path.dirname(n)); put(n, open(p, "rb").read(), 0o755 if os.access(p, os.X_OK) else 0o644)
out.close(); print("%d files, %.0f MB, %d drivers" % (len(files), big / 1e6, len(order)))
