#!/bin/bash
# apifuzz.sh SECONDS SEED
cd "$(dirname "$0")/../.."; O=build/gputest; A=$O/asan; mkdir -p $A; F="-g -O1 -std=gnu11 -w -fsanitize=address,bounds -fno-sanitize-recover=all -fno-builtin -fno-math-errno -Ikernel -Itools/compat-host -DNET_LOSS -DFUZZ_GO_ON -DTANDEM_VERSION=\"5\""
cat > $A/zheap.c <<'C'
#include "../../../kernel/os.h"
void *calloc(unsigned long, unsigned long); void free(void *); int malloc_zone_check_dummy; unsigned long malloc_size(const void *);
#undef kmalloc
#undef kfree
void *kmalloc(u32); void kfree(void *); void *akmalloc(u32 n) { return n > 700u << 20 ? 0 : calloc(1, n ? n : 1); } void akfree(void *p) { if (p && malloc_size(p)) free(p); else kfree(p); }
C
sed 's#"../../kernel/#"../../../kernel/#' build/chost/host.c > $A/host.c; P=""
for f in kernel/gfx.c kernel/proc.c kernel/net.c kernel/guard.c kernel/compat/*.c $A/host.c; do clang $F -Dkmalloc=akmalloc -Dkfree=akfree -c $f -o $A/$(basename ${f%.c}).o & P="$P $!"; done; clang $F -c kernel/lib.c -o $A/lib.o & P="$P $!"; clang $F -c $A/zheap.c -o $A/zheap.o & P="$P $!"; for p in $P; do wait $p || exit 1; done
clang -fsanitize=address,bounds $A/*.o -o $O/host-asan || exit 1
clang --target=x86_64-pc-windows-gnu -O1 -w -ffreestanding -fno-builtin -mno-stack-arg-probe -c tools/gputest/apifuzz.c -o $O/api.obj && tools/winlink.py $O/api.exe windows $O/api.obj || exit 1
R=${2:-$RANDOM}; E=$(($(date +%s) + ${1:-25})); cat > $A/loop.sh <<'L'
s=$2; n=0; while [ $(date +%s) -lt $4 ]; do perl -e "alarm 12; exec @ARGV" $1/host-asan -ms 5000 $1/api.exe $s > $1/api$3.txt 2>&1; e=$?; n=$((n + 1)); [ $e = 142 ] && { echo "seed $s: HANGS"; exit; }; if grep -qE "ERROR|runtime error" $1/api$3.txt; then echo "== seed $s"; grep -E 'ERROR|runtime error|#[0-6] ' $1/api$3.txt | head -9 | cut -c1-170; exit; fi; s=$((s + 5)); done; echo "seeds $2..$s: $n runs without a memory error; the last: $(grep -E 'stopped|ended|still' $1/api$3.txt | tail -2 | tr '\n' ' ')"
L
for i in 1 2 3 4 5; do bash $A/loop.sh $O $((R + i)) $i $E & done; wait
