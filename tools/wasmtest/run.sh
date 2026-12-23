#!/bin/bash
# Tests the fast WebAssembly engine against the plain interpreter, and with broken programs. run.sh [seconds a part]
cd "$(dirname "$0")/../.."; O=build/wasmtest; mkdir -p $O; S=${1:-20}
C="clang -O1 -g -std=gnu11 -w -fno-builtin -fsanitize=address -DWASM_ONENAN -Ikernel -DTANDEM_VERSION=\"test\""
$C -c kernel/wasm.c -o $O/fast.o & $C -c tools/wasmtest/fuzz.c -o $O/fuzz.o & wait
cat > $O/little.c <<'X'
#include "../../kernel/os.h"
int vsnprintf(char *, size_t, const char *, __builtin_va_list);
int scmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (u8)*a - (u8)*b; }
void scpy(char *d, const char *s, int n) { int i = 0; for (; s[i] && i < n - 1; i++) d[i] = s[i]; d[i] = 0; }
int fmt(char *o, int n, const char *f, ...) { __builtin_va_list v; __builtin_va_start(v, f); int r = vsnprintf(o, n, f, v); __builtin_va_end(v); return r; }
X
$C -c $O/little.c -o $O/klib.o || exit 1
clang -fsanitize=address $O/fast.o $O/fuzz.o $O/klib.o -o $O/fuzz || exit 1
p=(); for s in 1 2 3; do $O/fuzz $((RANDOM + s * 40000)) $S & p+=($!); done; for s in 1 2; do $O/fuzz $((RANDOM + s * 40000)) $S broken & p+=($!); done; r=0; for i in "${p[@]}"; do wait $i || r=1; done; exit $r
