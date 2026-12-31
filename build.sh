#!/bin/bash
# Build Tandem OS -> build/tandem.iso (needs clang, nasm, an ELF lld, and hdiutil or xorriso)
set -euo pipefail
cd "$(dirname "$0")"

V=${TANDEM_VERSION:-$(cat VERSION)}; export TANDEM_VERSION=$V
DV="-DTANDEM_VERSION=\"$V\" -DTANDEM_BUILT=$(date +%s)ull ${TANDEM_DEFS:-}"
export RUSTFLAGS="--remap-path-prefix=$HOME=/home --remap-path-prefix=$PWD=/tandem"      # no folder names of this computer in what gets built
LLD="tools/lld.sh gnu"
LLDLINK="tools/lld.sh link"

CFLAGS="--target=i686-elf -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-pic \
 -mno-sse -mno-sse2 -mno-mmx -mno-80387 -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter \
 -Wno-sign-compare -Wno-missing-field-initializers -fno-asynchronous-unwind-tables -mstack-alignment=16 -Ikernel $DV"

rm -rf build && mkdir -p build/obj build/iso/boot
nasm -f elf32 kernel/entry.asm -o build/obj/0entry.o
for f in kernel/*.c; do
  case $f in kernel/lin.c|kernel/linapp.c|kernel/dmg.c|kernel/files.c|kernel/serve.c|kernel/eilik.c|kernel/unlzfse.c|kernel/temple.c|kernel/vr.c|kernel/craft.c) continue ;; esac      # 64-bit only
  case "$f" in kernel/wasm.c|kernel/apphost.c|kernel/net.c|kernel/netcmd.c|kernel/web.c|kernel/agentnet.c|kernel/ed25519.c|kernel/power.c|kernel/png.c|kernel/update.c|kernel/touchbar.c|kernel/guard.c|kernel/glsl.c|kernel/glsw.c|kernel/quadhost.c|kernel/quadfs.c) continue ;; esac   # app runtime: UEFI builds only
  clang $CFLAGS -c "$f" -o "build/obj/$(basename "${f%.c}").o"
done
# DOS programs for this kernel, and the PC in Rust they run on
for t in test16 test32; do nasm -f bin -o build/obj/$t.com programs/dos/$t.asm; done
{ echo 'section .rodata'; echo 'global dosbin'; echo 'dosbin:'; for f in build/obj/test16.com build/obj/test32.com dos/games/FLAPPY/FLPYBIRD.COM dos/games/INVADERS/INVADERS.COM; do [ -f $f ] && echo "db \"$(basename $f)\", 0
dw $(stat -f%z $f 2>/dev/null || stat -c%s $f)
incbin \"$f\""; done; echo 'db 0'; } > build/obj/dosbin.asm; nasm -f elf32 -o build/obj/dosbin.o build/obj/dosbin.asm
(cd rust && CARGO_PROFILE_RELEASE_OPT_LEVEL=${TK32_OPT:-s} cargo build --release -q -p tk --target i686-unknown-linux-gnu --target-dir ../build/rust)
$LLD -m elf_i386 --gc-sections -T kernel/link.ld --oformat binary -o build/kernel.bin build/obj/*.o build/rust/i686-unknown-linux-gnu/release/libtk.a

KSIZE=$(stat -f%z build/kernel.bin 2>/dev/null || stat -c%s build/kernel.bin)
if [ "$KSIZE" -gt 585000 ]; then echo "kernel too big for the real-mode loader: $KSIZE bytes"; exit 1; fi
echo "kernel: $KSIZE bytes"

nasm -f bin boot/boot.asm -o build/iso/boot/tandemboot.bin
printf 'Tandem OS 1.0 "Clawd" - boot this disc on a BIOS/legacy PC or in QEMU.\n' > build/iso/README.TXT

# UEFI-hosted Tandem kernel for x86_64 and ARM64 (runs on the firmware's drivers)
build_efi_kernel() {  # $1 clang arch, $2 lld machine, $3 output
  local o=build/efi/$1; mkdir -p $o
  local pids=() extra=""; [ $1 = x86_64 ] && extra="-mno-red-zone"; extra="$extra $DV"
  for f in lib gfx proc ui apps setup lin linapp agent main wasm apphost net netcmd web agentnet ed25519 power png update touchbar guard glsl glsw quadhost quadfs dmg files serve eilik temple dos vr craft snd; do
    clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
      -O2 -std=gnu11 -fno-math-errno -Wall -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers \
      -Wno-logical-op-parentheses -mno-stack-arg-probe $extra -Ikernel -Ibuild/ccl -c kernel/$f.c -o $o/$f.o
  done
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -Wall -Wno-unused-parameter -mno-stack-arg-probe $extra -Ikernel -Ibuild/ccl -c kernel/efi/plat_efi.c -o $o/plat_efi.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/disk.c -o $o/disk.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/trap.c -o $o/trap.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/probe.c -o $o/probe.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/wifi.c -o $o/wifi.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/cores.c -o $o/cores.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/tbhw.c -o $o/tbhw.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/usbser.c -o $o/usbser.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/vnet.c -o $o/vnet.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/hda.c -o $o/hda.o
  local gp=; [ $1 = x86_64 ] && gp=-mgeneral-regs-only      # the guest keeps its floating point registers while these run
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare $gp -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/vmx.c -o $o/vmx.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare $gp -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/vmdev.c -o $o/vmdev.o
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
    -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/efi/fox.c -o $o/fox.o
  for f in kernel/compat/*.c; do
    clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar \
      -O2 -std=gnu11 -fno-math-errno -Wall -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Wno-unused-function \
      -Wno-logical-op-parentheses -Wno-tentative-definition-array -mno-stack-arg-probe $extra -Ikernel -c $f -o $o/c_$(basename ${f%.c}).o & pids+=($!)
  done
  # the emulator cores (third_party/emu) and Apple's LZFSE see a small C library of our own
  local U=third_party/emu/umac ei="--target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar -O2 -std=gnu11 -fno-math-errno -w -mno-stack-arg-probe $extra -Ikernel/emu/libc -Ikernel/emu"
  clang --target=$1-unknown-windows -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fshort-wchar -O2 -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare -mno-stack-arg-probe $extra -Ikernel -c kernel/emu/emu.c -o $o/e_emu.o & pids+=($!)
  for f in kernel/unlzfse.c kernel/emu/consoles.c third_party/emu/agnes/agnes.c third_party/emu/lakesnes/*.c $U/src/*.c $U/musashi/m68kcpu.c $U/musashi/m68kops.c $U/musashi/softfloat/softfloat.c; do
    clang $ei -I$U/include -I$U/musashi "-DMUSASHI_CNF=\"../include/m68kconf.h\"" -DUMAC_MEMSIZE=4096 -DDISP_WIDTH=512 -DDISP_HEIGHT=342 -c $f -o $o/e_$(basename ${f%.c})$(echo $f | cksum | cut -c1-4).o & pids+=($!)
  done
  for p in "${pids[@]}"; do wait $p; done
  # the Rust half (rust/)
  (cd rust && cargo build --release -q -p tk --target $1-unknown-uefi --target-dir ../build/rust)
  $LLDLINK -subsystem:efi_application -entry:efi_main -nodefaultlib -machine:$2 -map:build/efi/$1.map -out:$3 $o/*.o build/rust/$1-unknown-uefi/release/libtk.a
}

# UEFI: CCL bootloader + FAT image with TK and (if built) the real XNU kernel
if [ "${NO_CCL:-}" != 1 ]; then
  ./ccl/build.sh
  build_efi_kernel x86_64 x64 build/efi/TKX64.EFI
  build_efi_kernel aarch64 arm64 build/efi/TKAA64.EFI
  file build/efi/*.EFI
  if [ -n "${TANDEM_SIGN:-}" ]; then          # for Secure Boot: shim starts first, then CCL, signed with our key (tools/secureboot/get.sh)
    sign() { osslsigncode sign -certs "$TANDEM_SIGN/secureboot.crt" -key "$TANDEM_SIGN/secureboot.key" -h sha256 -in "$1" -out "$1.s" > /dev/null && mv "$1.s" "$1"; }
    for f in build/ccl/BOOTX64.EFI build/ccl/BOOTAA64.EFI build/efi/TKX64.EFI build/efi/TKAA64.EFI; do sign $f; done
    FILES="EFI/BOOT/BOOTX64.EFI=shim/shimx64.efi EFI/BOOT/BOOTAA64.EFI=shim/shimaa64.efi EFI/BOOT/GRUBX64.EFI=build/ccl/BOOTX64.EFI EFI/BOOT/GRUBAA64.EFI=build/ccl/BOOTAA64.EFI"
    FILES="$FILES EFI/BOOT/MMX64.EFI=shim/mmx64.efi EFI/BOOT/MMAA64.EFI=shim/mmaa64.efi TANDEM.CER=$TANDEM_SIGN/TANDEM.CER"
  else
  FILES="EFI/BOOT/BOOTX64.EFI=build/ccl/BOOTX64.EFI EFI/BOOT/BOOTAA64.EFI=build/ccl/BOOTAA64.EFI"
  fi
  FILES="$FILES TANDEM/TKX64.EFI=build/efi/TKX64.EFI TANDEM/TKAA64.EFI=build/efi/TKAA64.EFI TANDEM/TK.BIN=build/kernel.bin"
  [ -f xnu/out/kernel.release.x86_64 ] && FILES="$FILES TANDEM/KERNEL=xnu/out/kernel.release.x86_64"
  # Tandem apps (.tap): every folder in apps/ is built with the SDK and put in TANDEM/APPS
  for a in apps/*/; do
    [ -f "$a/manifest" ] || continue
    sdk/build-app.sh "$a" > /dev/null
  done
  for t in build/apps/*.TAP; do [ -f "$t" ] && FILES="$FILES TANDEM/APPS/$(basename "$t")=$t"; done
  # Linux, Windows and Mac programs: our samples, plus anything you drop in programs/mine
  programs/build.sh
  python3 tools/emu_games.py build/programs
  for t in test16 test32; do nasm -f bin -o build/programs/$t.com programs/dos/$t.asm; done
  if [ -f programs/java/clawd/Main.java ] && [ -f linux/app/JAVA.GZ ] && command -v javac > /dev/null; then javac --release 21 -d build/java programs/java/clawd/Main.java && printf 'Main-Class: clawd.Main\n' > build/java/m && jar cfm build/programs/clawd.jar build/java/m -C build/java clawd; fi
  FILES="$FILES TANDEM/PROGRAMS=build/programs"
  mkdir -p programs/mine build/etc/ssl
  # the public list of certificate authorities, for HTTPS
  K=/System/Library/Keychains/SystemRootCertificates.keychain
  if [ -f $K ]; then security find-certificate -a -p $K > build/etc/ssl/cert.pem
  else for c in /etc/ssl/cert.pem /etc/ssl/certs/ca-certificates.crt; do [ -f $c ] && cp $c build/etc/ssl/cert.pem && break; done; fi
  cp etc/* build/etc/
  FILES="$FILES TANDEM/ETC=build/etc"
  mkdir -p build/lin; [ -f linux/app/RVLINUX.GZ ] && cp linux/app/* build/lin/
  if [ -f linux/app/RVLINUX.GZ ]; then [ "${TANDEM_LINUX:-1}" = 1 ] && cp linux/efi/* build/lin/ 2>/dev/null; FILES="$FILES TANDEM/LINUX=build/lin"; fi      # beside Tandem (kernel/lin.c); tools/linux/get.sh
  [ -f web/WEBX64.GZ ] && FILES="$FILES TANDEM/WEB=web"      # the engine of the Web app: tools/webengine.sh
  [ -f temple/TEMPLE.GZ ] && [ "${TANDEM_TEMPLE:-1}" = 1 ] && FILES="$FILES TANDEM/TEMPLE=temple"      # TempleOS, public domain: tools/temple.sh
  [ -n "${TANDEM_FOX:-}" ] && FILES="$FILES TANDEM/FOX=$TANDEM_FOX"      # Firefox and its Linux: tools/vmx
  python3 tools/dospack.py build/dos && FILES="$FILES TANDEM/DOS=build/dos"      # DOS games: dos/, tools/dosgames.sh
  [ -f trust/AGENTS.TXT ] && FILES="$FILES TANDEM/AGENTS.TXT=trust/AGENTS.TXT"      # agents that may take over: tools/tandem_agent.py trust
  [ -f wifi/CHIP.TRX ] && FILES="$FILES TANDEM/WIFI=wifi"        # your Mac's own Wi-Fi files, see docs/WIFI.md
  [ -n "${TANDEM_EXTRA:-}" ] && FILES="$FILES TANDEM/PROGRAMS=$TANDEM_EXTRA"
  [ -n "$(ls programs/mine)" ] && FILES="$FILES TANDEM/PROGRAMS=programs/mine"
  mkdir -p build/iso/EFI
  python3 tools/mkfat.py build/iso/EFI/CCL.IMG $FILES
  echo "$FILES" > build/files.txt                             # mac/build.sh makes its own volume of them
  python3 tools/mkgpt.py build/iso/EFI/CCL.IMG build/tandem-usb.img
  rm -f build/ccl-usb.img
fi

if command -v xorriso >/dev/null; then
  xorriso -as mkisofs -V TANDEM -b boot/tandemboot.bin -no-emul-boot -boot-load-size 4 -o build/tandem.iso build/iso
else
  hdiutil makehybrid -quiet -iso -joliet -default-volume-name TANDEM \
    -eltorito-boot build/iso/boot/tandemboot.bin -no-emul-boot -o build/tandem.iso build/iso
fi
[ -f build/iso/EFI/CCL.IMG ] && python3 tools/isoefi.py build/tandem.iso
ls -l build/tandem.iso
