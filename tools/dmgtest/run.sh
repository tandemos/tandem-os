#!/bin/bash
# Makes disk images of every kind with macOS, opens them with kernel/dmg.c and compares every file. usage: run.sh WORKDIR [fuzz seconds]
set -e; cd "$(dirname "$0")/../.."; W=$1; F=${2:-0}; mkdir -p "$W"; make_() { local o=$1; shift; clang -w "$@" -Ikernel/emu/libc -c kernel/unlzfse.c -o "$o.o"; clang -w "$@" -D_FORTIFY_SOURCE=0 '-DTANDEM_VERSION="t"' -fno-builtin -Ikernel kernel/dmg.c tools/dmgtest/inflate.c tools/dmgtest/main.c "$o.o" -o "$o"; }
make_ "$W/dmgtest" -O2 & make_ "$W/dmgfuzz" -O1 -g -fsanitize=address,undefined -fno-sanitize=shift,alignment & wait
if [ ! -d "$W/src" ]; then mkdir -p "$W/plain/Docs/Deep/er" "$W/src"; cp /bin/ls "$W/plain/tool"; cp README.md docs/*.md "$W/plain/Docs/"; head -c 3000000 /dev/urandom > "$W/plain/random.bin"; yes "Clawd was here" | head -c 5000000 > "$W/plain/Docs/Deep/er/long.txt"; : > "$W/plain/empty"; printf x > "$W/plain/Žluťoučký kůň.txt"; cp -R /System/Applications/Calculator.app "$W/plain/" 2>/dev/null || true; chmod -R u+w "$W/plain"; ditto --hfsCompression "$W/plain" "$W/src"; ln -s /Applications "$W/src/Applications"; fi
for fsn in HFS+ APFS; do for f in UDZO UDBZ ULFO UDRO UDCO; do ( I="$W/$fsn-$f.dmg"; [ -f "$I" ] || hdiutil create -quiet -fs $fsn -volname "Test $fsn" -srcfolder "$W/src" -format $f "$I" ) & done; wait; done
bad=0; for i in "$W"/*.dmg; do o="$W/out-$(basename "$i" .dmg)"; rm -rf "$o"; "$W/dmgtest" "$i" "$o" | sed "s|^|$(basename "$i") |"; python3 - "$W/plain" "$o" <<'P' || bad=1
import os,sys,unicodedata as u
def t(r): return {u.normalize("NFC",os.path.relpath(os.path.join(d,f),r)):open(os.path.join(d,f),"rb").read() for d,_,fs in os.walk(r) for f in fs if not os.path.islink(os.path.join(d,f))}
a,b=t(sys.argv[1]),t(sys.argv[2]); a={k:v for k,v in a.items() if not any(p.startswith(".") for p in k.split("/"))}
miss=[k for k in a if k not in b]; diff=[k for k in a if k in b and a[k]!=b[k]]; print("   ",len(a),"files,",len(miss),"missing,",len(diff),"different",(miss+diff)[:4]); sys.exit(bool(miss or diff))
P
done; [ $F = 0 ] || { for s in 1 2 3 4 5 6; do "$W/dmgfuzz" -fuzz $F $s "$W"/*.dmg > "$W/fz$s" 2>&1 & done; wait; grep -hE "fuzz:|ERROR|SUMMARY|runtime error" "$W"/fz? | sort | uniq -c | head -20; }
[ $bad = 0 ] && echo "ALL GOOD" || echo "FAILED"
