#!/bin/bash
cd "$(dirname "$0")/.."; mkdir -p build/lt; clang -O2 -g -std=gnu11 -w -fno-math-errno -ffp-contract=off -Ikernel -DTANDEM_VERSION='""' $LTFLAGS -c kernel/lin.c -o build/lt/lin.o && clang -O2 -g -w $LTFLAGS tools/lintest.c build/lt/lin.o -lz -o build/lt/lintest && build/lt/lintest "$@"
