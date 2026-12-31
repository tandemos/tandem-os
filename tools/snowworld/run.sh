#!/bin/bash
# Tests Snow World on this Mac, without starting Tandem. run.sh PICTURE_FOLDER [RUN SECOND ...]   (without a run: every run once, then a monkey)
cd "$(dirname "$0")/../.."; O=build/snowworld; P="${1:-$O}"; shift; mkdir -p $O "$P"; python3 -c "
import re; t=open('build/ccl/font.h').read(); t=t[t.index('{'):]; open('$O/font.bin','wb').write(bytes(int(x,0)&255 for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b',t)[:4096]))"
clang -O2 -g -w -fno-builtin -fsanitize=address,undefined -fno-sanitize=float-cast-overflow -Isdk -Iapps/snowworld tools/snowworld/play.c -o $O/play || exit 1
if [ $# -gt 0 ]; then $O/play "$P" $O/font.bin "$@"; r=$?; else r=0; for i in 0 1 2 3 4; do PART=$i $O/play "$P" $O/font.bin > $O/part$i & p[$i]=$!; done; for i in 0 1 2 3 4; do wait ${p[$i]} || r=1; done; cat $O/part?; fi
for f in "$P"/*.ppm; do sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null 2>&1 && rm "$f"; done; [ $r = 0 ] && [ $# = 0 ] || exit $r
# and the finished .TAP in Tandem's own WebAssembly engine, with the time every picture takes
python3 -c "t=open('tools/wasmtest/run.sh').read(); a=t.index(\"<<'X'\\n\")+6; open('$O/little.c','w').write(t[a:t.index('\\nX\\n',a)])"
sdk/build-app.sh apps/snowworld || exit 1; for f in kernel/wasm.c $O/little.c tools/snowworld/engine.c; do clang -O2 -std=gnu11 -w -fno-builtin -DWASM_ONENAN -Ikernel -DTANDEM_VERSION=\"test\" -c $f -o $O/$(basename $f .c).o || exit 1; done; clang $O/wasm.o $O/little.o $O/engine.o -o $O/engine && $O/engine build/apps/SNOWWORL.TAP
