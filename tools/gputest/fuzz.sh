#!/bin/bash
# damaged shaders and drawings, several at the same time with different beginnings
cd "$(dirname "$0")/../.."; O=build/gputest; mkdir -p $O; [ -f $O/spv.spv ] || $O/cargo/release/shaders tools/gputest/spv.wgsl $O/spv || exit 1
clang -g -O1 -w -std=gnu11 -fsanitize=address,bounds -fno-sanitize-recover=all -fno-math-errno -Ikernel -DTANDEM_VERSION='""' tools/gputest/fuzz.c tools/gputest/scenes.c kernel/compat/slang.c kernel/compat/spirv.c kernel/compat/kmath.c -o $O/fuzz || exit 1
R=${2:-$RANDOM}; for i in 1 2 3 4 5; do ($O/fuzz $((R + i)) ${1:-30} $O/spv.spv > $O/fuzz$i.txt 2>&1; e=$?; [ $e = 0 ] || echo "seed $((R + i)): exit $e") & done; wait; for i in 1 2 3 4 5; do grep -E 'fine|slow|ERROR|runtime error|#[0-7] ' $O/fuzz$i.txt | head -${3:-12}; done
