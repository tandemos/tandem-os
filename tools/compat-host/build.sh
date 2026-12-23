#!/bin/bash
# Build the compat layer as a Mac command (build/compat-host) for tests.
set -euo pipefail
cd "$(dirname "$0")/../.."
O=build/chost; mkdir -p $O kernel/efi
[ -f build/ccl/font.h ] && cp build/ccl/font.h $O/font.inc
sed "s#../../kernel/efi/font.inc#../../$O/font.inc#" tools/compat-host/host.c > $O/host.c
sed -i '' 's#"../../kernel/#"../../kernel/#' $O/host.c
C="clang -O2 -g -std=gnu11 -fno-builtin -fno-math-errno -Ikernel -Itools/compat-host -DNET_LOSS -DTANDEM_VERSION=\"$(cat VERSION)\" -w"
pids=()
for f in kernel/lib.c kernel/gfx.c kernel/proc.c kernel/net.c kernel/guard.c kernel/compat/*.c $O/host.c; do $C -c $f -o $O/$(basename ${f%.c}).o & pids+=($!); done
for p in "${pids[@]}"; do wait $p; done
clang -o build/compat-host $O/*.o
