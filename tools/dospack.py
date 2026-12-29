#!/usr/bin/env python3
"""Pack dos/games/NAME folders for the drive (kernel/dos.c unpacks them). usage: dospack.py OUTPUT. Ends with 1 when there are no games."""
import gzip, os, struct, sys
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); out = sys.argv[1]; keep = []
for l in open("dos/LIST.TXT").read().splitlines():
    n = l.split("|")[0][:-3]; d = f"dos/games/{n}"
    if not os.path.isdir(d): continue
    b = b"TPAK"
    for f in sorted(os.listdir(d)):
        if os.path.isfile(f"{d}/{f}"): x = open(f"{d}/{f}", "rb").read(); b += bytes([len(f)]) + f.encode() + struct.pack("<I", len(x)) + x
    os.makedirs(out, exist_ok=True); p = f"{out}/{n}.GZ"
    open(p, "wb").write(gzip.compress(b, 9, mtime=0)); keep.append(l); print(f"{p}: {os.path.getsize(p) >> 10} KB")
if keep: open(f"{out}/LIST.TXT", "w").write("\n".join(keep) + "\n")
sys.exit(not keep)
