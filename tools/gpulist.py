#!/usr/bin/env python3
"""Makes etc/gpus.txt, the names of NVIDIA and AMD graphics cards, from the PCI ID project's list: gpulist.py pci.ids OUT"""
import re, sys
v, o = None, []
for l in open(sys.argv[1], encoding="utf-8", errors="replace"):
    if l.startswith("C "): break
    if l[0] in "#\n": continue
    if l[0] != "\t": v = l[:4]; continue
    if l.startswith("\t\t") or v not in ("10de", "1002"): continue
    n = l[5:].strip(); m = re.search(r"^(.*?)\s*\[(.*)\]$", n)
    if m: n = m[2] + (" (" + m[1] + ")" if m[1] else "")
    elif not re.search(r"GeForce|Quadro|Tesla|Radeon|Rage|TITAN|RTX|GTX", n): continue
    if re.search(r"Audio|USB|Bridge|SMBus|Ethernet|SATA|IDE|Host|Memory Controller", n): continue
    o.append(f"{v}{l[1:5]} {n.encode('ascii', 'replace').decode()[:70]}")
open(sys.argv[2], "w").write("# Names of graphics cards, from https://pci-ids.ucw.cz by Martin Mares, Albert Pool and others (3-clause BSD License)\n" + "\n".join(o) + "\n"); print(len(o), "cards")
