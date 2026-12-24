#!/bin/bash
# Tests of the shared 3D engine (kernel/compat/gpu.c, slang.c, spirv.c) against this Mac's own graphics. See each file.
cd "$(dirname "$0")/../.."; O=build/gputest; mkdir -p $O; F="-g -O1 -w -std=gnu11 -Ikernel -fno-math-errno -DTANDEM_VERSION=\"\" ${SAN--fsanitize=address,bounds}"
for f in tools/gputest/engine.c tools/gputest/glue.c tools/gputest/draw.c tools/gputest/scenes.c kernel/compat/slang.c kernel/compat/kmath.c $(ls kernel/compat/spirv.c 2>/dev/null); do clang $F -c $f -o $O/$(basename ${f%.c}).o & P="$P $!"; done
for p in $P; do wait $p || exit 1; done
(cd tools/gputest/naga && CARGO_TARGET_DIR=$PWD/../../../$O/cargo cargo build -q --release --offline) || exit 1; N=$O/cargo/release/shaders
L="${SAN--fsanitize=address,bounds} -g -O1 -w -fobjc-arc $O/engine.o $O/glue.o $O/slang.o $O/spirv.o $O/kmath.o $O/draw.o $O/scenes.o -framework Metal -framework Foundation -framework CoreGraphics"
for t in mslcmp spvcmp $(cd tools/gputest; ls rendercmp.m 2>/dev/null | sed 's/\.m//'); do clang tools/gputest/$t.m $L -o $O/$t & done; $N tools/gputest/spv.wgsl $O/spv; wait
$O/mslcmp > $O/1.txt 2>&1 & $O/spvcmp $O/spv.spv $O/spv.metal > $O/2.txt 2>&1 & [ -x $O/rendercmp ] && $O/rendercmp $O > $O/3.txt 2>&1 & wait; cat $O/[123].txt
