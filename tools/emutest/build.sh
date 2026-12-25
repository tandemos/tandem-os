#!/bin/bash
# usage: build.sh OUT [clang flags]
set -e; cd "$(dirname "$0")/../.."; O=$1; shift; U=third_party/emu/umac; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
I="-Ikernel/emu/libc -Ikernel/emu -I$U/include -I$U/musashi -DMUSASHI_CNF=\"../include/m68kconf.h\" -DUMAC_MEMSIZE=4096 -DDISP_WIDTH=512 -DDISP_HEIGHT=342 -w -O2"
for f in kernel/emu/consoles.c third_party/emu/agnes/agnes.c third_party/emu/lakesnes/*.c $U/src/*.c $U/musashi/m68kcpu.c $U/musashi/m68kops.c $U/musashi/softfloat/softfloat.c; do clang $I "$@" -c $f -o "$T/$(echo $f | tr / _).o" & done; wait
clang -w -O2 "$@" -c tools/emutest/main.c -o "$T/main.o"; clang "$@" "$T"/*.o -o "$O"
