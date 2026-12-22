#!/usr/bin/env python3
"""mktap.py - pack a Tandem app (.tap).

usage: mktap.py OUT.tap APPDIR WASM
APPDIR holds:
  manifest      key=value lines: id, name, version, author, color, window, description
  icon.txt      optional 16x16 pixel art: one line per row, one char per pixel; a 'palette' block
                maps chars to colours ("x=#d97757"); '.' is transparent. Scaled to 48x48.
  assets/       optional files, readable from the app with t_asset(name, ...)
"""
import os, struct, sys


def icon_from_txt(path):
    rows, pal = [], {".": 0xFF00FF}
    for line in open(path):
        line = line.rstrip("\n")
        if "=" in line and len(line.split("=")[0]) == 1:
            k, v = line.split("=", 1)
            pal[k] = int(v.strip().lstrip("#"), 16)
        elif line and not line.startswith("#"):
            rows.append(line)
    if len(rows) != 16 or any(len(r) != 16 for r in rows):
        raise SystemExit(f"{path}: icon must be 16 rows of 16 characters")
    px = []
    for y in range(48):
        for x in range(48):
            px.append(pal.get(rows[y // 3][x // 3], 0xFF00FF))
    return struct.pack("<2304I", *px)


def main():
    out, appdir, wasm = sys.argv[1:4]
    files = [("manifest", open(os.path.join(appdir, "manifest"), "rb").read()),
             ("app.wasm", open(wasm, "rb").read())]
    icon = os.path.join(appdir, "icon.txt")
    if os.path.exists(icon):
        files.append(("icon", icon_from_txt(icon)))
    adir = os.path.join(appdir, "assets")
    if os.path.isdir(adir):
        for n in sorted(os.listdir(adir)):
            files.append((n, open(os.path.join(adir, n), "rb").read()))
    blob = b"TAP1" + struct.pack("<I", len(files))
    for n, d in files:
        nb = n.encode()
        blob += struct.pack("<H", len(nb)) + nb + struct.pack("<I", len(d)) + d
    open(out, "wb").write(blob)
    print(f"{out}: {len(files)} files, {len(blob) // 1024} KiB")


if __name__ == "__main__":
    main()
