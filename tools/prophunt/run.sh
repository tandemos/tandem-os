#!/bin/bash
# Tests Prop Hunt on this Mac, without starting Tandem. run.sh [PICTURE FOLDER] [ROUNDS]
# 1. plays it a few thousand times and takes pictures  2. plays the finished .TAP in Tandem's own WebAssembly engine
cd "$(dirname "$0")/../.."; O=build/prophunt; P="${1:-$O}"; mkdir -p $O "$P"
python3 - <<'X'
import re; t=open('build/ccl/font.h').read(); t=t[t.index('{'):]; open('build/prophunt/font.bin','wb').write(bytes(int(x,0)&255 for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b',t)[:4096]))
t=open('tools/wasmtest/run.sh').read(); a=t.index("<<'X'\n")+6; open('build/prophunt/little.c','w').write(t[a:t.index('\nX\n',a)])
X
clang -O1 -g -w -fno-builtin -fsanitize=address,undefined -Isdk -Iapps/prophunt tools/prophunt/play.c -o $O/play && $O/play "$P" $O/font.bin ${2:-40} || exit 1
for f in "$P"/*.ppm; do sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null 2>&1; done
sdk/build-app.sh apps/prophunt || exit 1; C="clang -O1 -g -std=gnu11 -w -fno-builtin -fsanitize=address -DWASM_ONENAN -Ikernel -DTANDEM_VERSION=\"test\""
for f in kernel/wasm.c $O/little.c tools/prophunt/engine.c; do $C -c $f -o $O/$(basename $f .c).o || exit 1; done
clang -fsanitize=address $O/wasm.o $O/little.o $O/engine.o -o $O/engine && $O/engine build/apps/PROPHUNT.TAP
