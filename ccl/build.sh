#!/bin/bash
# Build CCL (BOOTX64.EFI) and its FAT boot image. Needs clang, nasm, lld (lld-link flavor).
set -euo pipefail
cd "$(dirname "$0")"
B=../build/ccl
mkdir -p $B
LLD="../tools/lld.sh link"

# 8x16 VGA font, taken from QEMU's VGA BIOS ROM (SeaVGABIOS)
FONTROM="${FONTROM:-/opt/homebrew/share/qemu/vgabios-stdvga.bin}"
python3 - "$FONTROM" > $B/font.h <<'EOF'
import sys
d = open(sys.argv[1], "rb").read()
A = bytes([0,0,0x10,0x38,0x6c,0xc6,0xc6,0xfe,0xc6,0xc6,0xc6,0xc6,0,0,0,0])
o = d.find(A) - 65 * 16
assert o >= 0, "font not found in ROM"
f = d[o:o + 4096]
print("static const unsigned char font8x16[4096] = {" + ",".join(str(b) for b in f) + "};")
EOF

nasm -f bin tramp.asm -o $B/tramp.bin
python3 - $B/tramp.bin > $B/tramp.h <<'EOF'
import sys
d = open(sys.argv[1], "rb").read()
print("static const unsigned char tramp_bin[] = {" + ",".join(str(b) for b in d) + "};")
print(f"static const unsigned int tramp_bin_len = {len(d)};")
EOF

for A in x86_64:x64:BOOTX64 aarch64:arm64:BOOTAA64; do
  IFS=: read -r arch mach out <<< "$A"
  extra=""; [ $arch = x86_64 ] && extra="-mno-red-zone"
  clang --target=$arch-unknown-windows -ffreestanding -fshort-wchar $extra -fno-stack-protector -mno-stack-arg-probe \
    -fno-builtin -O2 -Wall -Wno-unused-function -I$B -c ccl.c -o $B/ccl-$arch.o
  $LLD -subsystem:efi_application -entry:efi_main -nodefaultlib -machine:$mach -out:$B/$out.EFI $B/ccl-$arch.o
done
file $B/BOOT*.EFI
