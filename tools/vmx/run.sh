#!/bin/bash
# Starts a Linux in Tandem's virtual machine on a pretend PC with VT-x: run.sh OUT KERNEL INITRD|- DISK|- "kernel words" [guest MB] [WxH: a screen]
set -e; cd "$(dirname "$0")"; O=$1; mkdir -p $O; L=../lld.sh; F="-target x86_64-unknown-none-elf -std=gnu11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -fno-pic -mcmodel=small"
clang -target x86_64-unknown-none-elf -c boot.S -o $O/boot.o; for f in main ../../kernel/efi/vmx ../../kernel/efi/vmdev; do clang $F $([ $f = main ] || echo -mgeneral-regs-only) -mgeneral-regs-only -DVMX_SHOW -DSHOTS=${SHOTS:-5} -w -c $f.c -o $O/$(basename $f).o; done
$L gnu -m elf_x86_64 -static --image-base=0x7000 -Ttext=0x7C00 --oformat binary -e _start $O/boot.o -o $O/boot.bin; printf 'SECTIONS { . = 0x100000; .text : { *(.first) *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss (NOLOAD) : { *(.bss*) *(COMMON) } }' > $O/l.ld
$L gnu -m elf_x86_64 -static -T $O/l.ld -e _start $O/main.o $O/vmx.o $O/vmdev.o -o $O/host.elf; $L gnu -m elf_x86_64 -static -T $O/l.ld --oformat binary -e _start $O/main.o $O/vmx.o $O/vmdev.o -o $O/host.bin
python3 - "$@" <<'P'
import struct,sys,os
o,k,r,d,cmd=sys.argv[1:6]; ram=int(sys.argv[6]) if len(sys.argv)>6 else 512; FB=[int(x) for x in sys.argv[7].split('x')] if len(sys.argv)>7 else [0,0]; rd=lambda f: b"" if f=="-" else open(f,"rb").read(); K,R,D=rd(k),rd(r),rd(d); pad=lambda b: b+bytes(-len(b)%4096)
host=open(o+"/host.bin","rb").read(); assert len(host)<=0x100000,len(host); im=host.ljust(0x100000,b"\0")+pad(struct.pack("<7Q",0x7A,len(K),len(R),len(D),ram<<20,*FB)+cmd.encode()+b"\0")+pad(K)+pad(R)+pad(D)
b=bytearray(open(o+"/boot.bin","rb").read()); i=b.find(struct.pack("<I",0x12345678)); assert i>0 and len(b)<=8192; n=-(-len(im)//(124*512)); b[i:i+4]=struct.pack("<I",n); im=bytes(b).ljust(8192,b"\0")+im.ljust(n*124*512,b"\0")
c=-(-len(im)//(16*63*512))+1; open(o+"/disk.img","wb").write(im.ljust(c*16*63*512,b"\0")); S="/opt/homebrew/opt/bochs/share/bochs/"
open(o+"/bochsrc","w").write(f'''megs: 3072
romimage: file={S}BIOS-bochs-latest
vgaromimage: file={S}VGABIOS-lgpl-latest.bin
cpu: model=corei7_skylake_x, count=1, ips=200000000, reset_on_triple_fault=0
clock: sync=none, time0=local
ata0-master: type=disk, path="{o}/disk.img", mode=flat, cylinders={c}, heads=16, spt=63
boot: disk
com1: enabled=1, mode=file, dev={o}/serial.txt
log: {o}/bochs.log
panic: action=fatal
error: action=ignore
info: action=ignore
port_e9_hack: enabled=1
display_library: nogui
''')
P
rm -f $O/serial.txt; [ -n "$BUILDONLY" ] || exec bochs -q -f $O/bochsrc -unlock
