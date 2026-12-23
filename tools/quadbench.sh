#!/bin/bash
# Builds build/quadbench: see tools/quadbench.c. quadbench.sh [extra clang options]
cd "$(dirname "$0")/.."; O=build/qb; mkdir -p $O; [ -f build/ccl/font.h ] && cp build/ccl/font.h $O/font.inc
sed "s#../../kernel/efi/font.inc#../../$O/font.inc#; s/^int main(/int host_main(/; s/^int atoi/int atoi_/" tools/compat-host/host.c > $O/host.c
C="clang ${QBFLAGS:--O2} -g -std=gnu11 -fno-builtin -fno-math-errno -Ikernel -DNET_LOSS -DTANDEM_VERSION=\"x\" -w $*"; pids=()
for f in kernel/{lib,gfx,proc,net,guard,wasm,glsl,glsw,quadhost,quadfs}.c kernel/compat/*.c $O/host.c tools/quadbench.c; do $C -c $f -o $O/$(basename ${f%.c}).o & pids+=($!); done; for p in "${pids[@]}"; do wait $p || exit 1; done
clang -o build/quadbench $O/*.o
