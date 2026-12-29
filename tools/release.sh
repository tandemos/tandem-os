#!/bin/bash
# Build what gets published, from a clean copy of what is committed, so nothing private can slip in. Leaves it in the folder given (default: ../tandem-release).
# Not in git, so copied: Hollow Hours (built elsewhere), Linux, TempleOS and the DOS games.
set -euo pipefail; cd "$(dirname "$0")/.."; SRC=$PWD; OUT=${1:-$SRC/../tandem-release}; [ -z "$(git status --porcelain)" ] || { echo "commit first"; exit 1; }
rm -rf "$OUT/src"; mkdir -p "$OUT/home" "$OUT/out"; git clone -q . "$OUT/src"; cd "$OUT/src"
cp "$SRC/apps/hollow/app.wasm" apps/hollow/; rm -rf apps/captcha;                  # The Last Captcha has not been published: only in its author's own builds
 cp -R "$SRC/linux" "$SRC/temple" "$SRC/web" .; mkdir -p dos; cp -R "$SRC/dos/games" dos/
# programs built elsewhere may carry the folder names of the computer they come from: same length, other letters
python3 - "$USER" <<'P'
import glob, sys
u = sys.argv[1].encode()
for f in glob.glob("apps/*/app.wasm"):
    b = open(f, "rb").read(); c = b.replace(b"/Users/" + u, b"/Users/" + b"x" * len(u)); b == c or (open(f, "wb").write(c), print("cleaned", f))
P
export TANDEM_LINUX=${TANDEM_LINUX:-1}; unset TANDEM_EXTRA TANDEM_SIGN TANDEM_DEFS; ./build.sh > "$OUT/build.log" 2>&1; [ "$(uname)" = Darwin ] && [ "$(uname -m)" = arm64 ] && mac/build.sh >> "$OUT/build.log" 2>&1
# look inside everything, packed files too, for what must not be there
python3 - "$USER" <<'P'
import glob, gzip, io, os, re, sys
bad = [sys.argv[1].encode(), os.path.realpath("../..").encode(), b"@gmail.com"]; names = ["CHIP.TRX", "AGENTS.TXT", "PATMAT", "patmat"]; n = 0
fs = [f for l in open("build/files.txt").read().split() for s in [l.split("=", 1)[1]] for f in ([s] if os.path.isfile(s) else [os.path.join(d, x) for d, _, y in os.walk(s) for x in y])] + ["build/kernel.bin"] + glob.glob("build/Tandem OS.app/Contents/MacOS/*")
for f in fs:
    b = open(f, "rb").read(); parts = [b]
    if b[:2] == b"\x1f\x8b": parts.append(gzip.decompress(b))
    hit = [w for w in bad if any(w in p for p in parts)] + [w for w in names if w in f]
    if hit and not (hit == [b"@gmail.com"]): print("PRIVATE?", f, hit); n += 1
print(len(fs), "files looked at"); sys.exit(n > 0)
P
[ "$(stat -f%z build/tandem.iso)" -lt 209715200 ] || { echo "too big: versions before 9.8.5 only take updates below 200 MB"; exit 1; }
cp build/tandem.iso "$OUT/out/"; [ -f build/Tandem-OS-Mac.zip ] && cp build/Tandem-OS-Mac.zip "$OUT/out/"; (cd "$SRC/dos/sources" && zip -q -0 "$OLDPWD/dos-sources.zip" *.zip) ; mv dos-sources.zip "$OUT/out/DOS-games-sources.zip"; (cd "$OUT/out" && shasum -a 256 tandem.iso Tandem-OS-Mac.zip DOS-games-sources.zip > SHA256SUMS); ls -l "$OUT/out"
